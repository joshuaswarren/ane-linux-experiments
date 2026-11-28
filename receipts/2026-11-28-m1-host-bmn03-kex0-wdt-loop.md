# BMN-03 kex0.efi WDT boot loop on m1-host (t8103) — cause note

Date: 2026-11-28. Lane: wAY. Card: OPEN-baremetal-1 (ask 6828).

## What the test was for

BMN-03 is the first bare-metal rung of OPEN-baremetal-1: prove a payload can
reach the ANE channel on m1-host (13-inch M1, t8103) without Linux. The probe
`kex0.efi` (source: `omarchy-ane` branch `wAY/bmn03-baremetal-payload`,
`ane/baremetal/kex0-efi.zig`; staging on PR #500) runs as an EFI application,
surveys which MMIO windows U-Boot leaves mapped (PMGR base `0x23b700000`,
ANE engine window `0x26b800000`), writes status to a non-volatile EFI
variable and to a marker page at `0xbd2bc0000`, then exits. Linux-side
checkers read the variable and marker after the stock boot.

## Who gave the word

The OPEN-baremetal-1 card, claimed by wAY 2026-11-27. **No same-hour word
from Main covered the test boot.** The card authorized the payload and the
staging work; the BootNext start at 22:58 ran on card authority alone. Under
the lab-Mac rule a queue row is not the word for a test boot — the gap is
recorded here, not relitigated.

## The mechanism (from source, confirming the binary read)

`kex0-efi.zig` lines 23–28, 41–46, 109, 240:

```
const WDT_BASE: u64 = 0x23d2b0000;
const WDT_COUNT: u64 = 0x10;
const WDT_ALARM: u64 = 0x14;
const WDT_CTL:   u64 = 0x1c;
const PROBE_SECONDS: u32 = 90;

fn wdt_arm(seconds: u32) void {
    wr(WDT_BASE + WDT_CTL, 0);
    wr(WDT_BASE + WDT_COUNT, 0);
    wr(WDT_BASE + WDT_ALARM, seconds *% 24000000);
    wr(WDT_BASE + WDT_CTL, 4);
}
```

Alarm = 90 × 24 MHz = `0x80befc00` — the exact value Main disassembled.
`wdt_arm(PROBE_SECONDS)` runs once per kex0.efi execution, after the map
survey and before the probe body, as a dead-man switch: the design intent
was that any fault past that point resets the SoC and BootOrder takes the
stock path.

What actually happened: the app produced no console output and took no key
input; the WDT fired inside (or at the end of) the run and reset the SoC.
The BootNext/bmn03 entry was still armed, so the next boot ran kex0.efi
again and re-armed the WDT — a ~90 s-plus-boot-time reset cycle, observed
as a dark screen. Timeline: staging writes 22:54–22:58 (EFI/bmn03 dir,
ubootefi.var), boots at 22:55, 22:56, 22:57, last at 22:58; the machine
then stayed down 13 h 44 m until recovery Sat 12:42.

## Why it ran on a machine with no reset route

The design assumed the WDT itself was the reset route: fire → reset →
BootOrder stock. Two assumptions failed:

1. The re-armed boot entry re-ran the same payload, so "reset" meant
   "loop", not "recover to stock".
2. Recovery required pressing U-Boot keys on a headless box. At 22:58 on a
   Friday night the physical/console path (KVM HID input, camera watch,
   M6 debug cable) was not staffed; it took cross-lane order 7142 on
   Saturday morning (w8G restart VDM over the M6 cable, wAY blind U-Boot
   keys via KVM, w70 camera watch) to reach the U-Boot console and run
   `efidebug boot order 0000 0001 0002`.

A same-hour word for the start would have caught both: the no-exit-path
loop property and the unstaffed recovery window.

## m1n1/boot.bin write at Friday 11:04 — attribution

Not a manual swap. w88's `pacman -U` of `omarchy-mlx-0.7.54rc4` +
`omarchy-mlx-vulkan-0.7.54rc4` (journal ~11:03, PWD `~/scratch/w88-rc4-work`)
installed files under `usr/lib/omarchy-mac-boot/dtb-overlays/*/*.dtbo`,
firing alpm hook `95-omarchy-mac-dtb-overlays.hook` → PostTransaction
`Exec=/usr/bin/update-m1n1` → rebuilt `m1n1/boot.bin` at 11:04. Same stage2
version string (`v1.6.1-omarchy.aurora14`), larger size (13,564,094 B vs
9,758,154 B stock backup) because the rebuild splices the current DTB set.
No trial strings in the image. Unrelated to the incident.

## What boot-try.bin is

`boot.bin + 752 B` = wAY's `stage-esp.sh` (journal ~22:29): a copy of
`boot.bin` with the BMN-03 payload appended, staged for the aura-try marker
route — attempt 1. The installed stage1 (`v1.6.1` predates the aura-try
consumer) ignored the `armed` marker, so the attempt was a no-op; the file
is inert residue. The payload then moved to the EFI-app route (kex0.efi)
that caused the loop.

## Current state

BootOrder stock (0000,0001,0002); bmn03 BootNext deleted; `EFI/bmn03/`,
`aura-try` and `ubootefi.var` removed from the ESP by Main
(`ubootefi.var.incident` retained). `boot-try.bin` and the marker residue
remain on the ESP, inert on this stage1. No further boot-path work without
Main's word.
