#!/usr/bin/env python3
"""Read-only RSC5 and plaintext IMG3 metadata probe for installed GTA IV assets.

Format reference: pinned SparkIV/RageLib ResourceHeader and IMG TOC classes.
The Xbox texture object layout is NOT the PC grcTexturePC layout. No writes,
resource decompression or mip offsets are inferred here.
"""
import argparse
import collections
import io
import json
from pathlib import Path, PurePosixPath
import shlex
import struct
import subprocess

GAME = '/sdcard/Android/data/com.libertyrecomp/files/LibertyRecomp/game'
MAX_TOC = 16 * 1024 * 1024
BLOCK = 2048


def sizes(flags):
    return {'system_bytes': (flags & 2047) << (8 + ((flags >> 11) & 15)),
            'graphics_bytes': ((flags >> 15) & 2047) << (8 + ((flags >> 26) & 15))}


def rsc_header(data):
    if len(data) < 14:
        raise ValueError('truncated RSC header')
    order = {b'RSC\x05': '<', b'\x05CSR': '>'}.get(data[:4])
    if order is None:
        raise ValueError('not RSC5')
    kind, flags = struct.unpack_from(order + 'II', data, 4)
    # RageLib reads the codec marker little endian even on big endian RSC.
    codec = {b'\x05\xf5': 'LZX', b'\x78\xda': 'zlib'}.get(data[12:14], 'unknown')
    return {'endian': 'little' if order == '<' else 'big', 'resource_type': kind,
            'flags': f'{flags:08x}', 'codec_marker': data[12:14].hex(), 'codec': codec,
            **sizes(flags)}


def img_header(data, length):
    if len(data) < 20:
        raise ValueError('truncated IMG header')
    order = {b'\x52\x2a\x4e\xa9': '<', b'\xa9\x4e\x2a\x52': '>'}.get(data[:4])
    if order is None:
        raise ValueError('unknown or encrypted IMG header')
    _, version, count, toc, stride, _ = struct.unpack_from(order + 'IIIIHH', data)
    if version != 3 or stride != 16 or count > 1000000 or not count * stride <= toc <= MAX_TOC or 20 + toc > length:
        raise ValueError('unsupported IMG header or invalid TOC bounds')
    return order, count, toc


def img_entries(data, length):
    order, count, toc = img_header(data, length)
    if len(data) < 20 + toc:
        raise ValueError('truncated IMG TOC')
    names = data[20 + count * 16:20 + toc].split(b'\0')
    if len(names) <= count or any(not n for n in names[:count]):
        raise ValueError('invalid IMG name table')
    result, ranges = [], []
    for i in range(count):
        word, kind, start, blocks, flags = struct.unpack_from(order + 'IIIHH', data, 20 + i * 16)
        offset, allocated = start * BLOCK, blocks * BLOCK
        resource = bool(word & 0xc0000000)
        size = allocated - (flags & 2047) if resource else word
        if size < 0 or size > allocated or offset + allocated > length or (allocated and offset < 20 + toc):
            raise ValueError(f'invalid member bounds at {i}')
        if allocated:
            ranges.append((offset, offset + allocated))
        name = names[i].decode('ascii', errors='strict')
        item = {'name': name, 'offset': offset, 'allocated_bytes': allocated,
                'stored_bytes': size, 'resource': resource, 'resource_type': kind,
                'entry_flags': f'{flags:04x}'}
        if resource:
            item.update(sizes(word), resource_flags=f'{word:08x}')
        result.append(item)
    ranges.sort()
    if any(a[1] > b[0] for a, b in zip(ranges, ranges[1:])):
        raise ValueError('overlapping IMG member extents')
    return {'endian': 'little' if order == '<' else 'big', 'members': result}


def safe_rel(value):
    p = PurePosixPath(value)
    if p.is_absolute() or not p.parts or '..' in p.parts or '\0' in value:
        raise ValueError('unsafe inventory path')
    return p


