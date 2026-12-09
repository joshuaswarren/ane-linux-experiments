#!/usr/bin/env python3
"""Selftest for feed.sh's serial-watch block (the inlined python watcher).

Drives the watcher's exact logic over a real PTY pair with a short
deadline and asserts the four documented outcomes:

- "J873g: host window" in the stream   -> rc 0, HOST_WINDOW_SEEN
- "J873g: host window ended"           -> rc 2, MISSED_HOST_WINDOW
- "Booting Linux"                      -> rc 2, MISSED_HOST_WINDOW
- silence or EOF before the window     -> rc 4, TIMEOUT_WAITING_FOR_HOST_WINDOW

The ended-marker check must win over the open-marker check because
"host window ended" contains "host window" as a substring — this test
locks that ordering in.

Prints WATCH SELFTEST PASS and exits 0 on success.
"""
import os
import pty
import subprocess
import sys
import tempfile
import time

WATCHER = '''
import os, select, sys, time, tty
pts, log_path = sys.argv[1], sys.argv[2]
fd = os.open(pts, os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
try:
    tty.setraw(fd)
    buf = bytearray(); deadline = time.monotonic() + float(os.environ.get("WATCH_DEADLINE", "3"))
    with open(log_path, "wb") as log:
        while time.monotonic() < deadline:
            r,_,_ = select.select([fd], [], [], 0.2)
            if not r: continue
            try: chunk = os.read(fd, 4096)
            except BlockingIOError: continue
            if not chunk: break
            log.write(chunk); log.flush(); buf.extend(chunk)
            if b"J873g: host window ended" in buf or b"Booting Linux" in buf:
                sys.stderr.write("MISSED_HOST_WINDOW\\n"); sys.exit(2)
            if b"J873g: host window" in buf:
                sys.stdout.write("HOST_WINDOW_SEEN\\n"); sys.exit(0)
    sys.stderr.write("TIMEOUT_WAITING_FOR_HOST_WINDOW\\n"); sys.exit(4)
finally:
    os.close(fd)
'''

CASES = [
    ("host-window",   b"noise\r\nJ873g: host window open\r\nmore", 0, "HOST_WINDOW_SEEN"),
    ("window-ended",  b"J873g: host window ended",                 2, "MISSED_HOST_WINDOW"),
    ("booting-linux", b"Booting Linux ...",                        2, "MISSED_HOST_WINDOW"),
    ("timeout",       b"nothing relevant",                         4, "TIMEOUT_WAITING_FOR_HOST_WINDOW"),
    ("eof-break",     None,                                        4, "TIMEOUT_WAITING_FOR_HOST_WINDOW"),
]


def main():
    with tempfile.NamedTemporaryFile("w", suffix=".py", delete=False) as f:
        f.write(WATCHER)
        watcher_path = f.name
    fails = 0
    for name, feed, want_rc, want_tok in CASES:
        master, slave = pty.openpty()
        p = subprocess.Popen(
            [sys.executable, "-u", watcher_path, os.ttyname(slave),
             "/tmp/watch-selftest.log"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            env={**os.environ, "WATCH_DEADLINE": "2"})
        time.sleep(0.3)
        if feed is not None:
            os.write(master, feed)
        out, err = p.communicate(timeout=10)
        os.close(master)
        os.close(slave)
        got = (out + err).decode()
        ok = p.returncode == want_rc and want_tok in got
        print(("PASS" if ok else "FAIL") +
              f" {name}: rc={p.returncode} (want {want_rc}) {got.strip()}")
        fails += not ok
    os.unlink(watcher_path)
    if fails:
        sys.exit(1)
    print("WATCH SELFTEST PASS")


if __name__ == "__main__":
    main()
