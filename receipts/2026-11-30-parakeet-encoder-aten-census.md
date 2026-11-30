# 2026-11-30 — OPEN-par-1: Parakeet encoder op census, per-op ANE-lowering verdict

Row: "Parakeet encoder op census on the M6: enumerate every aten op in the Parakeet encoder
graph, check which lower to the ANE compiler and which refuse, file the census table."
Done when: census table with per-op ANE-lowering verdict.

The graph ops are MIL op types of the pinned Core ML encoder package (the aten ops were
lowered by Apple's exporter into this package; the census runs on the package ops, which
are what the ANE compiler actually sees). `eligibility.py` is host-static — the pinned
compiler surface is frozen in the file — so the census runs on any host; an M6 window was
not needed.

## Fixture

- Package: `encoder.mlpackage` of `mweinbach1/parakeet-tdt-0.6b-v3-coreml` @
  `b650695c2322ee5281dff48d7345b2f3a58ff018` (pin `parakeet-reference.lock`; cache
  verified `OK: 12 files` by `fetch_parakeet_reference.py verify` this run).
- Tool: `overlay/tools/coreml/eligibility.py` `eligibility_report()` at
  `863e5f6` (mlx-omarchy main), H13 lowering surface pinned to mil-hwx-compiler
  `83a4434` (release `ane-parity-83a4434`).
- Command: `PYTHONPATH=overlay/tools python3 -c "from coreml.eligibility import
  eligibility_report; ..."` on the cached package; raw JSON at
  `~/scratch/w93/par1-encoder-report.json`.

## Totals — 3351 ops

| verdict | ops | share |
|---|---:|---:|
| SUPPORTED (H13 lowering exists) | 2866 | 85.5% |
| LOWERABLE-VIA-FRONTEND (exact rewrites) | 245 | 7.3% |
| NEEDS-COMPILER-OP (refuses) | 195 | 5.8% |
| SUPPORTED-PENDING-COMPILER-RELEASE | 34 | 1.0% |
| BOUNDARY (host pack/unpack) | 11 | 0.3% |

## Census table — every op type

| op | count | verdict | note |
|---|---:|---|---|
| const | 1783 | SUPPORTED | H13 lowering exists |
| constexpr_lut_to_dense | 194 | LOWERABLE-VIA-FRONTEND | byte-exact pre-expansion to dense fp16 consts |
| linear | 194 | SUPPORTED | H13 lowering exists |
| add | 183 | SUPPORTED | H13 lowering exists |
| transpose | 146 | **NEEDS-COMPILER-OP** | no H13 lowering branch, no frontend lowering |
| reshape | 145 | SUPPORTED | H13 lowering exists |
| mul | 128 | SUPPORTED | H13 lowering exists |
| layer_norm | 120 | SUPPORTED | H13 lowering exists |
| conv | 77 | SUPPORTED | H13 lowering exists |
| matmul | 72 | SUPPORTED | H13 lowering exists |
| silu | 72 | SUPPORTED | H13 lowering exists |
| select (finite fill) | 24 | LOWERABLE-VIA-FRONTEND | fp16 0/1 mask lowering |
| select (-inf fill) | 24 | PENDING-RELEASE | 0*inf=NaN; captured on compiler branch b4f4da9+, pinned release lacks it |
| slice_by_index | 48 | **NEEDS-COMPILER-OP** | no H13 lowering branch, no frontend lowering |
| pad | 24 | LOWERABLE-VIA-FRONTEND | depthwise identity-conv rewrite, bit-exact |
| sigmoid | 24 | SUPPORTED | H13 lowering exists |
| softmax | 24 | SUPPORTED | H13 lowering exists |
| split | 24 | SUPPORTED | H13 lowering exists |
| expand_dims | 13 | SUPPORTED | H13 lowering exists |
| cast | 11 | BOUNDARY | dtype conversion = host pack/unpack |
| less | 4 | PENDING-RELEASE | on compiler branch b4f4da9+; pinned release has neither entry nor encoder |
| floor | 3 | PENDING-RELEASE | on compiler branch b4f4da9+; pinned release has neither |
| floor_div | 3 | PENDING-RELEASE | composes real_div + floor; blocked on floor encoder release |
| relu | 3 | SUPPORTED | H13 lowering exists |
| sub | 3 | SUPPORTED | H13 lowering exists |
| logical_and | 1 | LOWERABLE-VIA-FRONTEND | and(a,b)=mul(a,b) exact on 0/1 masks |
| logical_not | 1 | LOWERABLE-VIA-FRONTEND | not(a)=add(mul(a,-1),1) exact on 0/1 masks |
| reduce_min | 1 | LOWERABLE-VIA-FRONTEND | min over 0/1 mask = not(max(not(x))) |
| reduce_sum | 1 | SUPPORTED | H13 lowering exists |
| tile | 1 | **NEEDS-COMPILER-OP** | no H13 lowering branch, no frontend lowering |

## Blocking set (what refuses today)

Three op types refuse against the pinned compiler surface — **195 ops, 5.8%**:

1. `transpose` ×146 — the encoder's layout churn between attention/conv stages.
2. `slice_by_index` ×48 — window/causal slicing.
3. `tile` ×1.

A further 34 ops (select -inf fill, less, floor, floor_div) are captured on compiler
branch `feature/h13-registry-boolean-ops` (b4f4da9+) and unblock when that branch ships
and the `ane-compiler.lock` pin moves. Everything else either lowers directly or is an
exact frontend rewrite / host-boundary conversion.
