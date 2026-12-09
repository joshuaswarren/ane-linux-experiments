# Feed operator runbook — bm-ane-rung0 payload feed (jwm1 → M6)

Read this before any boot. The feed chain needs Main's word **in the same
hour** for the boot; a queue row is not that word. M6 is w73-owned — do not
touch boot order, kernel or driver state beyond what feed2 does.

## Pre-window environment check (all verified 2026-12-09 on the feed host)

- `~/m6-feed/proxyclient/tools/chainload.py` present
- `sudo -n` passwordless: `sudo -n true` rc 0 (tuxvdmtool, pkill, rm, kisd, watch all run under it)
- `~/kisd/target/release/kisd` binary present; `sudo -n tuxvdmtool` answers (0.2.0)
- `timeout`, `od`, `pkill`, `readlink`, `python3`, `sha256sum`, `dd` all on PATH

## Armed state (verified 2026-12-09 02:56Z)

On jwm1 `~/scratch/`:

| File | Pin |
|---|---|
| `w82-payload.bin` | sha256 `d4e99fd4…`, embeds `BUILD=1e1d68ce8a08` |
| `w82-payload.buildid` | `1e1d68ce8a08` (must equal the embedded banner) |
| `w82-payload.macho` | 392-byte header + verbatim payload (tail sha = payload sha) |
| `w82-payload.vmsize` | `__bss_end__` for this build (preflight fails closed without it) |
| `w82-bmn-preflight.sh` | repo sha `2c427d02` |
| `w82-bmn-feed2.sh` | patched: every external call bounded (`timeout` on i2c scan, tuxvdmtool reboot, chainload); every failure persists a receipt |
| `w82-bmn-feed.sh` | v1 shim — execs feed2. Safe. |
| `w82-verify-capture.py` | repo sha `510643c7`; every assertion traces to an uninflatable payload counter |

`*.stale` siblings are retired artifacts — never feed them.

Repo ↔ deployed mapping (this repo's `tools/`): `preflight.sh` =
`w82-bmn-preflight.sh`, `feed.sh` = `w82-bmn-feed2.sh`, `verify_capture.py`
= `w82-verify-capture.py`. Redeploy = copy the three files under those
names.

## Operator sequence

1. `bash ~/scratch/w82-bmn-preflight.sh` — must print `READY macho tail ==
   payload d4e99fd4…`. Anything else → stop; the staged bits drifted.
2. `bash ~/scratch/w82-bmn-feed2.sh` — i2c scan → tuxvdmtool debugusb
   reboot → kisd poll (35 s) → chainload (`timeout -k 5s 240s`,
   `--capture-seconds 60`) → verifier. Exit 0 = verifier PASS.
3. Receipts land under `~/scratch/w82-feed-runs/<UTC>/` on every path,
   success or `phase-fail rc=N`.

## Abort map

| Symptom | Meaning | Action |
|---|---|---|
| preflight not READY | payload/macho/vmsize drift | rebuild at repo HEAD, restage the trio |
| feed2 exits 2 early | i2c scan or tuxvdmtool reboot failed | check `~/scratch/w82-feed-runs/<ts>/` receipt; i2c bus may be wedged |
| kisd poll times out | debugusb interface didn't come up | M6-side problem; stop, report |
| chainload rc≠0 | payload didn't reach rung markers / capture empty | verifier receipt has rung markers seen |
| verifier nonzero | captured markers fail an assertion | receipt names the failing counter |

## What the verifier requires (uninflatable)

rung markers 1–7 + 13 + 14; rung2↔rung14 engine-set equality; `submits==6`
(2-engine M6); `cmp>0`; `mismatch/gold_bad/stray/unwind == 0`; early-fail on
a missing rollup.

## Rehearsing without the M6

`tools/feed_stub_rehearsal.py` rewrites feed.sh into a stubbed copy — the
hardware stages (i2c, tuxvdmtool, kisd, watch, chainload) become stubs while
preflight, the build pin, receipts, and the real verifier stay live:

    python3 tools/feed_stub_rehearsal.py <deployed feed.sh> /tmp/feed-stub.sh
    STUBCAP=<synthetic capture> STUBRC=0 bash /tmp/feed-stub.sh

Synthetic captures come from `tools/verify_capture_selftest.sh`'s generator.
Always drop a `STUBBED-RUN.txt` into the receipt dir afterward — rehearsal
receipts land in the same `w82-feed-runs/` as real boots.

## Proving the toolchain before a window

`make selftest` in bm-ane-rung0 runs both committed selftests back to back —
the capture verifier (synthetic capture + six mutants) and the PTY-driven
watch selftest — and prints `SELFTEST ALL PASS`. Run it after any checkout
drift before arming a window.
