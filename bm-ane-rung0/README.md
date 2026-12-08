# bm-ane-rung0 — bare-metal ANE rungs 0–14 payload (BMN-PAY-1)

Stage-2 payload for the bare-metal ANE ladder on T8152: alive + device-tree
dump over DockChannel UART, then the PSD power-on handshake, the engine
read set, the DART diagnostic, the postoffice surface scan and the RTKit
exchange. Rung 0
touches no ANE registers — it proves the loader→payload hand-off, the
UART console, and the FDT parse every later rung reuses.

## Entry ABI (verified against aura kboot.c + chainload.h)

- Flat image, entered at image base + 0x800 (`CHAINLOAD_ENTRY_OFFSET`).
- `x0` = physical pointer to the prepared FDT (kboot tree — the one carrying
  `ane@419600000` / `ane@481600000`, not the ADT).
- Entered at EL2, MMU/caches off, interrupts masked; never returns to the
  loader (parks in `wfi`).

## Console

DockChannel UART (`serial@30812c000`, `apple,dockchannel-uart`): `TX8` at
`data+0x04`, `TX_FREE` at `data+0x14`, bounded retries, `no_reader` latch —
register model from `drivers/tty/serial/apple_dockchannel.h`. Output is
visible only while a debug host drains the channel over the VDM debugusb
link.

## Rungs

- **rung 0** (`fdt.c`, `dump.c`): banner + dockchannel node + every ane@
  node's reg windows, ane-type, mailbox-num, postoffice, iommus,
  power-domains.
