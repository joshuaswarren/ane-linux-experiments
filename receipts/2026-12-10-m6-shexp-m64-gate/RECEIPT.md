# wAX — w82 shexp m64 batch-pack parity gate (m6 boot 3c81962f, union 7.3.0)

Fixture: m6:~/scratch/w82-shexp-m64-fixture/ (tar sha256 cd63a12073754b34, 20 pack dirs,
blk0-3 x {gate-A,gate-B,up-A,up-B,down}, 1536 programs/calls total).
Runner: m6:~/scratch/wAX/w82-shexp-gate.py — 16-slot waves alternating accel0/accel1,
retain via /dev/accel ioctls, per-program CALL_IO, fp16 rel-L2 vs ref-*.fp16 (gate 0.002).

## Result: SHEXP-GATE-OK — all 20 dirs PASS

- Per-program max_rel_l2: 0.00044 – 0.00059 across all dirs (worst blk0-down 5.88e-4)
- A+B pair-sum vs refsum-*.fp16: all 8 pairs ≤ 6.3e-4 (64 rows each)
- Median call latency: 316–375us per program call (1 row)
- No kernel faults during run (kernel.kmsg clean)

## ABI note (for NOTES.md)

CALL ioctl EINVALs until the (ptr,len) qword pair at record offset +16 (blob off 0x110,
the pair immediately before the 0x1000000001 sentinel) is zeroed — same patch as the
wide fixture's `input_record` field, undocumented in this package.

## Timing context

1536 per-row calls ≈ 45-50ms sequential per engine-set. Per-row call latency makes
whole-layer ANE offload a wall-time LOSS vs GPU (~2ms/layer). Real speedup needs
multi-row-per-call packs (asked w82) or async stream overlap (needs ggml surgery).
