#!/usr/bin/env bash
# Selftest for tools/verify_capture.py: builds a synthetic well-formed
# capture + mutants in a temp dir and asserts the verdicts. No hardware.
# Exit 0 only when the verifier passes the good capture and fails every
# mutant with nonzero rc.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT

cat > "$D/cap-good.bin" <<'EOF'
m1n1 chainload
bm-ane-rung0 payload alive BUILD=1e1d68ce8a08
ane nodes found = 2
rung1: PSD power-on
rung1: done
rung2: engine read set
  ane@20e500000: present
  ane@22e500000: present
rung2: done
rung3: done
rung4: done
rung5: done
rung6: done
rung7: done
rung13: done
rung14: post-submit engine probe
  ane@20e500000: CPU_STATUS=0
  ane@22e500000: CPU_STATUS=0
rung14: done
rung11/12 RESULT submits=6 submit_rc=0 cmp=4 mismatch=0 gold_bad=0 stray=0 unwind=0
bm-ane-rung0: done, parked
EOF

fail=0
expect() { # name file want_rc
  local rc=0
  python3 tools/verify_capture.py "$2" 1e1d68ce8a08 >"$D/out-$1.txt" || rc=$?
  if [ "$rc" != "$3" ]; then echo "SELFTEST FAIL $1: rc=$rc want $3"; fail=1; fi
}
expect good "$D/cap-good.bin" 0
for pair in "rung:rung5: done" "eng:  ane@22e500000: CPU_STATUS=0" \
            "sub:submits=6" "mis:mismatch=0" \
            "nores:rung11/12 RESULT submits=6" "bid:BUILD=1e1d68ce8a08"; do
  n=${pair%%:*}; pat=${pair#*:}
  grep -vF "$pat" "$D/cap-good.bin" > "$D/cap-mut-$n.bin" || true
  # submits/mismatch/bid mutants need a substitution, not a line drop
  case $n in
    sub) sed 's/submits=6/submits=5/' "$D/cap-good.bin" > "$D/cap-mut-$n.bin";;
    mis) sed 's/mismatch=0/mismatch=1/' "$D/cap-good.bin" > "$D/cap-mut-$n.bin";;
    bid) sed 's/BUILD=1e1d68ce8a08/BUILD=deadbeef00/' "$D/cap-good.bin" > "$D/cap-mut-$n.bin";;
  esac
  expect "mut-$n" "$D/cap-mut-$n.bin" 1
done
[ "$fail" = 0 ] && echo "SELFTEST PASS (good rc=0, 6 mutants rc=1)"
exit $fail
