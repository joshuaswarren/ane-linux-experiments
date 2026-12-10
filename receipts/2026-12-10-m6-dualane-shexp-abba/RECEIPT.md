# R14 — dual-engine striped vs single-engine ABBA on real shexp m64 packs (m6-host, H18)

**Verdict: FALSIFIED.** Striping 64 programs across accel0+accel1 gives **1.007x**
end-to-end vs single-engine serial — the prior 2.3x was call-phase-only on already
resident programs. Retain/evict wall (~2.5s per dir) dominates per-dir work.

## Method

- 20 pack dirs from the w82 shexp m64 fixture (real model weights), 64 programs each
- Arm A = all programs retained + called serially on accel0
- Arm B = 16-program waves striped across accel0/accel1 (interleaved fds)
- ABBA: per-dir arm order alternates (dir i even -> A,B; odd -> B,A) to cancel drift
- Parity gate: per-call max rel L2 <= 2e-3 vs CPU reference (held: worst 5.7e-4)
- Runner: `tools/m6-dualane/` harness style, under idle-guard `holds-ane-lock`
  (must run via `sudo -n --preserve-env=ANE_LOCK_HELD_FD` — RETAIN_MEM needs
  CAP_SYS_ADMIN and the guard's lock env must survive sudo)

## Results (boot 1f8691df, kernel 7.3.0-m6-union+, queue DONE rc=0 90s)

| metric | arm A (accel0) | arm B (striped) |
|---|---|---|
| total wall | 50.166 s | 49.831 s |
| speedup B/A | — | **1.007x** |
| call_us_med (blk0-gate-A) | 366.7 us | 285.0 us |

Per-dir ratios: min 0.926, max 1.107, median ~1.01 — noise, not speedup.
Call-phase medians still show the engine-level win (366us serial vs 285us striped
when calls are the only term), but end-to-end dir wall is retain-dominated.

## Operational notes (cost of getting this number)

- `holds-ane-lock` tickets: the supervisor holds `/var/tmp/ane-run.lock`; a payload
  that flocks it deadlocks until timeout. Honor `ANE_LOCK_HELD_FD` (skip own lock
  when set) — and note `sudo` strips it, so payloads that need root must use
  `sudo -n --preserve-env=ANE_LOCK_HELD_FD`.
- The m6 ANE domain wedged at 08:36Z (foreign resident retain, `cmd 0x200` 5s
  timeout) killing three earlier attempts before they reached the device;
  recovered via union refeed (boot 1f8691df) + `modprobe ane_h18`.
- Companion H13 run on jwm1 same window: w8G rows-scaling fixture, all 4 arms
  PASS (0.065-0.072 ms/call, ms/row 0.0081 -> 0.0011 scaling).

Raw data: `abba-report.json` (per-dir walls, call medians, parity worst-case).
