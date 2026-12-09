#!/usr/bin/env bash
# Selftest for tools/verify_capture.py: builds a synthetic well-formed
# capture + mutants in a temp dir and asserts the verdicts. No hardware.
# Exit 0 only when the verifier passes the good capture and fails every
# mutant with nonzero rc AND the expected check name — a mutant that
# fails a different check than the one it targets is a selftest failure.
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
# name file want_rc [want_fail_check]
expect() {
  local rc=0
  python3 tools/verify_capture.py "$2" 1e1d68ce8a08 >"$D/out-$1.txt" || rc=$?
  if [ "$rc" != "$3" ]; then echo "SELFTEST FAIL $1: rc=$rc want $3"; fail=1; return; fi
  if [ $# -ge 4 ] && ! grep -q "^FAIL $4" "$D/out-$1.txt"; then
    echo "SELFTEST FAIL $1: expected 'FAIL $4' line"; sed 's/^/    /' "$D/out-$1.txt" | head -6; fail=1
  fi
}
expect good "$D/cap-good.bin" 0
# line-drop mutants: name|drop-pattern|expected failing check
for pair in "alive|bm-ane-rung0 payload alive|alive" \
            "nodes|ane nodes found = 2|ane nodes" \
            "psd|rung1: PSD power-on|rung1 PSD" \
            "rung|rung5: done|rung5 done" \
            "park|bm-ane-rung0: done, parked|parked"; do
  n=${pair%%|*}; rest=${pair#*|}; pat=${rest%%|*}; chk=${rest#*|}
  grep -vF "$pat" "$D/cap-good.bin" > "$D/cap-mut-$n.bin" || true
  expect "mut-$n" "$D/cap-mut-$n.bin" 1 "$chk"
done
# substitution mutants: name|sed-expr|expected failing check
for pair in "sub|s/submits=6/submits=5/|submits ran" \
            "src|s/submit_rc=0/submit_rc=1/|submit rc" \
            "cmp|s/cmp=4/cmp=0/|compares nonzero" \
            "mis|s/mismatch=0/mismatch=1/|digests match" \
            "gold|s/gold_bad=0/gold_bad=1/|driver gold" \
            "stray|s/stray=0/stray=1/|no stray events" \
            "unw|s/unwind=0/unwind=1/|teardown clean" \
            "bid|s/BUILD=1e1d68ce8a08/BUILD=deadbeef00/|build id"; do
  n=${pair%%|*}; rest=${pair#*|}; pat=${rest%%|*}; chk=${rest#*|}
  sed "$pat" "$D/cap-good.bin" > "$D/cap-mut-$n.bin"
  expect "mut-$n" "$D/cap-mut-$n.bin" 1 "$chk"
done
# engine dropped between rung2 and rung14 (the quarantine signature):
# rewrite only rung14's copy of the address so rung2 still probes it
awk '/rung14: post-submit/{f=1} f && /ane@22e500000/{sub("ane@22e500000","ane@24e500000")}' \
    "$D/cap-good.bin" > "$D/cap-mut-eng.bin"
expect mut-eng "$D/cap-mut-eng.bin" 1 "rung14 covers rung2 engines"
# rung2 probed no engines -> covers check must fail on the empty set
awk '/rung2: engine read set/{skip=1; print; next} /rung2: done/{skip=0; print; next} !skip' \
    "$D/cap-good.bin" > "$D/cap-mut-noeng.bin"
expect mut-noeng "$D/cap-mut-noeng.bin" 1 "rung14 covers rung2 engines"
# an engine appearing only in rung14 (new, not dropped) must fail the
# symmetric set equality
sed 's/  ane@22e500000: CPU_STATUS=0/  ane@22e500000: CPU_STATUS=0\n  ane@24e500000: CPU_STATUS=0/' \
    "$D/cap-good.bin" > "$D/cap-mut-extraeng.bin"
expect mut-extraeng "$D/cap-mut-extraeng.bin" 1 "rung14 covers rung2 engines"
# NUL-stuffed but well-formed capture must still pass (UART junk class)
python3 - <<PY
raw = open("$D/cap-good.bin","rb").read()
open("$D/cap-nul.bin","wb").write(b"\\0\\0" + raw.replace(b"\\n", b"\\n\\0"))
PY
expect nul "$D/cap-nul.bin" 0
# argc misuse -> rc 2
rc=0; python3 tools/verify_capture.py >/dev/null 2>&1 || rc=$?
[ "$rc" = 2 ] || { echo "SELFTEST FAIL argc: rc=$rc want 2"; fail=1; }
[ "$fail" = 0 ] && echo "SELFTEST PASS (good+nul rc=0, 16 mutants rc=1, argc rc=2)"
exit $fail
