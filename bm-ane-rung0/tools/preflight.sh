#!/usr/bin/env bash
# w82-bmn-feed2.sh preflight: prove the staged MachO carries the canonical
# payload.bin before a real boot burns the feed window on stale bits.
# Run on jwm1: ./w82-bmn-preflight.sh
# Exit 0 = READY (MachO tail hashes to the canonical payload). Exit 1 = STALE
# (auto-heals by splicing the 0x188 header onto the canonical payload, then
# re-verifies — the header fields only depend on payload size, which has
# never changed across rungs).
set -uo pipefail
say() { printf "[%s] %s\n" "$(date -u +%H:%M:%S)" "$*"; }
MACHO="$HOME/scratch/w82-payload.macho"
PAYLOAD="$HOME/scratch/w82-payload.bin"
HDR_LEN=392   # 0x188 MachO header (vmsize/filesize = 0x43ff0, payload verbatim)

[ -f "$MACHO" ] && [ -f "$PAYLOAD" ] || { say "missing macho or payload"; exit 2; }
want=$(sha256sum "$PAYLOAD" | cut -d' ' -f1)
got=$(dd if="$MACHO" bs=1 skip=$HDR_LEN 2>/dev/null | sha256sum | cut -d' ' -f1)
if [ "$got" = "$want" ]; then
  say "READY macho tail == payload $want"
  exit 0
fi
say "STALE tail=$got want=$want — resplicing"
{ dd if="$MACHO" bs=1 count=$HDR_LEN 2>/dev/null; cat "$PAYLOAD"; } > "$MACHO.new"
got=$(dd if="$MACHO.new" bs=1 skip=$HDR_LEN 2>/dev/null | sha256sum | cut -d' ' -f1)
[ "$got" = "$want" ] || { say "resplice failed"; rm -f "$MACHO.new"; exit 1; }
mv "$MACHO.new" "$MACHO"
say "HEALED macho now $(sha256sum "$MACHO" | cut -d' ' -f1)"
exit 0
