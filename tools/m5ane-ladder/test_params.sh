#!/usr/bin/env bash
# Tests for setp in params.sh (sourced, not re-implemented): the knob writer run.sh calls before each selftest rung.
# A rung whose knob this kernel lacks must come out n/a, never a failed write under a label it cannot honour.
set -u
cd "$(dirname "$0")" || exit 2
. ./params.sh
sudo() { [ "$1" = -n ] && shift; "$@"; }  # writes go to a temp dir; no root
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

pass=0; fail=0
check() { # check <name> <got> <want>
  if [ "$2" = "$3" ]; then pass=$((pass+1)); echo "ok: $1"; else fail=$((fail+1)); echo "FAIL: $1: expected [$3] got [$2]"; fi
}

# The M5 kernels as built (3in1r2 and a3m-daily2-ane2740): the directory holds execute_depth only.
mkdir "$T/p"; echo 2 > "$T/p/execute_depth"; PARAMS="$T/p"
out=$(setp exec_map_rw 1); rc=$?
check "absent parameter returns n/a (2)" "$rc" 2
check "absent parameter says so" "$out" "n/a: parameter exec_map_rw absent on this kernel"
check "absent parameter is not written" "$(ls "$T/p")" execute_depth

# A build that declares the knob.
echo 0 > "$T/p/exec_map_rw"
setp exec_map_rw 1; rc=$?
check "present parameter returns written (0)" "$rc" 0
check "present parameter holds the value" "$(cat "$T/p/exec_map_rw")" 1

# A build without the diagnostic parameters directory.
PARAMS=""
out=$(setp exec_dva_bias 0); rc=$?
check "no parameters directory returns n/a (2)" "$rc" 2
check "no parameters directory says so" "$out" "n/a: parameter exec_dva_bias absent on this kernel"

echo "passed $pass, failed $fail"
[ "$fail" = 0 ]
