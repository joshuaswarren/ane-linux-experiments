"""Time a 32-row host-sharded batch of the proven Qwen4 layer-0 shared-expert tile."""

import concurrent.futures
import fcntl
import hashlib
import json
import os
import struct
import time
from contextlib import ExitStack
from pathlib import Path

try:
    import numpy as np
except ImportError:
    np = None

BOOT = "3c81962f-9f1a-4910-9b65-66b0ead4a41b"
PACK = Path("/lib/firmware/q4sx-l00-gate-n0-k0.anep")
PACK_SHA = "9b173f05bc369532d4728b11525ed2c4081e700799d980e91913a0c690006a54"
WEIGHTS = Path.home() / "scratch/wfn-dual/shexp-npy/blk.0.ffn_gate_shexp.weight.npy"
WEIGHTS_SHA = "50e425e2d14da06c08a985269b32fc4022f0bc1b235c04ba5dd359e1d7b1bb06"
NODES = ("/sys/kernel/debug/ane/resident", "/sys/kernel/debug/ane1/resident")
CALL = struct.Struct("<IIQIIIIQQQQII")
WIDTH, ROWS = 256, 32


def oracle(weights):
    x = (np.random.default_rng(5).standard_normal((ROWS, WIDTH)) * 0.5).astype("<f2")
    w = np.load(weights, mmap_mode="r")[:WIDTH, :WIDTH]
    return x, x.astype(np.float64) @ w.astype(np.float64).T


def check(y, expected):
    measured = y.astype(np.float64)
    if not np.isfinite(measured).all():
        raise ValueError("ANE returned a non-finite value")
    error = np.max(np.linalg.norm(measured - expected, axis=-1) / np.linalg.norm(expected, axis=-1))
    if error > 0.002:
        raise ValueError(f"ANE normalized L2 error {error} exceeds 0.002")
    return float(error)


def retain(stack, path):
    fd = os.open(path, os.O_RDWR)
    stack.callback(os.close, fd)
    os.write(fd, f"retain {PACK.name} 0x30000000 0x30008000 0x280 0x30010000 1".encode())
    handle = int(os.read(fd, 256).decode().strip(), 16)
    if not handle:
        raise RuntimeError(f"no resident handle on {path}")
    return fd, handle


def rows_on(engine, x, y):
    fd, handle = engine
    for inp, out in zip(x, y, strict=True):
        req = bytearray(CALL.pack(1, 0, handle, 5, 4, inp.nbytes, out.nbytes,
                                  inp.ctypes.data, out.ctypes.data, 0, 0, 0, 0))
        fcntl.ioctl(fd, 0xC0484801, req)
        if CALL.unpack(req)[11] != out.nbytes:
            raise RuntimeError("short ANE output")


def main():
    print("RUNNER-START", flush=True)
    if Path("/proc/sys/kernel/random/boot_id").read_text().strip() != BOOT:
        raise RuntimeError("unexpected M6 boot")
    for path, expected_sha in ((PACK, PACK_SHA), (WEIGHTS, WEIGHTS_SHA)):
        with path.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != expected_sha:
                raise RuntimeError(f"artifact changed: {path}")
    x, expected = oracle(WEIGHTS)
    y = np.empty_like(x)
    timings = {"ane0": [], "ane1": [], "dual": []}
    errors = {}
    with open("/var/tmp/ane-run.lock") as lock, ExitStack() as stack:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        print("ANE-LOCK-ACQUIRED", flush=True)
        engines = []
        for path in NODES:
            engine = retain(stack, path)
            print(f"ANE-RETAINED {path}", flush=True)
            rows_on(engine, x[:1], y[:1])
            errors[path] = check(y[:1], expected[:1])
            print(f"ANE-SMOKE-OK {path}", flush=True)
            engines.append(engine)
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            def dual():
                half = ROWS // 2
                calls = (pool.submit(rows_on, engines[0], x[:half], y[:half]),
                         pool.submit(rows_on, engines[1], x[half:], y[half:]))
                for call in calls:
                    call.result()

            dual()
            errors["dual"] = check(y, expected)
            for order in (("ane0", "dual", "dual", "ane0", "ane1"), ("ane1", "dual", "dual", "ane1", "ane0")) * 5:
                for arm in order:
                    start = time.perf_counter_ns()
                    if arm == "dual":
                        dual()
                    else:
                        rows_on(engines[int(arm[-1])], x, y)
                    timings[arm].append(time.perf_counter_ns() - start)
                    errors[arm] = max(errors.get(arm, 0.0), check(y, expected))
    print(json.dumps({"boot_id": BOOT, "pack_sha256": PACK_SHA, "weights_sha256": WEIGHTS_SHA,
                      "rows": ROWS, "width": WIDTH, "batch_ns": timings, "max_row_rel_l2": errors}))


if __name__ == "__main__":
    main()
