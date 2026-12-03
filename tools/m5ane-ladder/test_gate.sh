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

echo "== $pass passed, $fail failed"
[ "$fail" -eq 0 ]
