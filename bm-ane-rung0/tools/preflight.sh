#!/usr/bin/env bash
# w82-bmn-feed2.sh preflight: prove the staged MachO carries the canonical
# payload.bin before a real boot burns the feed window on stale bits.
# Run on jwm1: ./w82-bmn-preflight.sh
# Exit 0 = READY. Heals three drift modes:
#   - stale payload tail (resplices the 0x188 header onto canonical payload)
#   - vmsize field != __bss_end__ (m1n1's prepare_image zero-fills
#     [filesize, vmsize); if vmsize == filesize the payload's multi-MiB .bss
#     lands in stale DRAM — rings/pools must start zeroed)
#   - filesize field != payload size (a grown payload with a stale field
#     silently truncates at load)
set -uo pipefail
say() { printf "[%s] %s\n" "$(date -u +%H:%M:%S)" "$*"; }
MACHO="$HOME/scratch/w82-payload.macho"
PAYLOAD="$HOME/scratch/w82-payload.bin"
HDR_LEN=392          # 0x188 MachO header (vmsize = __bss_end__, payload verbatim)
VMSIZE_OFF=64        # SEGMENT_64 vmsize field offset in file
FILESZ_OFF=80        # SEGMENT_64 filesize field offset in file
# __bss_end__ for THIS build comes from payload.vmsize (emitted by the
# build next to payload.bin). A missing sidecar used to fall back to the
# frozen 0xd5c000 — that heals in the wrong direction the first time a
# bss-growing build loses its sidecar. Fail closed instead: no sidecar,
# no feed.
if [ -f "$HOME/scratch/w82-payload.vmsize" ]; then
  _b=$(cat "$HOME/scratch/w82-payload.vmsize" | tr -d '[:space:]')
  [ -n "$_b" ] || { say "empty payload.vmsize"; exit 2; }
  VMSIZE_HEX=$(printf '%016x' "0x$_b" | \
    sed 's/\(..\)\(..\)\(..\)\(..\)\(..\)\(..\)\(..\)\(..\)/\8\7\6\5\4\3\2\1/')
else
  say "missing payload.vmsize — refusing to guess __bss_end__"; exit 2
fi

[ -f "$MACHO" ] && [ -f "$PAYLOAD" ] || { say "missing macho or payload"; exit 2; }

field() { od -A n -t x1 -j "$2" -N 8 "$1" | tr -d ' \n'; }
le64() {  # decimal -> 16-hex-digit little-endian byte string
  local h; h=$(printf '%016x' "$1")
  echo "$h" | sed 's/\(..\)\(..\)\(..\)\(..\)\(..\)\(..\)\(..\)\(..\)/\8\7\6\5\4\3\2\1/'
}

want=$(sha256sum "$PAYLOAD" | cut -d' ' -f1)
got=$(dd if="$MACHO" bs=1 skip=$HDR_LEN 2>/dev/null | sha256sum | cut -d' ' -f1)

# Heal vmsize (in-place)
if [ "$(field "$MACHO" $VMSIZE_OFF)" != "$VMSIZE_HEX" ]; then
  say "vmsize stale ($(field "$MACHO" $VMSIZE_OFF)) — patching to $VMSIZE_HEX"
  printf "$(echo "$VMSIZE_HEX" | sed 's/\(..\)/\\x\1/g')" | \
    dd of="$MACHO" bs=1 seek=$VMSIZE_OFF conv=notrunc status=none
  [ "$(field "$MACHO" $VMSIZE_OFF)" = "$VMSIZE_HEX" ] || { say "vmsize patch failed"; exit 1; }
fi

# Heal filesize (in-place; expected = canonical payload size)
fsz_want=$(le64 "$(stat -c %s "$PAYLOAD")")
if [ "$(field "$MACHO" $FILESZ_OFF)" != "$fsz_want" ]; then
  say "filesize stale ($(field "$MACHO" $FILESZ_OFF)) — patching to $fsz_want"
  printf "$(echo "$fsz_want" | sed 's/\(..\)/\\x\1/g')" | \
    dd of="$MACHO" bs=1 seek=$FILESZ_OFF conv=notrunc status=none
  [ "$(field "$MACHO" $FILESZ_OFF)" = "$fsz_want" ] || { say "filesize patch failed"; exit 1; }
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
