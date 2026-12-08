#!/usr/bin/env python3
"""Verdict on a bm-ane-rung0 feed capture (the chainload --capture blob).

The UART log is the receipt; this script turns it into PASS/FAIL lines a
receipt can cite without a human decoding every io dump. Usage:

    python3 tools/verify_capture.py /tmp/w82-feed/kis-wax.bin

Prints one line per invariant found/missed, the extracted RESULT rollup,
and exits 0 only when every load-bearing invariant holds. Rungs 10-12 are
reported when present (they only run when a pack is staged); their absence
skips the compare/gold checks rather than failing them.
"""
import re
import sys


def text(blob: bytes) -> str:
    return blob.replace(b"\0", b"").decode("utf-8", errors="replace")


def check(name: str, ok: bool, detail: str = "") -> bool:
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f" — {detail}" if detail else ""))
    return ok


def main(path: str, expect_build: str | None = None) -> int:
    blob = open(path, "rb").read()
    log = text(blob)
    ok = True

    ok &= check("alive", "bm-ane-rung0 payload alive" in log)
    # Build tag proves which payload ran; pass the expected value from
    # payload.buildid as argv[2] to pin the capture to a specific build.
    bid = re.search(r"payload alive BUILD=([0-9a-f]+)", log)
    if expect_build:
        ok &= check("build id", bid is not None and bid.group(1) == expect_build,
                    bid.group(0) if bid else "no BUILD= tag in banner")
    elif bid:
        print(f"INFO build {bid.group(1)}")
    m = re.search(r"ane nodes found = (\d+)", log)
    ok &= check("ane nodes", m is not None and int(m.group(1)) >= 1,
                m.group(0) if m else "banner missing")
    ok &= check("rung1 PSD", "rung1: PSD power-on" in log)
    ok &= check("rung7 done", "rung7: done" in log)
    # M6/T8152 has two ane@ nodes; a rung13 "skip" means an engine
    # failed bring-up — a real regression, not an optional rung.
    ok &= check("rung13 done", "rung13: done" in log)
    # rung 14 re-reads each engine's status words post-submit; it always
    # prints, so presence only proves the probe ran — the words themselves
    # are receipt evidence for the quarantine question.
    ok &= check("rung14 done", "rung14: done" in log)
    # Cross-check: every engine rung 2 probed must reappear in rung 14's
    # list. An engine that drops out after concurrent submit is the
    # quarantine signature; a silent skip would pass "rung14 done" alone.
    def engine_lines(hdr: str, done: str, pat: str) -> set:
        sec = re.search(hdr + r"\n(.*?)" + done, log, re.S)
        return set(re.findall(pat, sec.group(1), re.M)) if sec else set()
    r2 = engine_lines("rung2: engine read set", "rung2: done",
                      r"^  (ane@[0-9a-f]+):")
    r14 = engine_lines("rung14: post-submit engine probe", "rung14: done",
                       r"^  (ane@[0-9a-f]+): CPU_STATUS=")
    ok &= check("rung14 covers rung2 engines",
                bool(r2) and r14 == r2,
                f"rung2={sorted(r2)} rung14={sorted(r14)}")
    ok &= check("parked", "bm-ane-rung0: done, parked" in log)

    result = re.search(
        r"rung11/12 RESULT submits=(\d+) submit_rc=(\d+) cmp=(\d+) "
        r"mismatch=(\d+) gold_bad=(\d+) stray=(\d+) unwind=(\d+)", log)
    if result is None:
        ok &= check("RESULT line", False, "no rung11/12 rollup in capture")
        return 1
    submits, submit_rc, cmp_, mismatch, gold_bad, stray, unwind = \
        map(int, result.groups())
    # M6 2-engine run: rung10 + rung12 + rung13 per engine = 6 submits.
    # submits>0 can't catch a rung that silently skipped.
    ok &= check("submits ran", submits == 6, f"submits={submits} (want 6 on 2-engine M6)")
    ok &= check("submit rc", submit_rc == 0, f"{submit_rc} nonzero rc of {submits}")
    ok &= check("compares nonzero", cmp_ > 0,
                f"cmp={cmp_} (0 means no second run/engine compared — ref only)")
    ok &= check("digests match", mismatch == 0, f"mismatch={mismatch} of {cmp_}")
    ok &= check("driver gold", gold_bad == 0, f"gold_bad={gold_bad}")
    ok &= check("no stray events", stray == 0, f"stray={stray} (T2H slots left engine-owned after fin)")
    ok &= check("teardown clean", unwind == 0,
                f"unwind={unwind} (engine refused TERMINATE/DESTROY after submit)")
    print(f"RESULT {result.group(0)}")
    return 0 if ok else 1


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else None))
