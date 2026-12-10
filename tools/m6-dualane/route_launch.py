"""Hold a validated tile on both ANEs and pass only its resident handles to the test process."""

import fcntl
import hashlib
import os
from contextlib import ExitStack
from pathlib import Path
import pwd
import subprocess
import sys

from dual_tile_60df import BOOT, NODES, PACK, PACK_SHA, retain

ROOT = Path(__file__).resolve().parent


def active_engines(stack):
    if Path('/proc/sys/kernel/random/boot_id').read_text().strip() != BOOT:
        raise RuntimeError('unexpected M6 boot')
    with PACK.open('rb') as pack:
        if hashlib.file_digest(pack, 'sha256').hexdigest() != PACK_SHA:
            raise RuntimeError('resident tile artifact changed')
    lock = stack.enter_context(open('/var/tmp/ane-run.lock'))
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    return [retain(stack, node) for node in NODES]


def child_options(engines=()):
    user = pwd.getpwnam(os.environ['SUDO_USER'])
    env = {**os.environ, 'HOME': user.pw_dir}
    env.pop('Q4_TILE_ANE', None)
    env.pop('LD_PRELOAD', None)
    if engines:
        env['Q4_TILE_ANE'] = ','.join(f'{fd}:{handle:x}' for fd, handle in engines)
        env['LD_PRELOAD'] = str(ROOT / 'route-tile.so')
    return dict(env=env, pass_fds=tuple(fd for fd, _ in engines), user=user.pw_uid,
                group=user.pw_gid, extra_groups=os.getgrouplist(user.pw_name, user.pw_gid))


if __name__ == '__main__':
    if sys.argv[1:] != ['smoke']:
        raise SystemExit('usage: route_launch.py smoke')
    with ExitStack() as stack:
        engines = active_engines(stack)
        subprocess.run([ROOT / 'route-smoke', ROOT / 'route-smoke-gate.q8_0'], check=True, **child_options(engines))
