# M6 H18G Parakeet whole-encoder — LibriSpeech test-clean 2,620-clip corpus run (m6-host)

**Verdict: PASS — 2,620/2,620 clips clean.** The M6 (T8152/H18G) ANE
whole-encoder program ran the full LibriSpeech `test-clean` corpus with
zero anomalies: this is the speech-set leg of backlog item 15 ("M6 Neural
Engine: real programs run") that the queue was waiting on. The matvec leg
already passed; this receipt supplies the corpus evidence. Filed
2026-12-21 for the 2026-12-01 run (artifacts retained on the host under
`~/scratch/wAX-m6c/parakeet-repin/`).

## Stack

- Host: m6-host — Apple Mac mini (M6), aarch64 Linux, kernel
  `7.3.0-m6-union+`, `ane_h18` driver with the multi-slot bring-up.
- Model: `parakeet-tdt-0.6b-v3` — encoder on the M6 ANE H18G
  whole-encoder program (`fw=ane_h18_prog-parakeet-whole.bin`, derived
  from bundle `parakeet-encoder-whole/program-0.anec` sha256
  `13c744231524d440b0a774155343df9ade0bbcbc37edc4b1ccf9698e580d5453`
  per `parakeet-runtime-pin.json`), TDT decoder float32 on CPU.
- Run shape: `duration_aware=True`, `mask_mode=outmask`.

## Corpus

LibriSpeech `test-clean`: 2,620 files, 19,452.48 audio-seconds, split
into 2,629 ANE chunks. Per-file transcript, hypothesis, and stage timings
in `per-file.jsonl`; aggregate in `summary.json`; progress log in
`run.log`.

## Results

| metric | value |
|---|---|
| files completed | 2,620 / 2,620 |
| worker exit | rc=0, `WORKER_DONE calls=2629 retain_ms=491.44 free_rc=0` |
| mask anomalies | 0 |
| empty transcripts | 0 |
| NaN chunks | 0 |
| corpus WER | 2.388% (1,267 errors / 53,047 ref words) |
| mean per-file WER | 3.004% |
| median per-file WER | 0.0% |
| corpus CER | 0.927% |
| overall RTfx | 18.13x (19,452.5 audio-s / 1,072.8 processing-s) |
| median per-file RTfx | 15.23x |
| FluidAudio upper-bound median | 15.23x RTfx / 0.0% WER |
| p50 / p95 wall per file | 375.8 ms / 600.3 ms |
| cold first clip | 459.7 ms wall on 10.44 s audio (22.70x RTfx) |

Stage split over the corpus (`stage_seconds`): mel CPU 12.7 s,
ANE ioctl 704.0 s, ANE IPC wall 734.8 s, TDT CPU 324.7 s;
per-clip ANE p50 261.0 ms. The ANE leg dominates wall time — the
encoder is compute-bound on-device, not IPC-bound (IPC adds ~30.8 s
over ioctl, ~4%).

Warm subset excluding the cold first clip (`warm_excluding_first_clip`):
2,619 files, overall RTfx 18.13x, corpus WER 2.390% — the cold-start
clip costs 0.46 s once and does not distort the corpus numbers.

First-50 `an22`-style subset (`first_50_an22_subset`): 50 files,
corpus WER 0.817%, RTfx 19.06x — consistent with the full corpus.

## Notes

- The `fluidaudio_upper_*` fields are the reference decoder's published
  upper bounds for the same clips; the ANE path matches the median
  RTfx bound (15.23x vs 15.23x) while running the encoder on the NPU.
- `duration_aware` + `outmask` are the production mask path; zero mask
  anomalies means no clip needed the fallback mask.
- This is a correctness-and-throughput corpus run, not a parity row vs
  macOS — the M6 has no macOS twin for the H18G program. A
  Linux-vs-macOS encoder pair remains open work (parakeet-h18
  remaining-work item 7).
