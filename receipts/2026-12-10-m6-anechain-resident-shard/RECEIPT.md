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

## Revision 1 (head d2698c78 — wB4 CHANGES round 1)

- **Memory bound fix**: `load_programs()` no longer retains pack bytes
  (was ~16.8 MiB traced for eight 2 MiB packs; now ~10 KiB of parsed
  metadata + path). `retain_mem` re-reads the pack on demand at retain
  time. Re-measured on the same protocol: A0 8.787476013, B1 0.930311517,
  B2 0.946692396, A3 8.763603603 → mean_A/mean_B = 8.775539808/0.938501956
  = **9.35x** (lazy re-read costs ~1.2% on arm B).
- **Payload fidelity**: arm-parity digests proved determinism only —
  `CALL_ONE`'s digest is FNV-1a of the first output surface, zeroed on
  embedded-input packs. Verification leg: all 32 programs retained via
  `AccelResident.retain_mem` (patched blob) then executed via `CALL_IO`
  with real 2048-byte row inputs; outputs vs `ref-{row}-{tile}.fp16`
  goldens: max rel-L2 **5.73e-4 on accel0 and 5.73e-4 on accel1**
  (32/32 each). Data: `fidelity.json`, `abba-report-head-d2698c78.json`.

## Revision 2 (head 3cbbc729 — wB4 CHANGES round 2)

- **Timed-path input fidelity**: `retain_mem` no longer always zeroes
  embedded input records. `_anep_unembed()` parses the io table and
  zeroes only dir-0 records that carry data, and only when the program
  will be driven by bound calls (`unembed_inputs=`). The runner marks a
  program unembed iff some step binds inputs to it; embedded-call
  programs retain unpatched so `CALL_ONE` feeds the real input.
- **Evidence the benchmarked path is the golden-checked path**: the
  A/B/B/A re-run's 32 digests are now all distinct (arm A0 p0 =
  `eea8fb86d5bd1955`); for all 32 programs, `fnv1a_u32(CALL_MULTI out |
  embedded x)` equals the `CALL_ONE` digest, and out vs
  `ref-{row}-{tile}.fp16` worst rel-L2 = **5.73e-4**.
- **Re-measured ABBA** (same protocol): A0 8.817170022, B1 0.919129970,
  B2 0.917053798, A3 8.802354158 → mean_A/mean_B = 8.809762090/0.918091884
  = **9.60x**; digests identical per program across all four runs.
  Data: `abba-report-head-3cbbc729.json`,
  `fidelity-call-one-head-3cbbc729.json`.

## Revision 3 (head ddfdf420 — wB4 CHANGES round 3)

- **Per-surface un-embed**: `_anep_unembed(blob, surfaces)` zeroes only
  the embedded input records a bound call actually names — the driver
  checks `doff/dsize` per *requested* surface (`ane_h18_res_resolve`,
  ane_h18_main.c:5056), so unbinding extra records only destroyed input
  the program still reads on `CALL_ONE`. The runner's per-program set is
  the surface ids its steps feed — always disjoint from embedded
  records (surface checks refuse embedded-surface binds) — so every
  path now retains verbatim, including mixed bound+embedded use.
  `retain_mem(unembed_inputs=)`: True = all records (direct callers
  that bind an embedded surface), iterable = those ids, falsy = none.
- **Re-measured** (same protocol): legs A0 8.9946 / B1 0.9383 /
  B2 0.9270 / A3 8.8252 → mean-pair **9.55x**; 32 distinct digests,
  parity identical; fidelity leg 32/32 fnv match, worst rel-L2 5.73e-4.
  Data: `abba-report-head-ddfdf420.json`,
  `fidelity-call-one-head-ddfdf420.json`.

## Revision 4 (head 61f537cf — wB4 CHANGES round 4)

- **Single-read retain**: `_retain` now parses the ANEP sections and io
  records from the exact buffer RETAIN_MEM pins — a pack swapped on
  disk between `load_programs` and retain can no longer desync layout,
  IOVA class or emitted calls from the resident program. The slot
  entry stores that parse; `_step` validates surfaces/output sizes
  against it. Regression test: swap the file after load, the step
  naming the new pack's surface runs, the stale-surface step is
  refused, pinned blob is the new pack.
- **Re-measured** (same protocol): legs A0 8.8537 / B1 0.9373 /
  B2 0.9353 / A3 8.8355 → mean-pair **9.45x**; 32 distinct digests,
  parity identical. Data: `abba-report-head-61f537cf.json`.

## Revision 5 (head b701d95a — wB4 CHANGES round 5)

- **Per-slot resident class**: the IOVA class now lives on each
  per-engine slot entry, not the shared `_classes` map - a pack
  swapped on disk and re-retained on engine 1 no longer rewrites the
  class of the copy still resident on engine 0, so a same-class retain
  there still frees it first. Regression test swaps spec layout
  between two `_retain` calls on different engines and asserts the
  free precedes the colliding retain (37 tests).
- **Re-measured** (same protocol): legs A0 8.8324 / B1 0.9328 /
  B2 0.9398 / A3 8.7621 → mean-pair **9.45x**; 32 distinct digests,
  parity identical. Data: `abba-report-head-b701d95a.json`.

## Revision 6 (head bab9ef44 — wB4 CHANGES round 6)

- **Lifecycle FREE failure**: the slot entry leaves the table only
  after FREE succeeds; a failed FREE marks the engine's resident
  session dead and every later step on it is refused before any ioctl
  goes out (the eviction can no longer be trusted once the kernel
  side says no). Other engines' sessions are unaffected. Regression
  test: `BusyFreeAccelDev` raises EBUSY on FREE - the victim's entry
  stays in the table, no further retain/call leaves the halted
  session, the sibling engine's session completes (38 tests).
- Unit-only change; no hardware re-run (lifecycle bookkeeping, no
  timing path touched).
