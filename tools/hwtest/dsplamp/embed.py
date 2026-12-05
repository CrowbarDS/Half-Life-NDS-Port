#!/usr/bin/env python3
"""The probe's DSP program (build/teak.tlf) as a C array: embed.py <tlf> <header>."""
import os
import sys


def main():
    tlf, out = sys.argv[1], sys.argv[2]
    data = b''
    if os.path.exists(tlf):
        with open(tlf, 'rb') as f:
            data = f.read()
    lines = ['// Made by embed.py from build/teak.tlf: do not edit.',
             '#pragma once',
             '#include <cstdint>',
             '// (Four-byte aligned: the loader reads its headers as words.)',
             'inline constexpr std::uint32_t dlTeakProgramBytes = %d;' % len(data),
             'alignas(4) inline const std::uint8_t dlTeakProgram[] = {']
    for at in range(0, len(data), 16):
        lines.append('    ' + ' '.join('0x%02x,' % b for b in data[at:at + 16]))
    if not data:
        lines.append('    0,')
    lines.append('};')
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    main()
