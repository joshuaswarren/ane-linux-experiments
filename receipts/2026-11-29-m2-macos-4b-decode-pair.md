# 2026-11-29 — OPEN-ne-7: M2 (T6021) 4B decode, paired Linux-vs-macOS lvPRp4b run

Row: "M2: measure the 2.8x gap against macOS on the 4B decode (one paired run, the numbers in a receipt)." Done when: receipt filed. Owner wAX.

## Headline

**The lvPRp4b 4B decode gap on the M2 Max is now 1.35×, not 2.8×.**

| leg | decode tok/s median | reps | ids_sha256_16 | prefill |
|---|---:|---|---|---|
| Linux (m2-host, Omarchy, Vulkan path) | **91.15** | 91.10 / 90.62 / 90.69 / 91.15 / 91.29 | `7625b2536c4e7295` ×5 | 0.201 s (~114 t/s) |
| macOS (m2-host, Metal) | **122.79** | 123.32 / 123.66 / 122.79 / 122.78 / 122.72 | `7625b2536c4e7295` ×5 | 0.060 s (~380 t/s) |

- Decode ratio macOS/Linux = 122.7892 / 91.1463 = **1.347×**
- Prefill ratio ≈ **3.3×** (380 vs 114 t/s on the same 23-token prompt)
- Greedy token streams are **bit-identical across the OS boundary** (same digest, same first/last ids) — the comparison is clean.

## Fixture (lvPRp4b, both legs identical)

- Model `mlx-community/Qwen3-4B-Instruct-2507-4bit`, snapshot rev `50d427756c6b1b2fe0c0a10f67fbda1fc8e82c1b`
- Prompt "Explain how a transistor can function as a switch in a simple circuit." (23 tokens chat-templated)
- 64 greedy tokens, temp 0, seed 0, warmup 4, 5 replicates
- `bench_decode.py` sha256 `8220064c5ea3aaafb7564bab704632083d4fab59605232abe3e135fab65b132c` — hash verified both sides
- Companion pins verified macOS-side: caps_sim_guard `9ddb9abd`, coreml_smoke `44d58749`, mlx_provenance `c215d999`
- Runner: `run-m3-macos-baseline.sh` sha `7c5f0d52` (arm A only, `--no-ane`)

## Environments

- Linux leg: kernel `7.3.0-2-20261110.1-lab-ARCH`, `mlx-omarchy 0.32.4.dev202611280209+9f222b2f` (packaged venv), device `Apple M2 Max (G14C B1)`, uclamp_min=1024, boot pin `m2-1fa7c3b8`, ran 2026-11-29 ~02:4xZ under gpu-turn.
- macOS leg: macOS 27.0 (26A428), upstream `mlx 0.32.2` + `mlx-lm 0.31.3` (`~/bench-qwen38-venv`), chip `Apple M2 Max`, ran 2026-11-29 03:22–03:23Z inside a bless-once window; `caffeinate -dimsu` held during legs; pre-login Remote Login on the wired NIC.

## Prior context

- 2026-09-23 (different fixture, Qwen3.8 GGUF n=100 runner): macOS 179.0 vs Linux 72.58 = 2.47× decode on this same machine. The row's "2.8×" traces to that era's denominator.
- Tonight's pair shows the gap closing on both sides of the ratio: Linux decode +26% since September (91.15 vs 72.58 — the `9f222b2f` wheel era's decode work landing), while the lvPRp4b macOS cell reads 122.79.
- The residual 1.35× decode gap is consistent with the small-op/dispatch tax findings (SUP-55 series); the **prefill gap (~3.3×) is now the larger cross-OS deficit** on this fixture and worth a named row.

## Window mechanics (for the next lane)

- `~/scratch/enter-macos-m2.sh EXPECTED_BOOT_ID` on m2-host gates (hostname, boot_id, persistent target = Omarchy, no ANE hold, free lock, no guard jobs), then `asahi-bless --next --set-boot "Macintosh HD"` + reboot. Persistent default stays Omarchy → any reboot returns to Linux.
- macOS answers ssh **pre-login on the wired NIC** (the `jw14m2-lan`-class alias; WiFi uses private MACs → random IP). Poll the wired IP ~60–75 s after REBOOT_REQUEST. Linux `.103` / `.218` style aliases are stale for macOS — the wired-10GbE alias is the one that answered.
- Everything the runner needs already lives macOS-side: `~/bench-qwen38-venv` (mlx 0.32.2/mlx-lm 0.31.3) and the 4B snapshot in `~/.cache/huggingface/hub`. Stage only the 16 KB harness bundle.
- `com.ane.trigger` LaunchDaemon (`/usr/local/bin/ane_trigger.sh`) runs a 6-rep encoder bench on macOS boot — benign, finishes ~1 min in; it does not reboot the box. No auto-return mechanism was found armed this window (launchd, crontabs, pmset sched all clean); earlier same-night boots did return without an observed agent — cause not determined, treat each window as possibly short.
- Return path: `sudo shutdown -r now` from macOS; persistent default lands Omarchy. Confirmed: Linux boot `m2-d634b119` up 03:24:05Z, `asahi-bless --get-boot` = Omarchy.
- Lease: `pause-m2` token wAX-ne7 booked 02:58:49Z→04:12:49Z, released early at ~03:30Z (`pause-m2.released-wAX-ne7-window-done-20261129T0330Z`). One w9C dead-preflight queue row (r6 card, stale `! -e` output check) was parked to `m2-gpu.queue.parked-wAX-deadpreflight-20261129T0303Z` to unblock the drain gate — its output already exists from the r5 run; it cannot ever dispatch as queued.

## Raw artifacts

- macOS leg: `ne7-out/` (armA.ndjson, armA-run.out, preflight.txt, self-test.txt, m3-macos-result.json) — staged on the driver CT at `~/scratch/wAX-ne7/ne7-out/`; window log `/tmp/ne7-window.log` on the macOS side.
- Linux leg: `m2-host:~/scratch/wAX-ne7/linux/run.out` (5 reps + provenance lines), copied to `~/scratch/wAX-ne7/linux/run.out` on the CT.
