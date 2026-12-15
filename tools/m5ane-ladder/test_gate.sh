#!/usr/bin/env bash
# Gate tests for tools/m5ane-ladder/run.sh (R11 rung 1). These drive the real
# predicate in gate.sh (sourced, not re-implemented) per the repo rule that
# tests must exercise the actual gate contract. One test per ready-line form.
set -u
cd "$(dirname "$0")" || exit 2
. ./gate.sh

pass=0; fail=0
expect() { # expect <want: PROCEED|STOP> <name> <dmesg text>
  local want=$1 name=$2 got
  got=$(gate_check "$3")
  if [ "$got" = "$want" ]; then
    pass=$((pass+1)); echo "ok: $name -> $got"
  else
    fail=$((fail+1)); echo "FAIL: $name expected $want got $got"
  fi
}

expect PROCEED "cold-boot ready line" \
"myline other stuff
H17 ANE: up at boot, accel node ready
more lines"

expect PROCEED "resume state, signals on separate lines" \
"H17 ANE: resume ok: firmware ready
accel0: node reopened for business"

expect PROCEED "resume state, signals in reverse order" \
"accel0: node reopened for business
H17 ANE: resume ok: firmware ready"

expect PROCEED "resume state, signals on one line" \
"H17 ANE: resume ok: firmware ready and node reopened cleanly"

expect STOP "resume without node reopen" \
"H17 ANE: resume ok: firmware ready
something else entirely"

expect STOP "node reopen without resume line" \
"accel0: node reopened for business"

expect STOP "neither form present" \
"nothing relevant here at all"

expect STOP "empty dmesg" ""

expect PROCEED "lazy boot: node ready, firmware starts on the first request" \
"H17 ANE: accel node ready; firmware starts on the first request"

expect PROCEED "lazy boot, first bring-up succeeded" \
"H17 ANE: accel node ready; firmware starts on the first request
H17 ANE: first bring-up for a request: 0"

expect STOP "lazy boot, first bring-up failed" \
"H17 ANE: accel node ready; firmware starts on the first request
H17 ANE: first bring-up for a request: -71"

expect PROCEED "lazy resume: parked until the next request" \
"H17 ANE: resume ok: parked until the next request"

echo "== $pass passed, $fail failed"
[ "$fail" -eq 0 ]
