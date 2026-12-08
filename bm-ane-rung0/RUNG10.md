# Rung 10 plan — first real program on the IO ring

The last planned rung (9) proved the IO command channel (PRINT_ENABLE,
CONFIG_GET). Rung 10 submits a real program — the matvec ANEC pack —
through the T6021 wire format the ane_h18 driver uses. All command
blocks ride the rung-9 `bmn_iocmd` primitive; this rung only adds the
payload layout and the sequence.

## Command blocks (verified from ane_h18_main.c / ane_h18.h)

| cmd                | id    | size   | layout |
|--------------------|-------|--------|--------|
| LOAD_PROGRAM       | 0x200 | 0x1c0  | nine 0x30-byte section records at +8: flags=1 @+0, sec id @+4, iova @+0x18, size @+0x20; +0x1b8 = RES_NOID sent, program id returned there |
| DESTROY_PROGRAM    | 0x201 | 0x0c   | program id @+8; needs zero processes |
| CREATE_PROCESS     | 0x202 | 0x10   | program id @+8; process id back @+0xc |
| TERMINATE_PROCESS  | 0x203 | 0x10   | program id @+8, process id @+0xc |
| PROCEDURE_CALL     | 0x204 | 0x60 + 0x30 per buffer | element record per io buffer |
| PREMAP_BUFFER      | 0x20d | 0x3490 | type 2, inference request pool; optional, sent at init by the shipped system — skip for rung 10 |

## Surfaces (from pdesc of the .anep pack)

- One surface per section record: 16 KiB aligned; file contents copied
  verbatim. Sec id 3 aligned 0x8000 when the fixed-text path is used.
- H18G weighted programs need the kern split: when sec 2 is larger than
  0x4000, its first 0x4000 bytes stay in the sec-2 surface and the rest
  (HWX __KERN_0, the weights) gets its own surface at a fixed iova below
  0xe0000000 (matvec: 0x30010000); LOAD_PROGRAM's sec-2 record then
  points at the kern surface with size-0x4000 (firmware BAR 8).
- prog_text_const: the matvec task stream expects the first 0x4000 of
  sec 2 (HWX __TEXT __const) copied into sec 3 at offset 0x280.
- IO buffers: one per pdesc io record, 16 KiB aligned; embedded payload
  copied when the record's dsize is set (kr packs: payload embedded;
  buf5 records with dsize=0 are just reserved).

## Sequence

1. Load+map all section and io surfaces (16K align).
2. LOAD_PROGRAM → read program id at block +0x1b8 (refuse RES_NOID or a
   duplicate — quarantine rather than guess).
3. CREATE_PROCESS → process id at +0xc.
4. PROCEDURE_CALL → then poll IO_T2H for the finish event while
   servicing SHAREDMALLOC (bmn_chan_poll already does both).
5. TERMINATE_PROCESS, DESTROY_PROGRAM.

## Failure discipline (from the driver)

- Clean refusal (nonzero ack) after LOAD_PROGRAM: DESTROY_PROGRAM +
  settle is the proven unwind.
- Any unanswered command ends the sequence; surfaces are unwound and
  the engine quarantined. On M6 a stuck core was NOT proven clearable
  short of reboot — so rung 10 runs on ONE engine and the lane treats a
  hang as boot-level destructive (needs Main's word for the feed
  anyway).
- The bisect wedge (4 MiB trailing blob in kr packs) means the first
  program must be the q0-style pack — embedded buf payloads, no
  trailing blob — until the blob question is answered on M6.

## Host-test shape

Mirror rung-9's test: scripted bmn_bus model asserts the exact command
byte stream (block contents + doorbell order) and a fake T2H ring
returns the finish event. The q0 matvec pack's pdesc drives the
section/io surface assertions.
