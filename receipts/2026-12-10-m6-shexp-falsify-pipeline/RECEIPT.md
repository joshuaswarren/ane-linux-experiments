# wAX — shexp multi-row falsifications + submit-pipelining measurement (m6 boot d0d892cf, union 7.3.0)

Follow-on to r12 gate: can ANE offload beat GPU wall-time? Every multi-row /
pipelining lever tested to mechanism-level falsification.

## m8 span-M probe — FALSIFIED

Fixture m6:~/scratch/w82-shexp-m8-proto/pack/ (1 program, k1024n512, declared
io span = 8 rows, payload = 8 dense rows at base). One CALL.
Result: row 0 correct (rel L2 ~5e-4 vs blk0-gate-A ref), rows 1-7 all zero.
The engine reads exactly one K*2 row at the base pointer regardless of the
declared io span — span-derived-M is dead.

## 2-segment stream-M probe — FALSIFIED (toxic)

Fixture pack2/: task stream task0+task1+task1' (sec7 taskCount=3, seg2 kdim
patched 1024->768 as discriminator). RETAIN ioctl EINVAL
("a section record is out of range") — segment count is validated at bind.
Load-rigid; stream-M dead.

## TOXIC-BIND RULE (new, from two domain wedges)

Each EINVAL'd retain degrades engine state; repeated failed binds wedge the
shared mailbox domain (cmd 0x200 timeout -> ESHUTDOWN both minors).
Observed twice: after 3x pack2 EINVAL retains the next known-good retain hung;
on a later fresh boot a retain on an idle box also hung. Rule: first EINVAL =
stop, no retries/variants; keep P-cluster pinned + DRAM busy during sessions
(w7R hypothesis: agent1 floor releases ~100ms post-init, idle-box retains
power-starve mid-load).

## Submit pipelining — MEASURED, dead on one engine

blk0-gate-A, 16 retained programs, /dev/accel/accel{0,1}:

| config                          | wall   | per-call med |
|---------------------------------|--------|--------------|
| serial-16, accel0               | 5.9 ms | 361 us       |
| 2 threads same-fd, accel0 (8+8) | 5.6 ms | 676 us       |
| 8+8 across accel0+accel1        | 2.6 ms | 324 us       |

Same-fd concurrent submits serialize perfectly (aggregate unchanged, per-call
latency doubles under contention) — the ~90us wall-fw submit gap is NOT
hideable client-side. Cross-engine gives real 2.3x overlap.

## batched EXEC ABI — dead end (w82 grep, omarchy-ane)

drm_ane_exec.pad=2..16 posts pad PROCEDURE_CALLs on the ch-1 IO ring but all
bind the same prog_id + same io_ptr buffer set (ane_accel.h:145-162 — a
call-throughput measurement feature). io_ptr is a bindings array, no per-call
offset fields exist. Not a multi-row path.

## Verdict

All per-row speedup levers falsified at mechanism level:
span-M dead | stream-M bind-rigid | same-fd pipeline dead |
batched-EXEC = same-prog/same-buf | EINVAL binds toxic.

Per-row floor ~250-340us vs GPU ~2us/row amortized — per-row ANE offload
cannot win wall-time at this geometry. Real scaling = dual-engine only
(2.3x, both engines verified PASS on boot d0d892cf).

Deliverable carries: mechanism + full parity (r12, worst 5.9e-4) +
dual-engine 2.3x + this latency-wall documentation.

## Incidents this boot-window

- ANE domain wedged twice (cmd 0x200 no-answer 5000ms -> ESHUTDOWN both
  minors); recovery = union kernel refeed via m1-host linux.py.
- Feed friction: tuxvdmtool reboot-debugusb arm races iBoot sampling — arm
  misses land on stock console (ch0 shows `m6 login:`, ch1 silent). Retry
  loop: m1-host:/tmp/refeed-loop.sh (cycles reset -> kisd ch1 -> linux.py).
- kisd must run `--base 0x348000000 --channel 1`; /dev/m1n1 -> pts.