def self_test():
    flags = 0xc0000000 | 4 | (8 << 15)
    for order in ('<', '>'):
        header = struct.pack(order + 'III', 0x05435352, 7, flags) + b'\x05\xf5'
        assert rsc_header(header)['graphics_bytes'] == 2048
        assert rsc_header(header)['system_bytes'] == 1024
        names = b'city.xtd\0'
        toc = 16 + len(names)
        archive = (struct.pack(order + 'IIIIHH', 0xa94e2a52, 3, 1, toc, 16, 0)
                   + struct.pack(order + 'IIIHH', flags, 7, 1, 1, 0x2000 | 16) + names)
        item = img_entries(archive, 4096)['members'][0]
        assert item['stored_bytes'] == 2032 and item['graphics_bytes'] == 2048
        for bad, length in ((archive[:-1], 4096), (archive, 2048)):
            try:
                img_entries(bad, length)
            except ValueError:
                pass
            else:
                raise AssertionError('invalid archive accepted')
    try:
        rsc_header(b'RSC5' + bytes(10))
    except ValueError:
        pass
    else:
        raise AssertionError('ASCII version accepted')
    print('RSC5/IMG3 metadata self-test passed')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--self-test', action='store_true')
    p.add_argument('--inventory', type=Path)
    src = p.add_mutually_exclusive_group()
    src.add_argument('--game-dir', type=Path)
    src.add_argument('--adb', action='store_true')
    p.add_argument('--remote-dir', default=GAME)
    p.add_argument('--serial')
    p.add_argument('--out', type=Path)
    a = p.parse_args()
    if a.self_test:
        self_test()
        return
    if not (a.inventory and a.out and (a.adb or a.game_dir)):
        p.error('specify --inventory, --out and --adb or --game-dir')
    inventory = json.loads(a.inventory.read_text())
    prefix = ['adb'] + (['-s', a.serial] if a.serial else [])
    root = a.game_dir.resolve(strict=True) if a.game_dir else None
    if root and a.out.resolve().is_relative_to(root):
        p.error('output must be outside the game directory')
    def read(path, n):
        if root:
            target = (root / path).resolve(strict=True)
            if not target.is_relative_to(root):
                raise ValueError('path escapes game root')
            with target.open('rb') as f:
                return f.read(n)
        remote = a.remote_dir.rstrip('/') + '/' + str(path)
        return subprocess.run([*prefix, 'exec-out', 'head -c ' + str(n) + ' ' + shlex.quote(remote)],
                              check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE).stdout
    resources, archives, errors = [], [], []
    for group in inventory['resources'].values():
        for entry in group:
            path = safe_rel(entry['path'])
            suffix = path.suffix.lower()
            try:
                if suffix == '.img':
                    _, _, toc = img_header(read(path, 20), entry['bytes'])
                    archives.append({'path': str(path), **img_entries(read(path, 20 + toc), entry['bytes'])})
                elif suffix not in ('.rpf',):
                    resources.append({'path': str(path), **rsc_header(read(path, 14))})
            except (ValueError, OSError, subprocess.CalledProcessError) as exc:
                errors.append({'path': str(path), 'reason': str(exc)[:200]})
    by_type = collections.Counter()
    for item in resources + [m for ar in archives for m in ar['members'] if m['resource']]:
        by_type[str(item['resource_type'])] += item['graphics_bytes']
    report = {'schema': 1, 'resources': resources, 'img_archives': archives, 'errors': errors,
              'graphics_bytes_by_type': dict(by_type),
              'limitations': ['Declared graphics bytes are not live memory or texture bytes alone.',
                              'Encrypted IMG and RPF members are not parsed.',
                              'Big-endian IMG support is a structural probe, not device-verified.',
                              'No Xbox texture object or mip layout parsed. No game data written.']}
    a.out.parent.mkdir(parents=True, exist_ok=True)
    with a.out.open('x', encoding='utf-8') as f:
        json.dump(report, f, indent=2)
        f.write('\n')
    print(f'{len(resources)} loose RSC, {len(archives)} IMG, {len(errors)} unsupported/errors: {a.out}')


if __name__ == '__main__':
    main()
