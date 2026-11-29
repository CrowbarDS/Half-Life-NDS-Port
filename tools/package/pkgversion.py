#!/usr/bin/env python3
"""The converter's version (git describe: v0.4.2, v0.5.0-rc.1, or between
tags v0.4.2-484-g60f747e, -dirty if changed) as a package's version.

  pkgversion.py <version> deb     0.4.2+484.g60f747e  (a later build sorts after)
  pkgversion.py <version> arch    0.4.2.r484.g60f747e
  pkgversion.py --self-test

A test version (rc, beta...) sorts before its release: deb 0.5.0~rc.1,
arch 0.5.0rc.1.
"""
import re
import shutil
import subprocess
import sys


def parse(version):
    """(release, pre, builds since, commit, dirty), or None."""
    text = version.strip()
    dirty = text.endswith('-dirty')
    if dirty:
        text = text[:-len('-dirty')]
    since, commit = None, None
    m = re.fullmatch(r'(.*)-(\d+)-g([0-9a-f]+)', text)
    if m:
        text, since, commit = m.group(1), m.group(2), m.group(3)
    m = re.fullmatch(r'v?(\d+(?:\.\d+)*)(?:-([0-9A-Za-z.]+))?', text)
    if m:
        return m.group(1), m.group(2), since, commit, dirty
    if re.fullmatch(r'[0-9a-f]{4,40}', text):  # (no tag: only the commit)
        return '0', None, None, text, dirty
    return None


def deb(version):
    parts = parse(version)
    if parts is None:
        return '0~' + re.sub(r'[^0-9A-Za-z.+~]', '.', version)
    release, pre, since, commit, dirty = parts
    out = release + ('~' + pre if pre else '')
    if since:
        out += '+%s.g%s' % (since, commit)
    elif commit:
        out += '~git' + commit
    return out + ('.dirty' if dirty else '')


def arch(version):
    parts = parse(version)
    if parts is None:
        return '0.' + re.sub(r'[^0-9A-Za-z.]', '.', version)
    release, pre, since, commit, dirty = parts
    out = release + (pre if pre else '')
    if since:
        out += '.r%s.g%s' % (since, commit)
    elif commit:
        out += '.g' + commit
    return out + ('.dirty' if dirty else '')


def self_test():
    cases = [
        ('v0.4.2', '0.4.2', '0.4.2'),
        ('v0.4.2-484-g60f747e', '0.4.2+484.g60f747e', '0.4.2.r484.g60f747e'),
        ('v0.4.2-484-g60f747e-dirty', '0.4.2+484.g60f747e.dirty', '0.4.2.r484.g60f747e.dirty'),
        ('v0.5.0-rc.1', '0.5.0~rc.1', '0.5.0rc.1'),
        ('v0.5.0-rc.1-3-gabc1234', '0.5.0~rc.1+3.gabc1234', '0.5.0rc.1.r3.gabc1234'),
        ('60f747e', '0~git60f747e', '0.g60f747e'),
        ('unknown', '0~unknown', '0.unknown'),
    ]
    failed = 0
    for given, want_deb, want_arch in cases:
        for kind, got, want in (('deb', deb(given), want_deb), ('arch', arch(given), want_arch)):
            if got != want:
                print('pkgversion: %s %s gave %s, not %s' % (given, kind, got, want), file=sys.stderr)
                failed += 1
    # (dpkg's order, where there is a dpkg: a test version before its
    # release, a later build after it.)
    if shutil.which('dpkg'):
        order = [deb('v0.5.0-rc.1'), deb('v0.5.0'), deb('v0.5.0-1-gabc1234')]
        for a, b in zip(order, order[1:]):
            if subprocess.run(['dpkg', '--compare-versions', a, 'lt', b]).returncode != 0:
                print('pkgversion: dpkg does not put %s before %s' % (a, b), file=sys.stderr)
                failed += 1
    if failed == 0:
        print('pkgversion: self-test passed')
    return 1 if failed else 0


def main(argv):
    if argv[1:] == ['--self-test']:
        return self_test()
    if len(argv) != 3 or argv[2] not in ('deb', 'arch'):
        print(__doc__, file=sys.stderr)
        return 2
    print(deb(argv[1]) if argv[2] == 'deb' else arch(argv[1]))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
