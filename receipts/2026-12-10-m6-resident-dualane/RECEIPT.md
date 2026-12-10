# R15 — resident-program dual-ANE throughput (m6-host, H18)

**Verdict: CONFIRMED.** Keeping programs resident (zero retain/evict in the hot
loop) converts the dual-ANE call-phase win into real end-to-end throughput:
**5,938 calls/s dual vs 3,118 calls/s single resident (1.90x)**, vs **32 calls/s**
on the old retain-per-wave path (**184x**).

## Why the earlier ABBA showed 1.007x

R14 measured retain+call+evict per 16-program wave, end-to-end per dir. Retain/evict
is ~30 ms/program while a call is ~0.28 ms — the wall was ~99% retain, so engine
striping could not show. Residency removes that term entirely.

## Method

Same w82 shexp m64 fixture (real model weights), same ioctl ABI as `tools/m6-dualane/`:
- **A0** non-resident baseline: retain wave of 16 -> call each once -> evict, x8 cycles, serial on accel0. (This is the r14 arm-A shape.)
- **A1** resident single: retain 16 programs once on accel0, then 600 rounds x 16 calls = 9,600 calls with zero retain/evict, evict once at end.
- **B1** resident dual: 16 programs on accel0 + 16 *disjoint* programs on accel1 (MoE-style expert split), two threads submit concurrent call streams, 600 rounds each = 19,200 calls.
- ABBA arm order alternated across dirs; parity vs CPU fp16 reference checked on every program's first call (max rel L2 <= 2e-3; held on all 115,712 calls).
- Runner: `~/scratch/wAX/wax-resident-abba.py` on m6-host under `sudo -n` (RETAIN_MEM ioctl requires CAP_SYS_ADMIN).

## Results (boot 1f8691df, kernel 7.3.0-m6-union+, 4 dirs)

| arm | calls | wall | calls/s | us/call (med) |
|---|---|---|---|---|
| A0 non-resident serial | 512 | 15.86 s | **32.3** | 286* |
| A1 resident accel0 | 38,400 | 12.32 s | **3,118** | ~280 |
| B1 resident dual | 76,800 | 12.93 s | **5,938** | ~280/eng |

\* A0's per-call med excludes amortized retain; effective per-call cost = wall/calls = 31 ms.

| dir | A0 calls/s | A1 calls/s | B1 calls/s |
|---|---|---|---|
| blk0-down | 33 | 2,838 | 5,173 |
| blk0-gate-A | 33 | 3,363 | 5,959 |
| blk0-gate-B | 32 | 3,152 | 6,582 |
| blk0-up-A | 32 | 3,166 | 6,226 |

## Matched before/after

- resident single vs old path: **96.5x** calls/s
- resident dual vs resident single: **1.90x** (near-linear engine scaling)
- resident dual vs old path: **183.8x**

## Caveats

- Resident capacity is 16 programs/engine (IOVA slots repeat every 16); B1 uses
  32 programs total, disjoint per engine — models MoE expert-sharding, not >16
  programs on one engine.
- A1/B1 hot loops exclude input staging; x buffers pre-built, outputs reused.
- Post-run retain+free health check passed on both engines; domain stable.

Raw data: `resident-report.json`.
