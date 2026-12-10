# R97 - jw16 batch decode, N=8 concurrent streams, Qwen3-4B

Lane: wAX. Row R97 (Main, 2026-12-10 ~01:30): "batch decode: N=8 concurrent
streams on jw16 4B, aggregate tok/s. Done when: concurrency receipt."

## Result

| leg | device | round | aggregate tok/s | mean TTFT (s) | wall (s) |
| --- | --- | --- | --- | --- | --- |
| B60 | Intel Arc Pro B60 (BMG G21, xe, Vulkan0) | warmup | 22.57 | 1.77 | 11.34 |
| B60 | | 0 | 21.29 | 0.669 | 91.72 |
| B60 | | 1 | 23.09 | 2.72 | 84.58 |
| G13C | Apple M1 Max GPU (aurora/Borealis, Vulkan1) | warmup | 19.56 | - | 13.09 |
| G13C | | 0 | 24.50 | 0.33 | 79.69 |
| G13C | | 1 | 24.52 | 0.36 | 79.61 |

Per-stream decode rate ~2.6-3.1 tok/s on both devices; 8 slots served
concurrently by llama-server --parallel 8, continuous batching.

## Method

- Model: Qwen3-4B-Instruct-2507 Q4_K_M (2.5 GB GGUF), -ngl 99, ctx 16384
  (2048/slot), temp 0, 256 max_tokens/stream, 8 distinct prompts.
- Metric: aggregate_tok_s = sum(usage.completion_tokens) / wall of 8
  simultaneous stream=true chat/completions (serve_bench.py convention).
- Fresh server process per leg; device picked by name match, not index.
- Kernel 7.3.0-2-20261110.1-lab-ARCH, boot 95bc6cf4; llama.cpp
  build-vulkan-b60 (v1.1.1-dev, commit 0570c970).

## Notes

- G13C edges out the B60 (~24.5 vs ~22.2 median). The B60 leg ran with only
  7.3 GB free of 24 GB - a co-resident consumer was on the card; the gap is
  not proven driver-level. Both legs decode-bound, batch scales roughly
  linearly vs the ~2.6-3.1 tok/s single-stream rate.
- jw16 reset twice earlier in the window (w76 kernel wheel + wB2 crash);
  first submission quarantined as row-live-at-reset, released with evidence
  (deliberate `systemctl reboot`, journal -b -1), resubmitted with a renamed
  command and ran clean on the lab kernel (GPU-TIMEOUTS delta 0).

Raw: raw/r97-concurrency.json (receipt-v1 schema, per-stream timing detail).
