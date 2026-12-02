# Apple Neural Engine experiments on Linux

[![Sponsor](https://img.shields.io/badge/Sponsor-%E2%9D%A4-pink)](https://github.com/sponsors/joshuaswarren)

## The projects

Part of the Omarchy on Apple Silicon ecosystem:

- [omarchy-mlx](https://github.com/joshuaswarren/omarchy-mlx) — MLX on the Apple GPU under Linux, and Core ML models on the Neural Engine.
- [omarchy-ane](https://github.com/joshuaswarren/omarchy-ane) — Linux driver for the Apple Neural Engine: DRM kernel modules and libane.
- [mil-hwx-compiler](https://github.com/joshuaswarren/mil-hwx-compiler) — compiles Core ML MIL into ANE programs on Linux (M1/M2 targets).
- [metal2vk](https://github.com/joshuaswarren/metal2vk) — translates Metal compute kernels to Vulkan SPIR-V with open tools.
- [mesa-1](https://github.com/joshuaswarren/mesa-1) — Mesa fork carrying the Honeykrisp Vulkan driver work for Apple silicon.
- [omarchy-cluster](https://github.com/joshuaswarren/omarchy-cluster) — one local model split across Macs on macOS and Omarchy Linux.
- [omarchy-apple-dev](https://github.com/joshuaswarren/omarchy-apple-dev) — build and ship iOS apps from Omarchy Linux, no Xcode or Mac.
- [omarchy-egpu](https://github.com/joshuaswarren/omarchy-egpu) — eGPU setup, diagnostics and measured local-inference results on Omarchy Linux.
- [ane-baremetal](https://github.com/joshuaswarren/ane-baremetal) — runs a Neural Engine program on bare metal, loaded over the m1n1 debug USB, no OS.
- [coreglass](https://github.com/joshuaswarren/coreglass) — profiler that shows where local inference loses speed on Apple Silicon Linux.
- [omarchy-inference-fleet](https://github.com/joshuaswarren/omarchy-inference-fleet) — reproducible, pinned single-node MLX inference baselines.
- [remnic](https://github.com/joshuaswarren/remnic) — local-first memory and context for AI agents.
- Platform upstream: [omarchy-mac](https://github.com/omacom/omarchy-mac) — Omarchy on Apple Silicon Macs.

This repository tests the Apple Neural Engine on Linux.
The target is an M1 MacBook Pro with Omarchy and the aurora kernel.
The scripts compare ANE output with numpy on real hardware.

The latest results are in the [Linux ANE article](https://joshuawarren.com/blog/ane-linux-crossover/).
Every headline number has a matching receipt in `receipts/`.

## Current parity (2026-12-02)

The newest paired Linux and macOS cells on the same Mac. The ratio is the share
of macOS speed: Linux/macOS for rates and macOS/Linux for times, so 1.00x is
parity and higher is faster on Linux. Each row names the Linux stack it ran on.
The dated sections further down are the earlier history of these cells.

| Mac | Cell | Linux | macOS | Ratio | Linux stack | Measured | Receipt |
|---|---|---:|---:|---:|---|---|---|
| 13-inch M1 MacBook Pro | GPU, Qwen3.8-2B 4-bit decode, ctx 512 | 52.31 tok/s | 49.06 tok/s | 1.066x | Mesa `53ad9af196f5`, wheel `+d56f6af03` | 2026-11-27 | [omarchy-mlx parity card](https://github.com/joshuaswarren/omarchy-mlx#how-close-to-macos) (`#1138`) |
| 13-inch M1 MacBook Pro | GPU, Qwen3.8-2B 4-bit prefill, ctx 512 | 517.58 tok/s | 347.33 tok/s | 1.490x | Mesa `53ad9af196f5`, wheel `+d56f6af03` | 2026-11-27 | same card (`#1138`) |
| 16-inch M1 Max MacBook Pro | GPU, Qwen3-4B 4-bit decode, ctx 512, shipped kernel | 98.51 tok/s | 104.53 tok/s | 0.942x | Mesa `53ad9af196f5` | 2026-11-27 | same card (`#1203`) |
| 16-inch M1 Max MacBook Pro | same cell, PMP memory DVFS on | 107.16 tok/s | 104.53 tok/s | 1.025x | Mesa `53ad9af196f5`, wheel `+3603d8b07`, `apple_pmp` on | 2026-11-27 | same card (`#1117`) |
| 14-inch M2 Max MacBook Pro | GPU, Qwen3.8-2B 4-bit decode, ctx 512 | 215.41 tok/s | 212.82 tok/s | 1.012x | Mesa `53ad9af196f5`, wheel `+3603d8b07` | 2026-11-27 | same card (`#1101`) |
| 14-inch M2 Max MacBook Pro | GPU, Qwen3-4B 4-bit decode, 23-token prompt | 91.15 tok/s | 122.79 tok/s | 0.742x | packaged mlx-omarchy `+9f222b2f`, kernel 7.3.0-2 lab build | 2026-11-29 | `receipts/2026-11-29-m2-macos-4b-decode-pair.md` |
| 13-inch M1 MacBook Pro | ANE, whole Parakeet encoder | 137.914 ms | 111.56 ms | 0.809x | kernel 7.1.12-2-12.6-sep in-tree `ane` module | 2026-10-11 | `receipts/2026-10-11-m1-macos-parakeet-paired` |
| 16-inch M1 Max MacBook Pro | ANE, whole Parakeet encoder, clock level 5 | 199.04 ms | 137.39 ms | 0.690x | omarchy-ane level 5 build (released in 0.5.7) | 2026-10-30 | omarchy-ane [level 5 receipt](https://github.com/joshuaswarren/omarchy-ane/blob/main/receipts/2026-10-30-ane-level5-soak/README.md), [macOS pair](https://github.com/joshuaswarren/omarchy-ane/blob/main/docs/parakeet-encoder-pairs.md) |
| 13-inch M1 MacBook Pro | Parakeet, mel + encoder + TDT stage sum, fixture clip | 252.2 ms | 268.5 ms | 1.065x | mlx-omarchy `2c08e72dd`, kernel 7.1.13-3-2 | 2026-10-02 | `receipts/2026-10-02-jwm1-parakeet-tdt-h142-h143` |
| 16-inch M1 Max MacBook Pro | Parakeet, warm total, 10.4 s fixture | about 795 ms | 261 ms | 0.328x | mlx-omarchy `rw10` wheel, Honeykrisp `poll9d949d4` | 2026-09-29 | `receipts/2026-09-29-m1max-parity-table` |

- The GPU card rows have greedy output equal to macOS. On the 23-token M2 Max
  pair the greedy token streams are also bit-identical across the two systems.
- On the 13-inch, the stage sum passes on four of five clips. The 1 s clip
  with no tokens is still a loss (180.6 ms against 171.5 ms, 0.950x).
- The 16-inch Parakeet row predates the ANE clock level 5 change. It has no
  newer paired run.
- The 13-inch Qwen ANE staged-decode cells (decode 1.49x, TTFT 0.84x, e2e
  0.69x on omarchy-ane `5ecff86`, 2026-09-25) have no newer run. They stay in
  the matrix below.
- The 14-inch M2 Max ANE and Parakeet cells have no Linux run yet.

## Device state

T8103 (M1) has a bound ANE (historical, prior Linux boots). Persistence is a systemd unit that binds the device at boot. Schema-4 add-mul, tiny select, 1x1 conv, and `(1,256,128)` and `(32,256,128)` linear are exact fp16. The exported add family is exact too: re-exported 1x512 and 1x896 both returned exact, status 0, on 2026-09-14 (`receipts/2026-09-14-1x896-export-fix.json`). The earlier 1x896 `-110` was a converter defect chain, fixed on main: hardcoded td_size over-fetching the task (`8e89936`), the task record left unmasked (`a29a395`), the coefficient stream read from byte 0 of the weight blob instead of its declared payload offset, and the nchw header stamped at the 64-byte-padded convention instead of the task's own tile-DMA geometry (`52a3211`). The exported family's task puts its source on channel 4 and its destination on channel 5, the reverse of libane's positional layout, so it needs the derived-channel libane from omarchy-ane `ane-parity` `20d24ad` (`receipts/2026-09-14-1x896-channel-polarity.json`); that commit is not on omarchy-ane `main`.

T6001 (M1 Max) has `/dev/accel/accel0` live. SET follows runtime PM: SET0 reads `ACTUAL=0` while suspended and `0xf` after `open(accel0)` via genpd, no userspace write. Do not write SET `0xf`. The same add-mul, tiny select, 1x1 conv, and both linear shapes are exact and match T8103. The re-exported 1x512 and 1x896 also returned exact, status 0 (`receipts/2026-09-14-t6001-export-family.json`). A live overlay is not the packaged DTB: the packaged T6001 DTS exists only on omarchy-linux `feature/t6001-ane-bind` `9247b41`, unmerged. The omarchy-ane `main` `8554583` T6001 driver is being rebuilt on the lifecycle-correct base (bring-up scaffolding and GEM/ref bugs); the T6001 bind on main is a proven bring-up, not the shipping driver.

The out-of-box install plan is [docs/omarchy-ane-out-of-box-plan.md](docs/omarchy-ane-out-of-box-plan.md). The kmod is SoC-gated. Do not GRUB a whole-tree DTB.

Older Qwen speed and parity numbers are in `receipts/` and [crossover results](docs/crossover-results.md).

## Qwen3.8 MLX decode and prefill matrix (2026-09-21)

Measured Qwen3.8 decode and prefill rates on Apple M-series laptops with the
mlx runtime: Apple Metal on macOS and the omarchy Vulkan backend on Omarchy
Linux. Same physical SoC is paired across both operating systems where a
switch was possible. Numbers are greedy (temperature 0) with a fixed
100-prompt corpus, 32 generated tokens, warmup runs, then measured repeats;
each receipt records the runtime distribution and version, the OS, the model
and tokenizer hashes, the selected backend and adapter evidence, thermal
readings, medians with dispersion, and an ordered per-record token hash.

The 2-bit-identical model file (Qwen3.8-2B, 4-bit mlx, 1,059,404,429 bytes)
is byte-identical on every host. Results are preliminary until each cell is
re-run with the corrected metadata harness; the run script is
`benchmarks/qwen38-mlx-bench.py` (native runtime) and
`benchmarks/qwen38-serve-bench.py` (OpenAI-compatible server clients).

| Hardware | OS | Model | Backend | Prefill (tok/s, median) | Decode (tok/s, median) |
|---|---|---|---|---|---|
| M1, 8 GB | Omarchy | Qwen3.8-2B 4-bit | mlx omarchy Vulkan | 17.8 (preliminary) | 18.4 (preliminary) |
| M1 Max, 64 GB | Omarchy | Qwen3.8-2B 4-bit | mlx omarchy Vulkan (adapter: Apple M1 Max G13C) | 36.6 (52.6 pure 512, single-run) | 34.2 |
| M2 Max | Omarchy | Qwen3.8-2B 4-bit | mlx omarchy Vulkan (adapter: Apple M2 Max G14C) | 47.2 (75.8 pure 512, single-run) | 45.0 |
| M1 Max, 64 GB | Omarchy | Qwen3.8-27B Q4_K_M | llama.cpp Vulkan (production server) | n/a (TTFT 2.3 s median) | 7.2 |

Notes and honesty rules for this table:

- The mlx omarchy backend refuses any non-Apple Vulkan physical device by
  default (admission check in the shipped runtime), and a loader trace during
  execution names the Apple adapter (M1 Max G13C / M2 Max G14C) as the
  enumerated device, so the measured cells ran on the Apple GPU, not llvmpipe.
- Prompt-through-first-token rates and pure prefill (512-token prompt, no
  generated token, recorded as `pure`; single run, prompt derived from the
  same corpus file by join-and-repeat to 512 tokens) are separate metrics; the prefill
  column is prompt-through-first-token unless marked pure. The 27B row is an
  API-client measurement of a thinking model whose 32 generated tokens are
  mostly reasoning tokens; TTFT is given in seconds instead, and the rate is
  an SSE chunk rate until a usage-verified rerun.
- Outputs are deterministic per host across passes. Token streams are NOT
  byte-identical across hosts, so no cross-operating-system or cross-SoC
  ratio is claimed as parity: with verified identical inputs, 8 of 10
  prompts matched byte-exactly and 2 diverged at token 19 or later.
- macOS cells are pending an owner-approved operating system window; they
  will be added with the same protocol when measured. (Superseded 2026-09-24:
  the macOS denominators were measured — see the parity matrix below.)
- Raw per-run receipts stay outside the repository.


## Three-laptop parity matrix (2026-09-25)

Measured parity state for the three surfaces (GPU Qwen3.8-2B, ANE whole
encoder, Parakeet) on m1-host (T8103), m1max-host (T6001), and m2-host
(T6021), against same-SoC macOS denominators. The bar is >=1.00x macOS
throughput and <=1.00x latency. The m1-host Qwen ANE staged cells meet the
bar; every GPU and Parakeet cell is still below macOS.
Every value is quoted from a committed receipt; a value that exists in no
receipt is marked `unreceipted` instead of dropped.

| Host | Cell | Linux | macOS | Ratio | Verdict | Receipt |
|---|---|---|---|---|---|---|
| m1-host | Qwen decode | 37.52 tok/s (p10 37.41), pin dbf704971617fdfc identical on omarchy-ane 9a0ec81 + wheel af737871e | 47.05 tok/s | 0.79x | FAIL | `receipts/2026-09-25-jwm1-parity3-main-battery` |
| m1-host | Qwen prefill-512 | 217.59 tok/s (1-pass digest 486872c4 identical) | 343.73 tok/s | 0.63x | FAIL | `receipts/2026-09-25-jwm1-parity3-main-battery` |
| m1-host | Qwen TTFT | 50.88 / 49.67 tok/s (r1 / p10) | 99.12 tok/s | 0.51x | FAIL | same |
| m1-host | Qwen e2e (32 new tokens) | 1.0883 s | 0.7898 s | 0.72x | FAIL | same |
| m1-host | ANE whole encoder | 138.03 ms median with the CPU-cluster boost held (171.04 ms when it lapses mid-submit); 137.95 ms on the installed 5ecff86 battery | 113.12 ms | 0.82x | FAIL | `receipts/2026-09-25-jwm1-ane-dvfs-boost` (5ecff86 install verified in `receipts/2026-09-25-jwm1-kernels2-clean`) |
| m1-host | ANE gate battery | runtime+primitive+bundle PASS on kmod 9a0ec81 + wheel af737871e (bundle C++ 34/34, 5904/5904; h13 python 15/15 after ce91f5b8e) | n/a | n/a | PASS (correctness) | `receipts/2026-09-25-jwm1-parity3-main-battery` |
| m1-host | Qwen ANE staged decode (max_len 50) | decode 8.23 tok/s (n=100); post-fix re-run: decode 1.4926x, TTFT 0.9677 s, e2e 0.6905x, 100/100 tokens exact, sweeps 3/3 | decode 5.625 tok/s, TTFT 1.189 s, e2e 6.718 s | decode 1.49x, TTFT 0.84x, e2e 0.69x | PASS (all three metrics) | `receipts/2026-09-25-jwm1-qwen-ane-layout-gate`; re-run `receipts/2026-09-25-jwm1-qwen-ane-ttft-rt`; TTFT root cause corrected to CPU-cluster DVFS coupling, durable fix omarchy-ane 5ecff86 (`receipts/2026-09-25-jwm1-ane-dvfs-boost`) |
| m1-host | Qwen ANE prefill-512 (max_len 513 export) | 14.36 tok/s (median of 3 walls, runner 95fe3fe boundary) | 11.74 tok/s (same staged-decode geometry, max_len 513) | 1.223x | PASS | `receipts/2026-09-25-qwen-ane-export-513` (replay 368/368 byte-identical to the macOS 513 goldens) |
| m1-host | Parakeet warm pipeline | current-stack whole-pipeline warm median 739.7 ms (TDT host loop on GPU, combined-parakeet lane); older certified boundary baseline 298.6 ms; parity4's 529 ms re-measure was the ~1.8x slow-engine state (ANE clock lever open). Today, bit-exact: mel 22.06 -> 19.36 ms (mel-DFT two-frames-per-workgroup landing), TDT chain 155.5 -> 151.1 ms (rtmod trace hygiene), encoder exec 140.3-141.1 ms (golden PASS on ane a9a5f60/5ecff86); TDT kernel-count fusion falsified 4.7x slower | 271 ms (rep10) | 0.37x current stack; 0.91x best-certified boundary | FAIL (falsified levers: parity4 fusion/mel variants, parity10 TDT fusion; landed levers: mel-DFT two frames per workgroup, rtmod trace gating; open lever: firmware-mediated ANE clock) | `receipts/2026-09-25-jwm1-parity4-falsifications-and-ane-regression`; `receipts/2026-09-25-jwm1-parakeet-golden-rerun`; `receipts/2026-09-25-jwm1-kernels-gpu-breakdown`; `receipts/2026-09-25-jwm1-parity10-parakeet-tdt-mel`; `receipts/2026-09-25-jwm1-kernels2-clean` |
| m1-host | Parakeet transcript | db501a8c, hidden 554a3d66 x3 on af737871e wheel + 9a0ec81 kmod | match | parity | PASS (correctness) | `receipts/2026-09-25-jwm1-parity3-main-battery` |
| m1max-host | Qwen decode | 77.33-77.48 tok/s; installed since the measurement: cpufreq-floor.service (+4.3% decode) and the dep-skip barrier trim (+0.8%, +0.65 tok/s) | 180.38 tok/s (earlier protocol: 179.47) | 0.43x | FAIL | `receipts/2026-09-24-launch-sink2/macos-t6001-denominators/qwen38-macos-metal.json`; levers `receipts/2026-09-25-jw16-levers3` |
| m1max-host | Qwen prefill-512 / TTFT / e2e | not run | 1326.05 tok/s / 359.98 tok/s / 0.2081 s | - | NOT RUN (Linux leg) | same |
| m1max-host | ANE whole encoder | 440.7 ms encoder stage under the resident ANE worker (whole-encoder pipeline 1825 -> 892.9 ms, -65% stage; earlier const-cache knob c59cc91 measured 1631.7 ms) | 140.9 ms (CoreML, bit-exact; 09-24 10-rep window 141.18) | 0.32x | FAIL | `receipts/2026-09-25-jw16-levers6/artifacts/part2/RESULTS.md`; macOS window `receipts/2026-09-25-jw16-levers5` |
| m1max-host | ANE firmware | release sequence runs, stalls before HELLO | n/a | n/a | NOT RUN (no inference path) | `docs/t6021-ane-bringup-findings.md` in omarchy-ane, sections 4-5 |
| m1max-host | Parakeet total | 892.9 ms total, RTF 0.0856 (was 2463.0/2480.4 ms; baseline 2572.3 ms) | 264 ms full pipeline (mel 15, encoder 140.9, tdt+decode 102) | 0.30x | FAIL | `receipts/2026-09-25-jw16-levers6/artifacts/part2/RESULTS.md` (both sides) |
| m1max-host | Parakeet transcript | 104/104 match, db501a8c pins | match | parity | PASS (correctness) | same |
| m2-host | Qwen GPU | not run on the main-tip battery; Sep-23 qualified stack measured decode 72.58 / prefill-512 906.84, stale vs mlx-omarchy main | 179.0 / 1109.82 tok/s | 0.40x / 0.82x (stale stack) | FAIL (stale stack); NOT RUN (current) | `receipts/2026-09-24-m2-gpu-parakeet-prep`; `receipts/2026-09-23-m2-gpu-qwen38`; `receipts/2026-09-23-m2-macos-denominator` |
| m2-host | ANE encoder | no inference path; firmware release sequence proven (status 0x28) on T6021 and T6001; with the VENC power leg up the firmware reaches its service loop; mailbox FIFO queued, never drained, no HELLO; the 09-25 early-release dry image fell to recoveryOS, both fallbacks intact | 90.71 ms, bit-exact vs Linux gold | n/a | NOT RUN | omarchy-ane `docs/t6021-ane-bringup-findings.md` sections 12-13; `receipts/2026-09-25-m2-mailbox-api`; `receipts/2026-09-25-m2-early-release`; `receipts/2026-09-23-m2-macos-denominator` |
| m2-host | Parakeet | never run (structurally blocked: T6021 ANE unavailable) | rep10 0.167 s, 107 tokens — MISMATCH vs golden 104 | n/a | NOT RUN (Linux); denominator flawed (macOS) | `receipts/2026-09-24-m2-gpu-parakeet-prep`; `receipts/2026-09-23-m2-macos-denominator/m2-macos-window/parakeet-20260923T145525` |

Notes:

- Ratios are fraction-of-macOS: Linux/macOS for rates, macOS/Linux for
  latencies. A FAIL is recorded as measured; no acceptance criterion was
  lowered.
- Receipt sets that previously lived only on side branches
  (`agent/jwm1-macos-baselines`, `agent/ane-static-start` lineage,
  `lane/jw16-parakeet-recover-clean`, `lane/m2-fwstart`, plus the M1 Max
  lane receipts merged at caabc0f) are integrated into main by
  `integration/receipt-branches-20260925`; every citation above now
  resolves on main. `.local/`, `.work/`, `receipts-work-*` scratch and
  files over 1 MiB were excluded.
- m1-host GPU values are the n=100 re-measurement on the landed main tip
  (mlx-omarchy tree `024d4fe60`; records pin `dbf704971617fdfc`,
  bit-identical to the T6001 pin). The earlier same-day leg measured
  decode 36.37 / prefill 219.2 / e2e 1.1145 — run noise, same FAIL.
- Value corrections against the earlier ticket wording: the m2-host macOS
  encoder median is 90.71 ms (90.73 is rep 7), the m2-host macOS Parakeet
  rep10 inference is 0.167 s, and the current m1max-host macOS decode
  denominator is 180.38 tok/s (179.47 was the earlier protocol). The
  m1max-host macOS ANE denominator (141.18 ms) lives inside the committed
  `t6001-macos-denominators.tgz` (gzip members are invisible to a text
  grep; verified by extraction, tar sha256 `968d5c5b…`).
- 2026-09-25 evening fold: the m1-host Qwen ANE staged cells (layout gate,
  TTFT re-run, 513 prefill export) are receipted PASS. The m1max-host
  encoder and Parakeet totals are re-based on the resident ANE worker
  (levers6 part 2) against that receipt's own 264 ms macOS denominator.
  Same-cell macOS denominators differ by measurement window (ANE encoder:
  140.27 levers3 / 140.9 levers6 / 141.18 launch-sink2 tgz); each ratio
  quotes the window paired with its Linux value. The 5ecff86 boost module
  is installed on m1-host (`receipts/2026-09-25-jwm1-kernels2-clean`).
- The m1-host Parakeet row is the combined-parakeet lane (warm reps
  1588.2/1597.8 ms after a cold rep). The same receipt also holds a faster
  current-stack whole-pipeline warm median of 739.7 ms with the TDT host
  loop moved to GPU — still 0.37x, still FAIL. Neither meets the bar.
- The m2-host GPU/Parakeet cells are staged behind `tools/m2-window`
  (kit re-measures mlx-omarchy main on the next window). The `90154f0d`
  wheel id quoted for that kit appears in no receipt.

Nothing in this table is done until every performance cell reads
>=1.00x macOS throughput and <=1.00x latency.

## m1-host same-protocol paired GPU cells (2026-09-28)

The Qwen decode/prefill rows above compare a later Linux stack with the 2026-09-23 macOS
denominators (10 prompts x 32 tokens, one 512-token prefill), which is not the protocol the newer Linux cells use.
One macOS window on the same M1 re-measured the exact cells (`qwen38-mlx-bench.py`, temp 0 greedy, warmup 2, n=5 per cell;
model mlx-4Bit 0867d98b). Linux: installed wheel 42fbbc5, honeykrisp. Raw: `receipts/2026-09-28-jwm1-macos-parity-legs/`.

| Cell | Linux | macOS | Linux/macOS | Verdict |
|---|---:|---:|---:|---|
| prefill 512 tok/s | 242.14 | 345.31 | 0.701 | FAIL |
| prefill 1024 tok/s | 240.40 | 345.76 | 0.695 | FAIL |
| prefill 2048 tok/s | 235.57 | 341.80 | 0.689 | FAIL |
| decode 64 tok/s | 39.22 | 49.36 | 0.795 | FAIL |
| decode 128 tok/s | 38.26 | 49.26 | 0.777 | FAIL |
| decode 256 tok/s | 37.63 | 49.33 | 0.763 | FAIL |
| whole-encoder ANE ms (bit-exact both) | 138.86 | 113.24 (ane) / 112.85 (all) | 0.815 | FAIL |
| Parakeet fixture (104 tok, transcript == golden both) | 0.92-1.6 s pipeline | 0.272 s inference, RTFx 38.45 | ~0.17-0.30 | FAIL |

Levers measured against these cells the same day (mlx-omarchy receipts `2026-09-28-jwm1-gdn-qk-scaled.md`):
q/k `rms_norm_scaled` routing shipped (bit-identical, decode +2.0%); dependency-gated barriers 1.002x (no effect);
gated-norm fusion fixed from 36% to ~1e-5 deviation but still not bit-identical, so not shipped; 64-row qmm coopmat tile 0.939x and
wider K step 0.897x/0.880x on prefill-512 (both bit-identical, both slower; not shipped). No cell reached 1.00x.

Update 2026-09-29 (`receipts/2026-09-29-jwm1-deployed-stack-cells`): the live m1-host stack now runs mlx-omarchy main 560a64424 plus the shipped mlx-lm patches and soundfile
(pins unchanged). Same-protocol Linux/macOS: prefill 0.716 / 0.715 / 0.703 (512 / 1024 / 2048), decode 0.823 / 0.809 / 0.789 (64 / 128 / 256), TTFT 1.54x latency,
Parakeet fixture ~0.82 at macOS's 'inference' boundary. Still no cell at 1.00x.

Update 2026-09-29 (later, same receipt): bit-exact fused gated norm shipped and wheel 1daa1ad5d deployed on m1-host (all pins unchanged): prefill 0.742 / 0.741 / 0.732,
decode 0.824 / 0.828 / 0.808, TTFT 1.57x latency, Parakeet warm pipeline ~0.70 incl. decoder_load. Still no cell at 1.00x.

## Qwen reference workflow

The locked macOS reference uses the real
`Qwen3.8-2B-Q4_K_M.gguf` file and ANEForge.
The model must exist on the macOS reference system.
The tokenizer command `llama-tokenize` must be in `PATH`.
Pass `--contract benchmarks/qwen38-2b-contract.json` for the exact 100-prompt
corpus. The runner then validates the model, layer count, token count, and
corpus checksum before compilation.
Run the hardware-independent checks on Linux:

```sh
uv run --with numpy python -m unittest \
  tools.test_ane_contract \
  tools.test_aneforge_qwen_reference \
  tools.test_compare_qwen_reference
```

Run a bounded macOS reference capture:

```sh
# On the macOS reference machine, from the ANEForge checkout.
PYTHONPATH="<llama.cpp checkout>/gguf-py" \
  uv run --project . --with pyyaml python tools/aneforge-qwen-reference.py \
  --model /path/to/Qwen3.8-2B-Q4_K_M.gguf \
  --prompt-corpus qwen38-prompts-10.jsonl \
  --max-new-tokens 32 --warmup 1 --repetitions 1 \
  --logits-output qwen38-reference-10-logits.npz
```

The runner writes one JSON summary and one compressed logits archive.
The archive preserves prompt lengths and repeated-run boundaries.
The comparator maps prompt IDs before it compares candidate arrays.
The complete 100-prompt capture exceeded the 900-second bound in the current
reference run.
The 100-prompt attempt and ten-prompt checksums are in `receipts/`.

## Quick start

1. Read the warning below.
2. Run `./ane-bringup.sh` after every boot.
3. Try `python3 ane-network.py`.
4. Run the checks:

   ```sh
   uv run --with numpy python -m unittest \
     tools.test_hwxv2_to_anec \
     tools.test_production_anec_probe \
     tools.test_ane_contract \
     tools.test_aneforge_qwen_reference \
     tools.test_compare_qwen_reference
   ```

## Documentation

- [Fresh HWX usage](docs/fresh-hwx-usage.md): conversion and device parity.
- [Static graphs](docs/static-graphs.md): reusable graphs and submissions.
- [Crossover results](docs/crossover-results.md): speed and model results.
- [Out-of-box ANE install](docs/omarchy-ane-out-of-box-plan.md): SoC-gated kmod, no whole-tree DTB.
- [Apple Core AI reference](docs/apple-coreai-reference.md): export guidance.

## Main tools

| File | Purpose |
|---|---|
| `ane-bringup.sh` | Run the device recovery ladder. |
| `ane-network.py` | Run a two-layer MLP. |
| `ane-runtime.py` | Own persistent buffers and submit GEMM work. |
| `ane-qwen-model.py` | Run the 24-layer Qwen token step. |
| `tools/qwen-token-runtime.py` | Keep Qwen recurrent and attention state on the ANE. |
| `ane-head-bench.py` | Measure the tied output head. |
| `ane-static-loop.py` | Run a reusable static graph. |
| `tools/` | Convert HWX files and run fresh-format probes. |
| `tools/aneforge-qwen-graph.py` | Compile and run a Qwen-shaped SwiGLU graph through ANEForge. |
| `tools/production-anec-sequential.py` | Execute production tasks one at a time. |
| `tools/staged-convert.py` | Convert the staged 38-program decoder HWX set to Linux `.anec`. |
| `tools/staged-decode-runtime.py` | Chain the staged 38-program Qwen decoder on the ANE (resident states, generation with the ANE tiled lm_head). |
| `tools/staged-decode-verify.py` | Verify the staged chain byte-for-byte against the Apple e5rt captures. |
| `patches/` | Hold the Linux libane patches. |
| `receipts/` | Hold command output and measured results. |

## Warning

The bring-up path can hard-reset the machine.
A wrong register write can reboot it without a panic or log.
Use netconsole when you need evidence.
A btrfs reset can lose unsynced writes.
Do not run this work on a machine that must stay available.

## Credits

- [omarchy-mac](https://github.com/omarchy-mac/omarchy-mac) provides the platform.
- [eiln/ane](https://github.com/eiln/ane) provides the reverse-engineered driver.
- [allbilly/ane](https://github.com/allbilly/ane) provides Python ANE operations.
- [Asahi Linux](https://github.com/AsahiLinux/linux) provides the kernel.

## Support

Every bit of support helps keep ane-linux-experiments alive and free. If you are able, [sponsor on GitHub](https://github.com/sponsors/joshuaswarren) or send a Lightning donation to `joshuaswarren@strike.me` to directly fund continued development and new integrations.

[![Sponsor](https://img.shields.io/badge/Sponsor-%E2%9D%A4-pink?style=for-the-badge)](https://github.com/sponsors/joshuaswarren)

If financial support is not an option, you can still make a big difference: [star the repo](https://github.com/joshuaswarren/ane-linux-experiments), share it, or recommend it to a colleague. Word of mouth is how most people find ane-linux-experiments.

## License

MIT

## Contributors

Everyone credited so far: [CONTRIBUTORS.md](CONTRIBUTORS.md).
