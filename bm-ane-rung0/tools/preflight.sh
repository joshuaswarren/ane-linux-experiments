#!/usr/bin/env bash
# w82-bmn-feed2.sh preflight: prove the staged MachO carries the canonical
# payload.bin before a real boot burns the feed window on stale bits.
# Run on jwm1: ./w82-bmn-preflight.sh
# Exit 0 = READY. Heals two drift modes:
#   - stale payload tail (resplices the 0x188 header onto canonical payload)
#   - vmsize field != __bss_end__ (m1n1's prepare_image zero-fills
#     [filesize, vmsize); if vmsize == filesize the payload's ~4.4 MiB .bss
#     lands in stale DRAM — rings/pools must start zeroed)
set -uo pipefail
say() { printf "[%s] %s\n" "$(date -u +%H:%M:%S)" "$*"; }
MACHO="$HOME/scratch/w82-payload.macho"
PAYLOAD="$HOME/scratch/w82-payload.bin"
HDR_LEN=392          # 0x188 MachO header (filesize = payload size, payload verbatim)
VMSIZE_OFF=64        # SEGMENT_64 vmsize field offset in file
VMSIZE_HEX="00c0490000000000"   # __bss_end__ = 0x49c000, little-endian

[ -f "$MACHO" ] && [ -f "$PAYLOAD" ] || { say "missing macho or payload"; exit 2; }

vmsz() { od -A n -t x1 -j $VMSIZE_OFF -N 8 "$1" | tr -d ' \n'; }

want=$(sha256sum "$PAYLOAD" | cut -d' ' -f1)
got=$(dd if="$MACHO" bs=1 skip=$HDR_LEN 2>/dev/null | sha256sum | cut -d' ' -f1)

# Fix vmsize first (in-place, no tail change)
if [ "$(vmsz "$MACHO")" != "$VMSIZE_HEX" ]; then
  say "vmsize stale ($(vmsz "$MACHO")) — patching to $VMSIZE_HEX"
  printf '\x00\xc0\x49\x00\x00\x00\x00\x00' | \
    dd of="$MACHO" bs=1 seek=$VMSIZE_OFF conv=notrunc status=none
  [ "$(vmsz "$MACHO")" = "$VMSIZE_HEX" ] || { say "vmsize patch failed"; exit 1; }
fi

if [ "$got" = "$want" ]; then
  say "READY macho tail == payload $want, vmsize covers bss"
  exit 0
fi

say "STALE tail=$got want=$want — resplicing"
{ dd if="$MACHO" bs=1 count=$HDR_LEN 2>/dev/null; cat "$PAYLOAD"; } > "$MACHO.new"
got=$(dd if="$MACHO.new" bs=1 skip=$HDR_LEN 2>/dev/null | sha256sum | cut -d' ' -f1)
[ "$got" = "$want" ] || { say "resplice failed"; rm -f "$MACHO.new"; exit 1; }
mv "$MACHO.new" "$MACHO"
say "HEALED macho now $(sha256sum "$MACHO" | cut -d' ' -f1)"
exit 0
