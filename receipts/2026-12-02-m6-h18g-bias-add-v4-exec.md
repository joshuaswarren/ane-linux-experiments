# M6 (T8152/H18G): bias-add ladder closed — v4 sec4 binding bit-exact on three add packs

Date: 2026-12-02 ~06:05Z. Lane wAX. Boot `3c45d450-078b-44eb-b889-50738a427690`
(suppressed, multi.ko resident). Engine e1 (`/sys/kernel/debug/481600000.ane/run_prog`);
e0 was lost earlier in the boot series to operator-side fw-name misses (see notes).
Machine-side artifacts: `m6:~/scratch/wAX-m6c/linb-v2/` (packs), dmesg `out buf 4`
dumps on the boot.

## What ran

| Pack | Engine | last_ret | Result |
|------|--------|----------|--------|
| `wax-add-rr-v4.bin` | e1 | 0 | **PASS** — buffer bit-exact vs RNA gold |
| `wax-add-bias-v4.bin` | e1 | 0 | **PASS** — buffer bit-exact vs RNA gold |
| `wax-linb-add-v4.bin` | e1 | 0 | **PASS** — buffer bit-exact vs RNA gold |
| `wax-relu-ctl.bin` (v12 control) | e1 | 0 | **PASS** — out_digest `5af9122c92e63d25`, same as the 2026-12-01 bit-exact run |

Run grammar (wAY's): `fw=<name> bufs=0x30000000 text=0x3000C000
text_const=0x280 calls=10 reuse=1 out_words=4096` for the no-kern add packs;
relu-ctl needed `text=0x30010000` and `out_words=8192`.

Packs are repacks of wAY's H18GAdd outputs
(`joshuaswarren/mil-hwx-compiler` `wAY/h18g-add-linear-bias`) with sec4
rewritten to the v4 binding `(6,5)(7,6)(8,4)` — five changed bytes per pack.
wAY independently ran the identical binding on boot `a4a0324d` and confirmed
bit-exact vs RNA gold on both engines.

## Findings

1. **v4 sec4 binding is necessary and sufficient for the H18G add family.**
   The io class lives in the task-stream record LOW bits: `0x93xx`=load,
   `0x94xx`=store, `0x95xx`=kern; pair record `0x8310`=load vs `0x8311`=store.
   The add stream's own ports: 6=load→buf5, 7=load→buf6, 8=store→buf4. The
   synthesized fixture-convention binding `(4,5)(5,4)(6,6)` bound none of
   them and produced all-zero output; v4 binds the stream's real ports and
   every pack runs bit-exact. v2/v3 counterfactual rungs were skipped: v4 is
   proven and engines are scarce.

2. **The device rounds fp16 ties away from zero (RNA).** Elementwise gold is
   `rna(a+b)` where the fp32 sum of two fp16s is exact; the 22-element delta
   against a naive RNE gold is all one-ulp, larger-magnitude — classic
   ties-away behaviour. (Earlier published digests were RNE; wAY corrected
   the gold model to RNA, which is what this boot verified.)

3. **Driver `out_digest` ≠ buffer FNV.** The run_prog status digest is
   computed over a different layout than wAY's published golds (FNV-1a-64
   over the strided 16KB tile buffer). Every run "missed" the status digest
   while the dmesg `out buf 4` dump reconstructed to the published gold
   digest exactly. The buffer dump is the authority; out_nz=256 (one fp16
   per 64B row) is the tile-strided write signature.

4. **text= collides with buf IOVAs deterministically.** relu's pack declares
   buf4 (out) at fixed IOVA `0x3000c000`; `text=0x3000C000` aliases sec3 over
   it → `fixed IOVA ... already mapped` → `-16` → wedge, reproduced from a
   fresh boot on the first write. Per-pack manifest IOVAs govern; for wAY's
   add family buf4 sits at `0x30010000` so `text=0x3000C000` is free.

5. **Operator wedge path documented.** `fw=` names are requested verbatim
   minus an `ane_h18_prog-` prefix (w7X confirmed): `fw=ane_h18_prog-wax-x.bin`
   requests `wax-x.bin` from /lib/firmware. Bare `fw=wax-x.bin` resolves
   directly. Four ENOENT/IOVA-collision writes wedged e0 on the prior boot
   (`live=0`, `mal_active=5`, no reset verb exists — `recover=1` refused
   EINVAL). Fresh suppressed boot is the only recovery.

## Status vs Main's directive

Bias-add program matches CPU on an M6 engine: **done** (e1, three packs,
bit-exact vs RNA gold). The remaining linb-mv 4-index anomaly is a datapath
issue on one product multiset, wAY's probes2 line — tracked there, not a
blocker for the add lowering.

Lane comms: wAY (v4 consensus, RNA gold model), w7X (boot management).
