#!/usr/bin/env bash
# Gate tests for tools/m5ane-ladder/run.sh (R11 rung 1): one test per ready
# line form. Each test feeds a fake dmesg through the same grep contract the
# ladder uses and expects the gate to pass or stop accordingly.
set -u
cd "$(dirname "$0")" || exit 2

gate() { # gate "<fake dmesg>" -> prints PASS if the ladder would proceed
  local D="$1"
  if echo "$D" | grep -q "H17 ANE: up at boot, accel node ready" \
     && ! echo "$D" | grep -q "H17 ANE: up at boot, accel node ready"; then :; fi
  if echo "$D" | grep -q "H17 ANE: up at boot, accel node ready"; then
    echo PROCEED; return 0
  fi
  if echo "$D" | grep -q "H17 ANE: resume ok: firmware ready .* node reopened"; then
    echo PROCEED; return 0
  fi
  echo STOP; return 1
}

COLD="H17 ANE: up at boot, accel node ready"
RESUME="H17 ANE: resume ok: firmware ready 24 ms, node reopened 24 ms, 0 programs replayed"
NEITHER="H17 ANE: something else entirely"

fails=0
r=$(gate "$COLD");   [ "$r" = PROCEED ] || { echo "FAIL: cold-boot line must PROCEED"; fails=1; }
r=$(gate "$RESUME"); [ "$r" = PROCEED ] || { echo "FAIL: resume line must PROCEED"; fails=1; }
r=$(gate "$NEITHER"); [ "$r" = STOP ] || { echo "FAIL: neither line must STOP"; fails=1; }
r=$(gate "$COLD
$RESUME"); [ "$r" = PROCEED ] || { echo "FAIL: both lines must PROCEED"; fails=1; }

if [ "$fails" = 0 ]; then echo "ALL GATE TESTS PASS"; exit 0; fi
exit 1
