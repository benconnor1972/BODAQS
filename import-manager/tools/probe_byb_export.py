"""Generate a synthetic BYB V3 compatibility probe (not a production exporter).

The receiver's automatic zero removes its deliberately nonzero baselines.
See docs/design/byb-export-compatibility.md for the unresolved calibration gate.
No original recording or installed application settings are used or changed.
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path


def write_probe(path: Path, *, duration_s: int = 12) -> None:
    header = bytearray(268)
    def text(target, offset, value):
        encoded = value.encode('ascii')
        target[offset:offset + len(encoded)] = encoded
    text(header, 0, 'TELEMETRY-V3-2CONN')
    text(header, 42, 'NULL')
    text(header, 84, 'BODAQS compatibility probe')
    text(header, 132, 'MTB')
    text(header, 142, '500')
    text(header, 152, 'NULL')
    struct.pack_into('<dd', header, 176, 3., 4.)
    struct.pack_into('<HBBBBB', header, 230, 2026, 12, 1, 12, 0, 0)
    struct.pack_into('<H', header, 240, 65535)
    struct.pack_into('<H', header, 248, 65535)
    struct.pack_into('<I', header, 252, 1)
    footer = bytearray(3234)
    struct.pack_into('<H', footer, 32, 0xF0F0)
    text(footer, 34, 'BODAQS synthetic probe')
    for offset in (304, 314, 344, 354, 384, 394):
        text(footer, offset, '200')  # Wheel displacement encoded with identity geometry.
    for offset in (424, 434):
        text(footer, offset, '29')
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('xb') as output:
        output.write(header)
        for index in range(duration_s * 500 + 1):
            time = index / 500
            wave = max(0., min(1., (time - 1) / 4, (9 - time) / 4))
            front, rear = 40 + 80 * wave, 20 + 60 * wave
            record = bytearray(52)
            struct.pack_into('<HH', record, 0, round(front * 4095 / 200), round(rear * 4095 / 200))
            struct.pack_into('<iiff', record, 16, -319500000, 1158600000, 123., 36.)
            struct.pack_into('<H', record, 32, 65535)
            struct.pack_into('<I', record, 36, index * 2 + 3)
            output.write(record)
        output.write(footer)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--duration', type=int, default=12)
    args = parser.parse_args()
    write_probe(args.output, duration_s=args.duration)
