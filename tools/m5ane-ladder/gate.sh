#!/usr/bin/env bash
# The m5ane-ladder ready-line predicate, shared by run.sh and test_gate.sh.
# The gate passes iff dmesg shows the cold-boot ready line, or the
# sleep-resume ready state: "resume ok: firmware ready" present AND an accel
# "node reopened" line present. The two resume signals may land on separate
# dmesg lines, so they are matched independently and in any order.
# A kernel that starts the firmware on the first request logs a lazy ready
# line at boot and after sleep instead; the selftest is that first request.
# A failed first bring-up only flags the session, so it stops the gate here.
gate_check() { # gate_check "<dmesg text>" -> prints PROCEED or STOP
  if printf '%s\n' "$1" | grep -q "first bring-up for a request: -"; then
    echo STOP; return 1
  fi
  if printf '%s\n' "$1" | grep -q "H17 ANE: up at boot, accel node ready"; then
    echo PROCEED; return 0
  fi
  if printf '%s\n' "$1" | grep -q "resume ok: firmware ready" \
     && printf '%s\n' "$1" | grep -q "node reopened"; then
    echo PROCEED; return 0
  fi
  if printf '%s\n' "$1" | grep -q -e "firmware starts on the first request" \
     -e "resume ok: parked until the next request"; then
    echo PROCEED; return 0
  fi
  echo STOP; return 1
}
