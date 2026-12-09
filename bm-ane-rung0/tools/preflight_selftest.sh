#!/usr/bin/env bash
# Preflight-path selftest: runs tools/preflight.sh against a staged copy of
# the armed trio under a fake HOME and asserts every branch:
#   clean -> READY rc 0
#   missing payload.vmsize -> rc 2 (fail closed, never guess __bss_end__)
#   corrupted macho tail -> detect STALE, resplice, HEALED rc 0
#   stale vmsize field -> patch in place, READY rc 0
#   stale filesize field -> patch in place, READY rc 0
# Never touches the real ~/scratch trio. Prints PREFLIGHT SELFTEST PASS.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
REAL_SCRATCH="${PF_REAL_SCRATCH:-$HOME/scratch}"
T=/tmp/pf-selftest-home
rm -rf "$T"; mkdir -p "$T/scratch"
for f in w82-payload.bin w82-payload.macho w82-payload.vmsize w82-payload.buildid; do
  [ -f "$REAL_SCRATCH/$f" ] || { echo "missing $REAL_SCRATCH/$f — cannot selftest"; exit 2; }
  cp "$REAL_SCRATCH/$f" "$T/scratch/$f"
done
cp "$here/preflight.sh" "$T/scratch/w82-bmn-preflight.sh"
cd "$T/scratch"
fail=0

HOME=$T bash w82-bmn-preflight.sh >/dev/null 2>&1
[ $? -eq 0 ] && echo "PASS clean READY" || { echo "FAIL clean rc=$?"; fail=1; }

mv w82-payload.vmsize /tmp/
HOME=$T bash w82-bmn-preflight.sh >/dev/null 2>&1
[ $? -eq 2 ] && echo "PASS missing vmsize rc=2" || { echo "FAIL missing vmsize rc=$?"; fail=1; }
mv /tmp/w82-payload.vmsize .

printf "\xde\xad" | dd of=w82-payload.macho bs=1 seek=500 conv=notrunc status=none
HOME=$T bash w82-bmn-preflight.sh 2>&1 | grep -q HEALED
[ $? -eq 0 ] && echo "PASS corrupt tail respliced+healed" || { echo "FAIL corrupt tail"; fail=1; }

printf "\x01\x02\x03\x04\x05\x06\x07\x08" | dd of=w82-payload.macho bs=1 seek=64 conv=notrunc status=none
HOME=$T bash w82-bmn-preflight.sh 2>&1 | grep -q READY
[ $? -eq 0 ] && echo "PASS stale vmsize patched" || { echo "FAIL stale vmsize"; fail=1; }

printf "\x08\x07\x06\x05\x04\x03\x02\x01" | dd of=w82-payload.macho bs=1 seek=80 conv=notrunc status=none
HOME=$T bash w82-bmn-preflight.sh 2>&1 | grep -q READY
[ $? -eq 0 ] && echo "PASS stale filesize patched" || { echo "FAIL stale filesize"; fail=1; }

rm -rf "$T"
[ $fail -eq 0 ] && echo "PREFLIGHT SELFTEST PASS" || exit 1
