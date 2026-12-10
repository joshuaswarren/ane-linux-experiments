# m6 dual-ANE + GPU co-execution harness (wAX, #10769)

Lane wAX harness for routing Qwen4 shared-expert rows to the dual ANE engines
on m6 (T8152, union kernel 7.3.0-m6-union+) while llama-server runs the rest of
the model on the built-in G18G GPU (Vulkan).

## Files

- `route-tile.cpp` / `route-tile.so` — LD_PRELOAD shim: interposes the ggml
  mul_mat path for designated tiles, calls resident ANE programs per row,
  falls back to GPU for everything else. Build:
  `g++ -O2 -shared -fPIC route-tile.cpp -o route-tile.so`
- `dual_tile_60df.py` — proven 32-row host-sharded batch: retains a q4sx
  layer-0 gate pack on BOTH engines (/sys/kernel/debug/ane{,1}/resident),
  shards rows 0-15 -> e0 / 16-31 -> e1, verifies fp32 oracle. Dual-ANE smoke
  result on boot 3c81962f: dual ~4.5ms vs single ~9.7ms (2.1x), rel L2 6.4e-4.
- `route_launch.py` — llama-server launcher with ANE env (`BOOT`-pinned;
  asserts boot id before starting).
- `route_abba.py` — A/B/A/B harness: Vulkan0-only vs Vulkan0+dual-ANE routed.
  Run under an idle-guard gpu-turn ticket (GPU turns must be guard rows).
- `w82-shexp-gate.py` — w82 shexp m64 batch-pack gate: 16-slot waves
  alternating engines over /dev/accel/accel{0,1} ioctls (RETAIN=5, CALL=0,
  FREE=4 via `0xc0006440|len<<16|num`), per-program rel-L2 vs ref-*.fp16 and
  A+B pair-sum vs refsum-*.fp16. Note the required (ptr,len) zero at the
  record field before the 0x1000000001 sentinel (blob offset ~0x110) or CALL
  returns EINVAL.

## Hard-won rules (receipt 2026-12-10-m6-shexp-falsify-pipeline)

- EINVAL'd RETAIN binds are TOXIC: each failed bind degrades the engine;
  repeated failures wedge the shared mailbox domain (cmd 0x200 timeout ->
  ESHUTDOWN on BOTH minors, reboot-only recovery). Stop after first EINVAL.
- Keep the P-cluster pinned (performance governor) + a DRAM busy-loop during
  ANE sessions — idle-box retains correlate with wedges (w7R power-floor
  hypothesis).
- No same-engine submit pipelining exists; cross-engine gives real 2.3x.
- Per-row call floor ~250-340us — per-row offload cannot beat GPU wall-time.
