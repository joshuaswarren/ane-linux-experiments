#!/usr/bin/env python3
"""Build a stubbed copy of feed.sh for a success-path rehearsal.

Usage: feed_stub_rehearsal.py FEED_SH OUT_SH CAPTURE_DIR

Reads the deployed feed script, replaces the hardware stages (i2c scan,
tuxvdmtool, kisd launch, /dev/m1n1 poll, serial watch, chainload) with
stubs, and keeps everything else live: preflight, the $BID pin, receipt
machinery, the cleanup trap, and the real verifier + rc propagation.

Run the result with:
    STUBCAP=<capture.bin> STUBRC=<chainload rc> bash <out>.sh

STUBCAP is copied to the capture path as chainload's "output"; STUBRC is
the stubbed chainload exit code. Write a STUBBED-RUN.txt marker into the
receipt dir afterward so the run is never mistaken for a real boot.
"""
import re
import sys


def main(feed_sh, out_sh):
    src = open(feed_sh).read()

    src = src.replace(
        'BUS=$(for i in /sys/bus/i2c/devices/*/name; do n=$(cat "$i" 2>/dev/null); '
        'd=$(basename "$(dirname "$i")"); [ "$n" = "cd321x" ] && '
        '[ "${d##*-}" = "0038" ] && echo "/dev/i2c-${d%%-*}"; done | head -1)',
        'BUS=/dev/i2c-stub; say "STUB bus $BUS"')
    src = src.replace(
        'timeout -k 2 30 sudo -n /usr/local/bin/tuxvdmtool -b "$BUS" -a 0x38 '
        'reboot debugusb || fail "tuxvdmtool reboot failed/timed out" 2',
        'say "STUB tuxvdmtool ok" || fail "stub" 2')
    src = src.replace(
        'sudo -n bash -c "RUST_LOG=kisd=debug nohup $HOME/kisd/target/release/kisd '
        '-b 0x348000000 -c 1 > $KISLOG 2>&1 &"',
        'say "STUB kisd"; echo stub-kisd > "$KISLOG"')
    src = re.sub(r'link=""\nfor _ in .*?sleep 0\.1\ndone',
                 'link=/dev/null; say "STUB link $link"', src, flags=re.S)

    i = src.find('sudo -n python3 -u - "$link"')
    j = src.find('rc=$?\nsay "watch rc=$rc"')
    if not (i > 0 and j > i):
        sys.exit("feed.sh layout changed — watch block not found")
    src = src[:i] + 'echo "J873g: host window" > /tmp/w82-feed/wax-watch.log\n' + src[j:]

    src = re.sub(
        r'sudo -n env M1N1DEVICE.*?wax-chain\.log 2>&1 \|\| rc=\$\?',
        'cp "$STUBCAP" /tmp/w82-feed/kis-wax.bin; rc=$STUBRC; '
        'say "STUB chainload rc=$rc"', src, flags=re.S)
    src = src.replace('cd "$HOME/m6-feed/proxyclient"',
                      'cd "$HOME/m6-feed/proxyclient" 2>/dev/null || true')

    open(out_sh, "w").write(src)
    print(f"stub written: {out_sh}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
