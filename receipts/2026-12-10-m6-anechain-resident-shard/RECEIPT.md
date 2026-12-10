# R16 — ane_chain resident LRU + IOVA-class dual-ANE shard, matched ABBA (m6-host, H18)

**Verdict: PASS.** The default-on resident+shard path converts the R15
call-phase win into end-to-end throughput: a 32-program chain in 10 rounds
runs **9.46x** faster sharded across both engines than on one.

## Method

- `tools/ane_chain.py` (omarchy-ane PR #716) on the w82 shexp m64 fixture
  `blk0-gate-A`, real model weights; 32 programs x 10 rounds = 320
  embedded calls per arm; A/B/B/A order.
- Arm A `[/dev/accel/accel0]`: 32 distinct-IOVA programs on a 16-slot
  engine -> bounded LRU thrash (every step a miss after slot 16).
- Arm B `[/dev/accel/accel0, /dev/accel/accel1]`: class-aware shard places
  the 16 slot classes' sibling pairs disjointly -> 16+16 resident.
- Parity: per-program call digests identical across all 320 steps and all
  four runs.

## Results (boot 1f8691df, kernel 7.3.0-m6-union+)

| run | wall | retained | evicted |
|---|---|---|---|
| A0 (accel0) | 8.77 s | 320 | 304 |
| B1 (dual) | 0.92 s | 32 | 0 |
| B2 (dual) | 0.93 s | 32 | 0 |
| A3 (accel0) | 8.76 s | 320 | 304 |

Means: A 8.765 s, B 0.926 s -> **9.46x**. Each engine of arm B ran 160
calls with 16 resident, zero evictions.

Significance: under the pre-change code arm A died at program 17 with a
colliding retain (EINVAL'd stream bind = domain-wedge class). The change
turns that into either managed eviction (one engine) or full residency
(two engines), and keeps hot-loop retain/evict at zero for expert sets
that fit the slot bound.

Raw data: `abba-report.json`.
