"""Gate w82 m64 shexp batch packs: per-program parity vs ref-*.fp16, A+B pair-sum vs refsum-*.fp16."""
import fcntl, hashlib, json, math, mmap, os, re, socket, struct, subprocess, sys, threading, time, ctypes
from contextlib import ExitStack
from pathlib import Path

BOOT = "d0d892cf-cea3-48c6-96b3-e5e775050cbf"
FIX = Path.home() / "scratch/w82-shexp-m64-fixture"
OUT = Path.home() / "scratch/wAX/shexp-gate"
MAX_REL_L2 = 0.002
RETAIN = struct.Struct("<IIQQQQIIQQQQ")
CALL = struct.Struct("<IIQIIIIQQQQII")
FREE = struct.Struct("<IIQQQQ")


def ioctl(fd, number, req):
    fcntl.ioctl(fd, 0xc0006440 | (len(req) << 16) | number, req)


def retain(fd, blob_path, rp):
    with blob_path.open("rb") as fin, mmap.mmap(fin.fileno(), 0, access=mmap.ACCESS_COPY) as blob:
        for off in range(0x100, min(0x400, len(blob) - 32), 8):
            if struct.unpack_from("<Q", blob, off)[0] == 0x1000000001:
                struct.pack_into("<QQ", blob, off - 16, 0, 0)
                break
        pointer = ctypes.addressof(ctypes.c_char.from_buffer(blob))
        req = bytearray(RETAIN.pack(1, 0, rp["bufs"], rp["text"], rp["kern"], 0,
                                    rp["text_const"], rp["kern_slot"], pointer, len(blob), 0, 0))
        ioctl(fd, 5, req)
    handle = RETAIN.unpack(req)[5]
    if not handle:
        raise RuntimeError(f"{blob_path.name}: zero handle")
    return handle


def call(fd, handle, xbuf, outlen):
    y = ctypes.create_string_buffer(outlen)
    ctypes.memset(y, 0xff, outlen)
    req = bytearray(CALL.pack(1, 0, handle, 5, 4, len(xbuf), outlen,
                              ctypes.addressof(xbuf), ctypes.addressof(y), 0, 0, 0, 0))
    t0 = time.perf_counter_ns()
    ioctl(fd, 0, req)
    ns = time.perf_counter_ns() - t0
    if CALL.unpack(req)[11] != outlen:
        raise RuntimeError("bad copy count")
    return y.raw, ns


def rel_l2(actual_bytes, ref_bytes, width):
    a = struct.unpack(f"<{width}e", actual_bytes)
    r = struct.unpack(f"<{width}e", ref_bytes)
    n = math.hypot(*r)
    d = math.hypot(*(x - y for x, y in zip(a, r)))
    return d / n if n else d


def rel_l2_sum(bytes_a, bytes_b, ref_bytes, width):
    a = struct.unpack(f"<{width}e", bytes_a)
    b = struct.unpack(f"<{width}e", bytes_b)
    r = struct.unpack(f"<{width}e", ref_bytes)
    s = [x + y for x, y in zip(a, b)]
    n = math.hypot(*r)
    d = math.hypot(*(x - y for x, y in zip(s, r)))
    return d / n if n else d


def kernel_faults(cursor):
    text = subprocess.check_output(
        ["journalctl", "-k", "-b", "--no-pager", "-o", "short-monotonic",
         "--after-cursor", cursor], text=True, timeout=15)
    bad = [s for s in text.splitlines() if re.search(
        r"(\bane\d*\b|dart|iommu).*?(time.?out|timed out|assert|fault|shutdown|error=-|status=-)",
        s, re.I)]
    return text, bad


