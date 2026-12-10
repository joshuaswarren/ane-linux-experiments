# wAX — GPU + dual-ANE route ABBA (m6 boot 6780f18e, union 7.3.0)

Guard ticket `wAX-m6-q4-route-abba-dualane`, pos 3 in m6-gpu.queue, admitted 02:37:19Z.
Run dir (on m6): `~/scratch/wAX/q4-multi/route-abba-20261210T023719Z/` (summary.json, per-request json + logs).
Harness: wFE's route_abba.py (unchanged) + my dual_tile_60df.py (BOOT/NODES patched) + route-tile.so.

## Result

| leg | pp tok/s | tg tok/s | wall s |
|-----|----------|----------|--------|
| A (Vulkan0=G18G only) | 56.59 | 15.81 | 13.06 |
| B (dual-ANE route) | 56.40 | 16.02 | 12.96 |

- `ane_rows: [254,254]` per request — 508 rows split evenly accel0/accel1 (assert 508-512, |diff|<=1 PASS)
- ids_exact + baseline_repeat + routed_repeat: all true (deterministic per placement)
- **cross_placement_exact: FALSE** — ANE tile is fp16 (~6e-4 rel L2); routed tokens differ from GPU-only. Expected.
- Wall delta +0.8%, decode +1.3% — mechanism proof only.

## Scaling analysis (route-tile.cpp internals)

- Hook: `ggml_mul_mat_ext` intercept on `blk.0.ffn_gate_shexp.weight` [2048,512] q8_0.
  Routes ONE 256x256 tile = (n0,k0): ANE does x[:,0:256]@W[0:256,0:256]; GPU keeps
  remaining 7/8 k-dim of rows 0-255 + all of rows 256-511. = 1/16 of the gate matmul.
- Pack inventory `/lib/firmware/q4sx-*`: 4 layers (l00-l03) x {gate,up,down};
  gate/up = n0-1 x k0-7 (16 tiles), down = n0-7 x k0-1 (16 tiles) → 192 packs.
- **Latency wall**: CALL_IO is per-row [256]→[256], ~255-364us/call measured.
  Full-gate offload = 16 calls/row x 512 rows ≈ 5ms+/row single-engine — SLOWER than GPU.
  Per-row tile routing cannot beat GPU wall-time at this granularity.
- Real speedup path = batch-row packs (w82 m64-family: 64 rows/call) for layer weights,
  or fuse k-partials into multi-k packs. q4sx are 1-row fixtures — wrong shape for offload win.

## eGPU

RX 7600 absent (union cold-init Dead End, all runtime levers exhausted — reported to Main
20261210T0232; needs dock power-cycle or w82 union-driver fix). Vulkan0 is built-in G18G.
