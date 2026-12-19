#!/bin/bash
# Runs ON the M5 (hostname m5max) after a boot of an ANE build. Read-only gate first, then the add-128 selftest.
# nvw4 build: after the plain run (bias 0), tries the DIAGNOSTIC exec_dva_bias values from the argument list
# (default 0x4000 -0x4000). The bias parameter is a runtime knob; a fault line before the selftest still stops it.
set -u
cd "$(dirname "$0")" || exit 2
OUT=/var/tmp/ane-m5-$(date +%Y%m%dT%H%M%S).log
exec > >(tee -a "$OUT") 2>&1
test "$(hostname)" = m5max || { echo "ABORT wrong host $(hostname)"; exit 2; }
echo "kernel $(uname -r) up: $(uptime -p)"
D=$(sudo -n dmesg 2>&1)
echo "== ane dmesg"
echo "$D" | grep -iE "ane|H17|apple-dart" | tail -n 60
echo "== bad lines (oops/WARN/SError/DART fault/stopped)"
# Word-anchored: "DEBUG:" is not "BUG:", "error=0x0" is a clean DART register, dwc3 "Configuration mismatch" is USB.
BAD=$(echo "$D" | grep -E "Oops|\bBUG:|WARNING:|SError|Internal error|translation fault|error=0x[0-9a-f]*[1-9a-f]|bring-up stopped|quarantin|digest mismatch")
echo "${BAD:-none}"
echo "== nodes"
ls -l /dev/accel 2>&1
cat /sys/class/accel/accel*/device/firmware_stage 2>&1
# The gate accepts the cold-boot handoff line, the sleep-resume state
# ("resume ok: firmware ready" plus the accel node "node reopened" line; they
# may land on separate dmesg lines), or a lazy kernel's ready line (firmware
# starts on the first request), and stops on a failed first bring-up. The
# predicate lives in gate.sh and is shared with the tests.
. "$(dirname "$0")/gate.sh"
if ! gate_check "$D" >/dev/null; then
  echo "STOP: ANE not up (no cold-boot, resume or first-request ready line, or a failed first bring-up). Not running selftest."
  echo "log: $OUT"
  exit 3
fi
if [ -n "$BAD" ]; then echo "STOP: bad lines present. Not running selftest."; echo "log: $OUT"; exit 4; fi
PARAMS=$(ls -d /sys/module/ane_h16_program/parameters 2>/dev/null)
echo "diagnostic parameters: ${PARAMS:-none (build without the diagnostic)}"
sel() {
	echo "== add-128 selftest $1 $(date '+%T')"
	N=$(sudo -n dmesg | wc -l)
	python3 sel/ane-run.py --hwx program-0.hwx --case case-x.bin,case-y.bin:case-expected.bin --runs 20 --max-ulp 0
	echo "rc=$?"
	sudo -n dmesg | tail -n +$((N + 1)) | grep -E "H17|H16 fwlog|apple-dart|SError|Oops|BUG:" | tail -n 200
}
. "$(dirname "$0")/params.sh"
# A rung runs only under the mapping its name claims; a knob this kernel cannot set makes its rung n/a.
setp exec_dva_bias 0
if setp exec_map_rw 0; then MAP="inputs read-only"; else MAP="driver default mapping"; fi
sel "$MAP (program 1)"
sel "$MAP (program 2)"
if setp exec_map_rw 1; then
	sel "inputs writable (diagnostic)"
	setp exec_map_rw 0
else
	echo "== add-128 selftest inputs writable (diagnostic): n/a (exec_map_rw not settable on this kernel)"
fi
echo "log: $OUT"