def run_dir(d, fds, eng_state):
    man = json.loads((d / "out" / "manifest.json").read_text())
    progs = man["programs"]
    width = man["packGeometry"]["width"]
    outlen = width * 2
    x = (d / "x.fp16").read_bytes()
    results = {}
    call_ns = []
    t0 = time.perf_counter_ns()
    for wave_i in range(0, len(progs), 16):
        chunk = progs[wave_i:wave_i + 16]
        fd = fds[eng_state[0] % 2]
        eng_state[0] += 1
        handles = [retain(fd, d / "out" / p["file"], p["runProg"]) for p in chunk]
        try:
            for p, h in zip(chunk, handles):
                off = p["inputByteOffset"]
                row_b = ctypes.create_string_buffer(x[off:off + 2048], 2048)
                raw, ns = call(fd, h, row_b, outlen)
                call_ns.append(ns)
                results[(p["row"], p["columnTile"])] = raw
        finally:
            for h in reversed(handles):
                ioctl(fd, 4, bytearray(FREE.pack(1, 0, h, 0, 0, 0)))
    dt = time.perf_counter_ns() - t0
    maxrel, worst = 0.0, None
    for p in progs:
        ref = (d / f"ref-{p['row']}-{p['columnTile']}.fp16").read_bytes()
        r = rel_l2(results[(p["row"], p["columnTile"])], ref, width)
        if r > maxrel:
            maxrel, worst = r, p["file"]
    return results, {"programs": len(progs), "max_rel_l2": maxrel, "worst": worst,
                     "wall_s": round(dt, 2),
                     "call_us_med": sorted(call_ns)[len(call_ns) // 2] / 1e3}


def main():
    if socket.gethostname() != "m6" or Path("/proc/sys/kernel/random/boot_id").read_text().strip() != BOOT:
        raise RuntimeError("unexpected host/boot")
    OUT.mkdir(parents=True, exist_ok=True)
    cursor = subprocess.check_output(
        ["journalctl", "-k", "-b", "--no-pager", "-o", "short-monotonic", "-n", "1",
         "--show-cursor"], text=True).split("-- cursor: ")[-1].strip()
    dirs = sys.argv[1:] or sorted(
        d.name for d in FIX.iterdir() if d.is_dir() and (d / "out" / "manifest.json").exists())
    report = {}
    raw_out = {}
    with Path("/var/tmp/ane-run.lock").open() as lock, ExitStack() as stack:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        fds = [os.open(p, os.O_RDWR) for p in ("/dev/accel/accel0", "/dev/accel/accel1")]
        for fd in fds:
            stack.callback(os.close, fd)
        eng_state = [0]
        for dirname in dirs:
            d = FIX / dirname
            results, entry = run_dir(d, fds, eng_state)
            report[dirname] = entry
            raw_out[dirname] = results
            status = "FAIL" if entry["max_rel_l2"] > MAX_REL_L2 else "OK"
            print(f"{dirname}: {status} max_rel_l2={entry['max_rel_l2']:.6g} "
                  f"({entry['programs']} progs, med call {entry['call_us_med']:.0f}us)", flush=True)
            if entry["max_rel_l2"] > MAX_REL_L2:
                raise RuntimeError(f"{dirname} parity fail")
    sums = {}
    for ad in [n for n in report if n.endswith("-A")]:
        base = ad[:-2]
        vals = []
        for (row, tile), ra in raw_out[ad].items():
            rs = FIX / ad / f"refsum-{row}-{tile}.fp16"
            rb = raw_out.get(f"{base}-B", {}).get((row, tile))
            if not rs.exists() or rb is None:
                continue
            vals.append(rel_l2_sum(ra, rb, rs.read_bytes(), len(rs.read_bytes()) // 2))
        if vals:
            sums[base] = vals
            print(f"{base} pair-sum: n={len(vals)} max_rel_l2={max(vals):.6g}", flush=True)
            if max(vals) > MAX_REL_L2:
                raise RuntimeError(f"{base} pair-sum fail")
    ktext, bad = kernel_faults(cursor)
    (OUT / "kernel.kmsg").write_text(ktext)
    if bad:
        print("KERNEL-FAULTS", json.dumps(bad), flush=True)
        raise RuntimeError("kernel faults during run")
    (OUT / "report.json").write_text(json.dumps(report, indent=1) + "\n")
    print("SHEXP-GATE-OK", flush=True)


if __name__ == "__main__":
    main()