- **rung 1** (`bus.h`/`bus_mmio.h`, `psd.c`): PSD power-on — for each ane@
  node, request `P0_RUN` on psd0/psd1 (the node's own reg idx 3/4), poll
  `VALID`, read `STATUS` to convergence. First MMIO writes of the ladder.
- **rung 2** (`eng.c`): engine read set — `CPU_CONTROL`/`CPU_STATUS`/
  `ASC_STATUS`/`SCRATCH[0..7]`/`IPI_PENDING`/`RVBAR`, reads only.
- **rung 3** (`dart.c`): DART diagnostic — each engine's `iommus`
  phandle+stream pairs resolved to their iommu@ instances, ERROR latch
  first (a landed DART fault hangs the SoC on the next engine read),
  then the shared low cluster. Reads only.
- **rung 4** (`po.c`): postoffice surface scan — the `mbox` window
  (reg idx 2), STATUS words of the three candidate channels plus the
  alias bank channel `2 * msgbox-mailbox-num`. The OUTBOX words are
  never read: the last word read pops the firmware's message, so a
  diagnostic that touched them could consume the first HELLO. Reads
  only.
- **rung 5** (`rtkit.c`): the RTKit exchange — polls the three candidate
  channels `{num, 2*num, 2*num+1}` plus the alias channel `2*num` at
  `+0x10000`, answers HELLO (RTK version 12) and EPMAP (ack + MORE/last
  echo), sends STARTEP for the system endpoints after the last EPMAP,
  and answers IOP_PWR_ACK PWR_ON with SET_AP_PWR_STATE PWR_ON. Message
  words and ordering mirror `ane_h18_rtkit_step` exactly; replies queue
  when no TX slot is free. First writes past the rung-1 PSD handshake —
  TX inbox stores only, still bounded.
- **rung 6** (`dartmap.c`): DART page-table enable — builds per-stream
  TTBR/TCR tables for each engine's `iommus` pairs and enables the
  streams (refusals print their reason, e.g. an ERROR latch held over
  from rung 3). First DART writes.
- **rung 7** (`hs.c`): init-block handshake — reads the engine-window
  SCRATCH words (`engine_pa = asc_pa − 0x1600000`), plans the IPC+heap
  surfaces in the static pool, publishes them, waits `HS_READY`.
- **rung 8** (`chan.c`): channel table read — dir/type/bit/slots per
  table entry, then clears SCRATCH3.
- **rung 9** (`iocmd.c`): IO-ring commands — PRINT_ENABLE and
  CONFIG_GET on channel 12; first H2T doorbells + T2H ack reads.
- **rung 10** (`prog.c`): first program submit — the staged pack
  (weak-symbol q0; the kr packs stay out until the 4 MiB blob wedge is
  answered on M6) through LOAD_PROGRAM → CREATE_PROCESS →
  PROCEDURE_CALL → fin wait, then TERMINATE/DESTROY.
- **rung 11** (`main.c`): io readback — on a clean rung-10 run, each io
  surface gets an FNV-1a-64 digest + head bytes; dir==1 outputs compare
  against the driver-side cbench receipt (gold) and across engines.
- **rung 12**: second submit on the same engine — dir==1 surfaces
  re-sentinelled to 0xa5, a fresh LOAD+CREATE+CALL, readback matched
  against rung 11's digests (repeatability, not just once-lucky).
- **rung 13**: dual-engine concurrent submit — interleaved
  LOAD/CREATE/CALL across both engines with joined waits, then a
  post-fin T2H drain counting slots still engine-owned (stray=).
- **rung 14**: post-submit engine probe — read-only re-read of
  CPU_STATUS/IPI_PEND/SCRATCH0..3/7 per engine after the rung-13
  unwind; the quarantine signature would show here, and the verifier
  requires the probe to cover the same engine set rung 2 probed.

Register values are cited to `docs/baremetal-ane-node-register-map.md`
(wAY's BMN-REG-1 desk pass). Every device access goes through `bmn_bus`
ops — real MMIO in the payload, a scripted model in the host tests — so
each sequence is unit-verified bit-for-bit before silicon.

## Expected output (matches `make check` on the host)

```
bm-ane-rung0: alive   (banner carries BUILD=<id>, matching payload.buildid)
serial@30812c000 (apple,dockchannel-uart): reg[0] data: base=0x30812c000 ...
node ane@419600000: reg[0..4] asc/rvbar/mbox/psd0/psd1, ane-type 0x310,
  mailbox-num 0xc, postoffice present, iommus c2-c5, power-domains 0xc6
node ane@481600000: same, mailbox-num 0xd, iommus c7+ca-cc, power-domains 0xc8
bm-ane-rung0: ane nodes found = 2
rung1: PSD power-on
  ane@419600000 psd0 @0x303a11e00: RUN (status 0x...)   [per slot]
rung2: engine read set
  ane@419600000: CPU_CONTROL/CPU_STATUS/ASC_STATUS/SCRATCH*/IPI_PEND/RVBAR
rung3: DART diagnostic
  sid 0x... per iommus pair: ERROR latch + shared low cluster
rung4: postoffice diagnostic
  ane@419600000 postoffice:
    ch0 STATUS = 0x........ (rx=0 tx_free=0)   [ch1, ch2 same shape]
    alias ch24 STATUS = 0x........             [2*num=0x18 for ANE0]
rung5: RTKit exchange
  ane@419600000:
    rtk: candidates ch12/ch24/ch25 + alias ch24
    rtk alias rx msg0=0x........ msg1=0x........  [per pending message]
    rtk  tx msg0=0x........ msg1=0x0             [per reply]
    rtk: N messages, M sent, hello=1 ap_on=1
rung6: DART page-table enable
  ane@419600000 sid 0x0
    dart sid 0: translating (ttbr_pa=0x........)   [or refusal reason]
rung7: init-block handshake
  ane@419600000:
    SCRATCH0..3 = 0x........ 0x........ 0x........ 0x........ SCRATCH7=0x........
    plan refused rc=N       [if not READY / over limits]
    hs SCRATCH0=0x........ SCRATCH1=0x........ SCRATCH7=0x........  [per change]
    table=0x........
    ch N IO type 0 bit 0 slots 0x..      [rung 8, per table entry]
    SCRATCH3 cleared
    PRINT_ENABLE rc=0 ack 0x0000         [rung 9, IO-ring commands]
    CONFIG_GET rc=0 ack 0x0000 reply+8=0x........
    rung10 prog=0x........ proc=0x........ rc=0   [q0 pack LOAD+CREATE+CALL]
    io k: dir 1 size 0x.... fnv 0x................ gold=ok   [rung 11 readback]
    rung12 second submit:                        [repeat LOAD+CREATE+CALL]
rung13: dual-engine concurrent submit            [interleaved LOAD/CREATE/CALL]
  eN stray_t2h=M                                 [only if slots linger]
  eN io k digest lines                           [per engine readback]
rung13: done
rung14: post-submit engine probe                 [read-only health re-probe]
  ane@419600000: CPU_STATUS=0x........ IPI_PEND=0x........ SCRATCH0..3 = ... SCRATCH7=0x........
rung14: done
rung11/12 RESULT submits=6 submit_rc=0 cmp=4 mismatch=0 gold_bad=0 stray=0 unwind=0
bm-ane-rung0: done, parked
```

## Build + host test

```
make            # payload.bin (aarch64 flat image, ~147 KB incl. stack)
make check      # x86 host test: same fdt.c+dump.c vs a captured M6 prepared
                # tree (testdata-t8152-graft.dtb, graft-v6)
```

`test_host` asserts: dockchannel node present, two `ane@` nodes,
`apple,ane-type == 0x310`, `msgbox-using-postoffice` set. FDT walker is
document-order, allocation-free, safe for caches-off execution.

## Boot rule

First test boot on the lab Mac needs Main's word in the same hour
(CARD-QUEUE standing rule). Until then this payload is build+host-test only.
