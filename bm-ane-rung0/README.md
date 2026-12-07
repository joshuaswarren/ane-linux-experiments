# bm-ane-rung0 — bare-metal ANE rung-0 payload (BMN-PAY-1)

Stage-2 payload for the bare-metal ANE ladder on T8152: alive + device-tree
dump over DockChannel UART. Rung 0 touches no ANE registers — it proves the
loader→payload hand-off, the UART console, and the FDT parse every later
rung reuses.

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

## Expected output (matches `make check` on the host)

```
bm-ane-rung0: alive
serial@30812c000 (apple,dockchannel-uart): reg[0] data: base=0x30812c000 ...
node ane@419600000: reg[0..4] asc/rvbar/mbox/psd0/psd1, ane-type 0x310,
  mailbox-num 0xc, postoffice present, iommus c2-c5, power-domains 0xc6
node ane@481600000: same, mailbox-num 0xd, iommus c7+ca-cc, power-domains 0xc8
bm-ane-rung0: ane nodes found = 2
bm-ane-rung0: done, parked
```

## Build + host test

```
make            # payload.bin (aarch64 flat image, ~6 KB)
make check      # x86 host test: same fdt.c+dump.c vs a captured M6 prepared
                # tree (testdata-t8152-graft.dtb, graft-v6)
```

`test_host` asserts: dockchannel node present, two `ane@` nodes,
`apple,ane-type == 0x310`, `msgbox-using-postoffice` set. FDT walker is
document-order, allocation-free, safe for caches-off execution.

## Boot rule

First test boot on the lab Mac needs Main's word in the same hour
(CARD-QUEUE standing rule). Until then this payload is build+host-test only.
