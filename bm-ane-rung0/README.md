# bm-ane-rung0 — bare-metal ANE rungs 0–2 payload (BMN-PAY-1)

Stage-2 payload for the bare-metal ANE ladder on T8152: alive + device-tree
dump over DockChannel UART, then the PSD power-on handshake and the engine
read set. Rung 0 touches no ANE registers — it proves the loader→payload
hand-off, the UART console, and the FDT parse every later rung reuses.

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

Register values are cited to `docs/baremetal-ane-node-register-map.md`
(wAY's BMN-REG-1 desk pass). Every device access goes through `bmn_bus`
ops — real MMIO in the payload, a scripted model in the host tests — so
each sequence is unit-verified bit-for-bit before silicon.

## Expected output (matches `make check` on the host)

```
bm-ane-rung0: alive
serial@30812c000 (apple,dockchannel-uart): reg[0] data: base=0x30812c000 ...
node ane@419600000: reg[0..4] asc/rvbar/mbox/psd0/psd1, ane-type 0x310,
  mailbox-num 0xc, postoffice present, iommus c2-c5, power-domains 0xc6
node ane@481600000: same, mailbox-num 0xd, iommus c7+ca-cc, power-domains 0xc8
bm-ane-rung0: ane nodes found = 2
rung1: PSD power-on
  ane@419600000 psd0 @0x303a11e00: RUN (status 0x...)   [per slot]
rung2: engine read set
  ane@419600000: CPU_CONTROL/CPU_STATUS/ASC_STATUS/SCRATCH*/IPI_PEND/RVBAR
bm-ane-rung0: done, parked
```

## Build + host test

```
make            # payload.bin (aarch64 flat image, ~8 KB)
make check      # x86 host test: same fdt.c+dump.c vs a captured M6 prepared
                # tree (testdata-t8152-graft.dtb, graft-v6)
```

`test_host` asserts: dockchannel node present, two `ane@` nodes,
`apple,ane-type == 0x310`, `msgbox-using-postoffice` set. FDT walker is
document-order, allocation-free, safe for caches-off execution.

## Boot rule

First test boot on the lab Mac needs Main's word in the same hour
(CARD-QUEUE standing rule). Until then this payload is build+host-test only.
