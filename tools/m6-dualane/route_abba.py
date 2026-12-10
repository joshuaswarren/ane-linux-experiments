"""Compare matched Qwen4 requests with and without a real one-tile dual-ANE route."""

from contextlib import ExitStack
import json
import os
from pathlib import Path
import re
import socket
from statistics import median
import subprocess
import time
from urllib.error import URLError
from urllib.request import Request, urlopen

from route_launch import BOOT, ROOT, active_engines, child_options

HOME = ROOT.parents[2]
MODEL = HOME / "models/gguf/Qwen4-35B-A3B-GGUF/UD-IQ2_XS/Qwen4-35B-A3B-UD-IQ2_XS-00001-of-00002.gguf"
SERVER = HOME / "llama.cpp/build-vulkan-kleidi/bin/llama-server"
URL = "http://127.0.0.1:47819"
SOURCES = ("docs/build.md", "tools/server/README.md", "docs/multimodal.md")
QUESTION = "\n\nQuestion: What does the excerpt explain? Give a detailed answer in 150 words.\n\nAnswer:"


def mem_available_kib():
    return int(next(line.split()[1] for line in Path("/proc/meminfo").read_text().splitlines()
                    if line.startswith("MemAvailable:")))


def request(endpoint, body=None, timeout=2):
    data = None if body is None else json.dumps(body).encode()
    headers = {"Content-Type": "application/json"}
    with urlopen(Request(URL + endpoint, data=data, headers=headers), timeout=timeout) as response:
        return json.load(response)


def run(leg, engines, out):
    for path in (MODEL, MODEL.with_name(MODEL.name.replace("00001-of", "00002-of"))):
        with path.open("rb") as weights:
            while weights.read(4 << 20):
                pass
    deadline = time.monotonic() + 120
    while os.getloadavg()[0] >= 2:
        if time.monotonic() >= deadline:
            raise RuntimeError("host did not settle below load 2")
        time.sleep(5)
    print(f"{leg} dual_ane={bool(engines)} {os.getloadavg()[0]=:.2f}", flush=True)
    args = [SERVER, "-m", MODEL, "-t", "8", "-tb", "8", "-ngl", "0", "-fa", "on", "-b", "512", "-ub", "512",
            "-np", "1", "-c", "1024", "--host", "127.0.0.1", "--port", "47819",
            "--device", "Vulkan0", "--op-offload"]
    options = child_options(engines)
    options["env"]["GGML_OP_OFFLOAD_MIN_BATCH"] = "32"
    log_path = out / f"{leg}.log"
    with log_path.open("x") as log:
        proc = subprocess.Popen(args, stdout=log, stderr=log, **options)
        try:
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline and proc.poll() is None:
                try:
                    if request("/health").get("status") == "ok":
                        break
                except (URLError, TimeoutError):
                    pass
                time.sleep(1)
            else:
                raise RuntimeError(f"server not ready, status {proc.poll()}, see {leg}.log")
            suffix = request("/tokenize", {"content": QUESTION, "add_special": False}, 15)["tokens"]
            for index, path in enumerate(SOURCES):
                text = (SERVER.parents[2] / path).read_text()[:12000]
                if mem_available_kib() < 3 * 1024 * 1024:
                    raise RuntimeError("less than 3 GiB MemAvailable; stop before request")
                ids = request("/tokenize", {"content": text, "add_special": True}, 15)["tokens"]
                tokens = ids[:512 - len(suffix)] + suffix
                assert len(tokens) == 512
                start_log = log_path.stat().st_size
                start = time.monotonic()
                result = request("/completion", {"prompt": tokens, "n_predict": 64, "temperature": 0, "seed": 1,
                                                   "return_tokens": True, "cache_prompt": False}, 180)
                result["wall_s"] = time.monotonic() - start
                result["prompt_ids"] = tokens
                result["source"] = path
                with log_path.open("rb") as trace:
                    trace.seek(start_log)
                    calls = re.findall(rb"Q4_TILE_ANE engine=([01]) rows=(\d+)", trace.read())
                routed = [sum(int(rows) for engine, rows in calls if int(engine) == i) for i in range(2)]
                if engines:
                    assert 508 <= sum(routed) <= 512 and abs(routed[0] - routed[1]) <= 1, (leg, index, routed)
                else:
                    assert routed == [0, 0], (leg, index, routed)
                result["ane_rows"] = routed
                with (out / f"{leg}-{index}.json").open("x") as raw:
                    json.dump(result, raw)
                timings = result["timings"]
                assert timings["prompt_n"] == 512 and not result["truncated"], timings
                assert len(result["tokens"]) == timings["predicted_n"] == 64, timings
                print(f"{leg}-{index} pp={timings['prompt_per_second']:.2f} "
                      f"tg={timings['predicted_per_second']:.2f} wall={result['wall_s']:.2f}", flush=True)
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=30)


def summarize(out):
    arms = {leg: [json.loads((out / f"{leg}-{i}.json").read_text()) for i in range(len(SOURCES))]
            for leg in ("A1", "B1", "B2", "A2")}
    matches = []
    for i, source in enumerate(SOURCES):
        a1, b1, b2, a2 = [rows[i] for rows in arms.values()]
        same_prompt = all(r["prompt_ids"] == a1["prompt_ids"] and r["source"] == source
                          for r in (a1, b1, b2, a2))
        matches.append(dict(source=source, ids_exact=same_prompt,
                            baseline_repeat=a1["tokens"] == a2["tokens"],
                            routed_repeat=b1["tokens"] == b2["tokens"],
                            cross_placement_exact=a1["tokens"] == b1["tokens"]))
    assert all(r["ids_exact"] and r["baseline_repeat"] and r["routed_repeat"] for r in matches), matches
    result = dict(all_matched=True, passages=matches)
    for arm in ("A", "B"):
        samples = arms[f"{arm}1"] + arms[f"{arm}2"]
        result[arm] = dict(prefill_tok_s=median(r["timings"]["prompt_per_second"] for r in samples),
                           decode_tok_s=median(r["timings"]["predicted_per_second"] for r in samples),
                           wall_s=median(r["wall_s"] for r in samples))
    text = json.dumps(result, indent=2)
    (out / "summary.json").write_text(text + "\n")
    print(text, flush=True)


if __name__ == "__main__":
    assert socket.gethostname() == "m6" and Path("/proc/sys/kernel/random/boot_id").read_text().strip() == BOOT
    if not re.search(r"/gpu-turn-\d+-\d+\.scope(?:$|\n)", Path("/proc/self/cgroup").read_text()):
        raise RuntimeError("run through the M6 GPU guard")
    out = ROOT / time.strftime("route-abba-%Y%m%dT%H%M%SZ", time.gmtime())
    out.mkdir()
    print(out, flush=True)
    run("A1", (), out)
    with ExitStack() as stack:
        engines = active_engines(stack)
        run("B1", engines, out)
        run("B2", engines, out)
    run("A2", (), out)
    assert Path("/proc/sys/kernel/random/boot_id").read_text().strip() == BOOT
    summarize(out)
