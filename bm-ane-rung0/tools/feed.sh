#!/usr/bin/env bash
set -uo pipefail
say() { printf "[%s] %s\n" "$(date -u +%H:%M:%S)" "$*"; }
MACHO="$HOME/scratch/w82-payload.macho"
$HOME/scratch/w82-bmn-preflight.sh || { say "preflight failed — not feeding"; exit 2; }
# The build pin is load-bearing and static: gate on the sidecar up front so
# a missing/empty one does not burn a boot window for an unpinned capture.
BID=""
[ -f "$HOME/scratch/w82-payload.buildid" ] && BID=$(cat "$HOME/scratch/w82-payload.buildid" | tr -d "[:space:]")
[ -n "$BID" ] || { say "no payload.buildid — not feeding"; exit 2; }
# Every failure after this point already costs a window attempt; persist a
# receipt. fail() copies whatever logs exist at that phase (best-effort).
RUNDIR="$HOME/scratch/w82-feed-runs/$(date -u +%Y%m%dT%H%M%SZ)-$$"
mkdir -p "$RUNDIR"
fail() { say "$1"; cp /tmp/w82-feed/wax-watch.log /tmp/w82-feed/wax-chain.log "$KISLOG" "$RUNDIR/" 2>/dev/null; say "receipt: $RUNDIR (phase-fail rc=$2)"; exit "$2"; }
KISLOG=/tmp/w82-feed/kisd-wax2.log; mkdir -p /tmp/w82-feed; rm -f "$KISLOG" /tmp/w82-feed/wax-watch.log /tmp/w82-feed/wax-chain.log /tmp/w82-feed/kis-wax.bin

# find cd321x port controller at 0x38
BUS=$(for i in /sys/bus/i2c/devices/*/name; do n=$(cat "$i" 2>/dev/null); d=$(basename "$(dirname "$i")"); [ "$n" = "cd321x" ] && [ "${d##*-}" = "0038" ] && echo "/dev/i2c-${d%%-*}"; done | head -1)
[ -n "$BUS" ] || fail "no cd321x@0x38" 2
say "reboot debugusb on $BUS"
timeout -k 2 30 sudo -n /usr/local/bin/tuxvdmtool -b "$BUS" -a 0x38 reboot debugusb || fail "tuxvdmtool reboot failed/timed out" 2
sudo -n pkill -x kisd 2>/dev/null; sleep 1
sudo -n rm -f /dev/m1n1
sudo -n bash -c "RUST_LOG=kisd=debug nohup $HOME/kisd/target/release/kisd -b 0x348000000 -c 1 > $KISLOG 2>&1 &"

link=""
for _ in $(seq 1 350); do
  if [ -L /dev/m1n1 ]; then link=$(readlink -f /dev/m1n1); [ -c "$link" ] && break; fi
  sleep 0.1
done
[ -c "$link" ] || { tail -5 "$KISLOG"; fail "kisd never opened device" 3; }
say "kisd opened: $link"
# kisd is ours only for the feed: drop it and the link on every exit path so
# the M6 route returns to w73-owned state, not a foreign daemon holding /dev/m1n1.
cleanup() { sudo -n pkill -x kisd 2>/dev/null; sudo -n rm -f /dev/m1n1; }
trap cleanup EXIT

sudo -n python3 -u - "$link" /tmp/w82-feed/wax-watch.log <<"PY"
import os, select, sys, time, tty
pts, log_path = sys.argv[1], sys.argv[2]
fd = os.open(pts, os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
try:
    tty.setraw(fd)
    buf = bytearray(); deadline = time.monotonic() + 180.0
    with open(log_path, "wb") as log:
        while time.monotonic() < deadline:
            r,_,_ = select.select([fd], [], [], 0.2)
            if not r: continue
            try: chunk = os.read(fd, 4096)
            except BlockingIOError: continue
            if not chunk: break
            log.write(chunk); log.flush(); buf.extend(chunk)
            if b"J873g: host window ended" in buf or b"Booting Linux" in buf:
                sys.stderr.write("MISSED_HOST_WINDOW\n"); sys.exit(2)
            if b"J873g: host window" in buf:
                sys.stdout.write("HOST_WINDOW_SEEN\n"); sys.exit(0)
    sys.stderr.write("TIMEOUT_WAITING_FOR_HOST_WINDOW\n"); sys.exit(4)
finally:
    os.close(fd)
PY
rc=$?
say "watch rc=$rc"
[ $rc -ne 0 ] && { tail -c 800 /tmp/w82-feed/wax-watch.log 2>/dev/null | tr -d "\0" | tail -12; fail "watch rc=$rc" $rc; }

cd "$HOME/m6-feed/proxyclient"
rc=0
sudo -n env M1N1DEVICE="$link" M1N1TIMEOUT=10 HOME="$HOME/m6-feeder" \
  timeout -k 5s 240s python3 -u -B tools/chainload.py --vector-only \
  --capture /tmp/w82-feed/kis-wax.bin --capture-seconds 60 \
  "$MACHO" > /tmp/w82-feed/wax-chain.log 2>&1 || rc=$?
say "CHAINLOAD_EXIT=$rc"
tail -n 25 /tmp/w82-feed/wax-chain.log
# The capture is the receipt: keep it and the verifier output out of /tmp,
# and let the verdict's rc drive the script's exit, not chainload's —
# a clean chainload with a failing verdict used to exit 0.
cp /tmp/w82-feed/kis-wax.bin "$RUNDIR/capture.bin" 2>/dev/null
cp /tmp/w82-feed/wax-chain.log /tmp/w82-feed/wax-watch.log "$KISLOG" "$RUNDIR/" 2>/dev/null
vrc=0
echo "$BID" > "$RUNDIR/expected.buildid"
sha256sum "$HOME/scratch/w82-payload.bin" > "$RUNDIR/payload.sha256" 2>/dev/null
python3 /home/joshuawarren/scratch/w82-verify-capture.py /tmp/w82-feed/kis-wax.bin "$BID" \
  | tee "$RUNDIR/verdict.txt" || vrc=$?
sha256sum "$RUNDIR/capture.bin" > "$RUNDIR/capture.sha256" 2>/dev/null
say "receipt: $RUNDIR (chainload=$rc verify=$vrc)"
[ $rc -eq 0 ] && [ $vrc -eq 0 ] && exit 0
exit $((rc != 0 ? rc : vrc))
