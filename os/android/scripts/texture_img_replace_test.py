#!/usr/bin/env python3
"""Synthetic IMG replacement regression; requires no GTA assets or real key."""
from pathlib import Path
import struct
import tempfile
from texture_img_replace import BLOCK, MAGIC, crypt, index, replace, xtd


def fixture_xtd(gfx):
    flags = 0xc0000000 | 16 | ((gfx // 256) << 15)
    payload = bytes(4096 + gfx)
    frames = bytearray()
    for off in range(0, len(payload), 32768):
        chunk = payload[off:off+32768]
        n = len(chunk)
        bits = ('0' if off == 0 else '') + '011' + f'{n:024b}'
        bits += '0' * (-len(bits) % 16)
        block = b''.join(int(bits[i:i+16], 2).to_bytes(2, 'little')
                         for i in range(0, len(bits), 16))
        block += struct.pack('<III', 1, 1, 1) + chunk
        frames += b'\xff' + struct.pack('>HH', n, len(block)) + block
    return (struct.pack('>III', 0x05435352, 7, flags)
            + b'\x0f\xf5\x12\xef' + struct.pack('>I', len(frames)) + frames)


def reject(action):
    try:
        action()
    except ValueError:
        return
    raise AssertionError('invalid operation accepted')


def main():
    old, new = fixture_xtd(16384), fixture_xtd(4096)
    other = b'unchanged sentinel' * 13
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        repl = root / 'small.xtd'
        repl.write_bytes(new)
        bigger = root / 'larger.xtd'
        bigger.write_bytes(fixture_xtd(32768))
        for key in (None, bytes(range(32))):
            src = root / ('plain.img' if key is None else 'encrypted.img')
            out = root / (src.stem + '-new.img')
            blocks = (len(old) + BLOCK - 1) // BLOCK
            names = b'city.xtd\0other.dat\0'
            table = (struct.pack('<IIIHH', xtd(old)[1], 7, 1, blocks,
                                 0x2000 | (blocks * BLOCK - len(old)))
                     + struct.pack('<IIIHH', len(other), 0, 1+blocks, 1, 0)
                     + names)
            head = struct.pack('<IIIIHH', MAGIC, 3, 2, len(table), 16, 0)
            if key:
                head, table = crypt(head, key, True), crypt(table, key, True)
            raw = ((head + table).ljust(BLOCK, b'\x11')
                   + old.ljust(blocks * BLOCK, b'\x22')
                   + other.ljust(BLOCK, b'\x33'))
            src.write_bytes(raw)
            assert not replace(src, [('city.xtd', repl)], key)['written']
            report = replace(src, [('city.xtd', repl)], key, out)
            assert report['written'] and src.read_bytes() == raw
            assert out.stat().st_size == len(raw)
            with src.open('rb') as a, out.open('rb') as b:
                orig = index(a, key)[3]
                changed = index(b, key)[3]
                assert orig['other.dat'] == changed['other.dat']
                assert orig['city.xtd'][4] == changed['city.xtd'][4]
                assert changed['city.xtd'][6] == len(new)
            reject(lambda: replace(src, [('city.xtd', repl)], key, out))
            reject(lambda: replace(src, [('other.dat', repl)], key))
            reject(lambda: replace(src, [('city.xtd', bigger)], key))
            reject(lambda: replace(src, [('city.xtd', repl), ('CITY.XTD', repl)], key))
            radar = root / 'radar.img'
            radar.write_bytes(raw)
            reject(lambda: replace(radar, [('city.xtd', repl)], key))
            if key:
                reject(lambda: replace(src, [('city.xtd', repl)], bytes(32)))
            print('passed:', src.name)
    print('synthetic IMG replacement regression passed')


if __name__ == '__main__':
    main()
