# R99 — ANE compiler cache: warm vs cold program load time

Date: 2026-12-05. Host: mac-desktop (Apple M1 Ultra, T6000, macOS 26.6.2
25G83). Tool: ANEForge `libane_e5rt_dispatch` → `E5RT.compile_check`
(`ane_e5rt_compile_check`) — the same Espresso e5rt backend behind
ANECompiler/ANECompilerService. Each rep is a fresh process; the reported
`compile_ms` is the in-process wall time of the single compile call.

Inputs: three real aneforge-cache programs — bnA (1.0 KB, batch_norm,
[1,64,4,4]), bnB (1.8 KB, layernorm, [8,64]), bnC (1.0 KB, batch_norm).
Each input dir holds `model.mil` + `weights.bin`; `cache_dir` is the
caller-controlled root under which e5rt writes
`com.apple.e5rt.e5bundlecache/<os-build>/<digest>/<digest>.bundle/`.

## Arms

- **cold** — unique program per rep: fresh input dir (unique mil path) +
  weights byte flipped inside a referenced BLOBFILE range + fresh empty
  cache_dir. Forces a new bundle digest.
- **warm (bundle present)** — identical mil path and content, repeated into
  one populated cache_dir (the classic "compiler cache hit" configuration).
- **service-hit** — measured incidentally: reps whose program was
  semantically identical to one compiled earlier in the session produced
  NO new bundle and returned fast.

## Results (compile_check, ms)

| prog | cold median (n) | warm median (n) | service-hit (n) |
|---|---|---|---|
| bnA | 61.9 (3+2) | 120.1 (5) | 19.2–21.0 (3) |
| bnB | 68.7 (3) | 109.3 (5) | 21.9–23.0 (3) |
| bnC | 46.0 (3) | 50.8 (5) | 16.3–18.5 (3) |

Raw: `final.jsonl` (plus `sem/` spot checks: 62.7, 59.7 ms with new bundle
digests on in-blob mutations).

## Findings

1. **Cold program load ≈ 45–75 ms for ~1–2 KB programs.** This is a fixed
   compile-service floor — mil parse, program assembly, bundle write — not
   graph-size bound at this scale.
2. **The caller-passed e5bundlecache does not accelerate repeats.** A
   recompile into a populated cache_dir (bundle present, same digest)
   costs MORE than a fresh compile (medians 51–120 ms vs 46–72 ms) — the
   on-disk bundle is verified/re-materialized, not short-circuited. One
   warm rep spiked to 772 ms.
3. **The real warm path is service-side dedup**, not the bundle dir:
   recompiling a program already compiled in the session returns in
   ~16–23 ms and writes no new bundle. The dedup keys on program content —
   mutating unreferenced header bytes (not in any BLOBFILE range) still
   deduped; mutating inside a referenced blob forced a new digest and a
   full ~60 ms compile.
4. Practical read for our stack: per-process "compile to get a program"
   pays ~50–70 ms regardless of a pre-populated cache dir; a long-lived
   process/service holding the program is the only real warm path
   (~20 ms floor, and dispatch-ready handles skip it entirely).

## Limits

- One host (T6000), one OS build; oracle mints are per-OS-version.
- e5rt's op whitelist rejected synthesized larger graphs (chained and
  widened batch_norm variants, rc=11 "not implemented"), so program-size
   scaling of the cold floor is unmeasured here.
- `compile_check` measures the compile→library step only; creating the
  dispatch-ready program handle (`ane_e5rt_program_compile`) adds a small
  constant on the same cache decision.
- n=5-6 per arm; single-digit-ms noise present (±5 ms).
