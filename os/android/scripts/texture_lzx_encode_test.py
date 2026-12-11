#!/usr/bin/env python3
"""Asset-free regression for the experimental offline LZX encoder."""
import random
import struct
from texture_lzx_encode import encode
from texture_xtd_probe import decode_frames


def check(data):
    packed, stats = encode(data)
    frames, pos = [], 0
    while pos < len(packed):
        assert packed[pos] == 255 and pos + 5 <= len(packed)
        u, c = struct.unpack_from('>HH', packed, pos+1)
        pos += 5
        assert 0 < u <= 32768 and c > 0 and pos+c <= len(packed)
        frames.append((u, packed[pos:pos+c]))
        pos += c
    assert decode_frames(frames, len(data)) == data
    assert len(frames) == stats['compressed_frames'] + stats['stored_frames']
    return stats


def main():
    rng = random.Random(222)
    fixed = [b'\0'*4096, b'abc'*10922, b'123abc'*20000,
             bytes(range(256))*256, rng.randbytes(32768)+b'\0'*32768+rng.randbytes(4096),
             rng.randbytes(10000), b'a', b'ab', b'aaa', b'a'*32769]
    modes = [check(data) for data in fixed]
    assert any(x['compressed_frames'] and x['stored_frames'] for x in modes)
    assert any(x['stored_frames'] and not x['compressed_frames'] for x in modes)
    assert any(x['compressed_frames'] and not x['stored_frames'] for x in modes)
    for i in range(80):
        n = rng.randrange(1, 100000)
        base = rng.randbytes(rng.choice([1,2,3,7,16,100,500,1000,3000]))
        data = (base*((n+len(base)-1)//len(base)))[:n]
        if i % 3 == 0:
            data = bytearray(data)
            data[::29] = rng.randbytes(len(data[::29]))
            data = bytes(data)
        if i % 7 == 0:
            data = rng.randbytes(n)
        check(data)
    print('90 independent LZX round trips passed')


if __name__ == '__main__':
    main()
