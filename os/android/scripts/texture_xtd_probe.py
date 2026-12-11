#!/usr/bin/env python3
"""Inspect Xbox GTA IV XTD resources (RSC5 + 0FF512EF).

Read-only. Reframes the continuous 17-bit LZX stream as an in-memory CAB
for Linux libarchive. Does not extract texture pixels or write game assets.
The descriptor layout is the Xbox layout observed in real GTA IV samples,
not the PC grcTexturePC layout. Unsupported layouts fail closed.
"""
import argparse
import ctypes as C
import ctypes.util
import hashlib
import json
from pathlib import Path
import struct

MAX_DECODE = 64 * 1024 * 1024


def unpack_resource(data, allowed_types=(7,)):
    order = {b'RSC\x05': '<', b'\x05CSR': '>'}.get(data[:4])
    if len(data) < 20 or not order or data[12:16] != b'\x0f\xf5\x12\xef':
        raise ValueError('unsupported RSC5/Xbox LZX header')
    kind, flags = struct.unpack_from(order + 'II', data, 4)
    system = (flags & 2047) << (8 + ((flags >> 11) & 15))
    graphics = ((flags >> 15) & 2047) << (8 + ((flags >> 26) & 15))
    total = system + graphics
    if kind not in allowed_types or not system or not graphics or total > MAX_DECODE:
        raise ValueError('not a bounded supported Xbox resource')
    if struct.unpack_from('>I', data, 16)[0] != len(data) - 20:
        raise ValueError('compressed length mismatch')
    frames, pos, produced = [], 20, 0
    while pos < len(data):
        if data[pos] == 255:
            if len(data) - pos < 5:
                raise ValueError('truncated extended LZX frame')
            unc, comp = struct.unpack_from('>HH', data, pos + 1)
            pos += 5
        else:
            if len(data) - pos < 2:
                raise ValueError('truncated LZX frame')
            unc, comp = 32768, struct.unpack_from('>H', data, pos)[0]
            pos += 2
        if not 0 < unc <= 32768 or not comp or pos + comp > len(data):
            raise ValueError('invalid LZX frame bounds')
        if produced + unc > total or (unc != 32768 and pos + comp != len(data)):
            raise ValueError('invalid LZX output framing')
        frames.append((unc, data[pos:pos + comp]))
        pos += comp
        produced += unc
    if produced != total or not frames or len(frames) > 65535:
        raise ValueError('LZX output size mismatch')
    return system, graphics, frames, order


def decode_frames(frames, total):
    # CAB CFDATA blocks and Xbox frames share the same continuous LZX
    # bitstream in the tested samples. Do not reset the dictionary per frame.
    blocks = b''.join(struct.pack('<IHH', 0, len(d), u) + d for u, d in frames)
    file = struct.pack('<IIHHHH', total, 0, 0, 0, 0, 0) + b'payload\0'
    dataoff = 44 + len(file)
    head = struct.pack('<4sIIIIIBBHHHHH', b'MSCF', 0, dataoff + len(blocks),
                       0, 44, 0, 3, 1, 1, 1, 0, 0, 0)
    cab = head + struct.pack('<IHH', dataoff, len(frames), (17 << 8) | 3) + file + blocks
    library = ctypes.util.find_library('archive')
    if not library:
        raise RuntimeError('libarchive not available; install libarchive runtime')
    lib = C.CDLL(library)
    def bind(name, ret, args):
        f = getattr(lib, name)
        f.restype, f.argtypes = ret, args
        return f
    new = bind('archive_read_new', C.c_void_p, [])
    support = bind('archive_read_support_format_cab', C.c_int, [C.c_void_p])
    open_mem = bind('archive_read_open_memory', C.c_int, [C.c_void_p, C.c_void_p, C.c_size_t])
    next_entry = bind('archive_read_next_header', C.c_int, [C.c_void_p, C.POINTER(C.c_void_p)])
    read = bind('archive_read_data', C.c_ssize_t, [C.c_void_p, C.c_void_p, C.c_size_t])
    error = bind('archive_error_string', C.c_char_p, [C.c_void_p])
    free = bind('archive_read_free', C.c_int, [C.c_void_p])
    a = new()
    if not a:
        raise RuntimeError('archive_read_new failed')
    try:
        buf = C.create_string_buffer(cab)
        def check(status):
            if status != 0:
                raise ValueError('CAB decoder: ' + (error(a) or b'unknown error').decode(errors='replace'))
        check(support(a))
        check(open_mem(a, buf, len(cab)))
        entry = C.c_void_p()
        check(next_entry(a, C.byref(entry)))
        output = C.create_string_buffer(total)
        pos = 0
        while pos < total:
            n = read(a, C.byref(output, pos), total - pos)
            if n <= 0:
                raise ValueError('short LZX decode')
            pos += n
        extra = C.create_string_buffer(1)
        if read(a, extra, 1) != 0:
            raise ValueError('LZX decoded size exceeded declared size')
        return output.raw
    finally:
        free(a)


def inspect_dict(system, graphics_size, root=0):
    def u32(off):
        return struct.unpack_from('>I', system, off)[0]
    def ptr(value, size):
        off = value & 0x0fffffff
        if value >> 28 != 5 or off + size > len(system):
            raise ValueError('invalid system pointer')
        return off
    if root < 0 or root + 36 > len(system):
        raise ValueError('short dictionary')
    count, capacity = struct.unpack_from('>HH', system, root + 28)
    hash_count, hash_capacity = struct.unpack_from('>HH', system, root + 20)
    if not 0 < count <= 4096 or count != hash_count or count > capacity or count > hash_capacity:
        raise ValueError('unsupported dictionary counts')
    table = ptr(u32(root + 24), 4 * count)
    hashes = ptr(u32(root + 16), 4 * count)
    items = []
    for i in range(count):
        obj = ptr(u32(table + 4*i), 64)
        name = ptr(u32(obj + 20), 1)
        end = system.find(b'\0', name, min(name + 512, len(system)))
        if end < 0:
            raise ValueError('unterminated texture name')
        name = system[name:end].decode('ascii')
        fetch = ptr(u32(obj + 24), 52)
        w, h, levels = struct.unpack_from('>HHI', system, obj + 28)
        words = struct.unpack_from('>6I', system, fetch + 28)
        if not 0 < levels <= 16 or (words[2] & 8191) + 1 != w or ((words[2] >> 13) & 8191) + 1 != h:
            raise ValueError('unsupported descriptor dimensions')
        base = words[1] & 0x0ffff000
        if words[1] >> 28 != 6 or base >= graphics_size:
            raise ValueError('invalid graphics base pointer')
        mip = words[5] & 0x0ffff000
        if levels > 1 and (words[5] >> 28 != 6 or mip >= graphics_size):
            raise ValueError('invalid mip pointer')
        items.append({'name': name, 'hash': f'{u32(hashes + 4*i):08x}',
                      'width': w, 'height': h, 'levels': levels,
                      'format_id': words[1] & 63,
                      'object_offset': obj, 'fetch_offset': fetch,
                      'graphics_base_offset': base, 'graphics_mip_offset': mip if levels > 1 else None,
                      'fetch_words': [f'{x:08x}' for x in words]})
    return items


def inspect(data):
    sys_size, gfx_size, frames, order = unpack_resource(data)
    payload = decode_frames(frames, sys_size + gfx_size)
    return {'header_endian': 'little' if order == '<' else 'big',
            'system_bytes': sys_size, 'graphics_bytes': gfx_size, 'frames': len(frames),
            'decoded_sha256': hashlib.sha256(payload).hexdigest(),
            'textures': inspect_dict(payload[:sys_size], gfx_size)}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('samples', nargs='+', type=Path)
    p.add_argument('--out', required=True, type=Path)
    a = p.parse_args()
    result = []
    for path in a.samples:
        try:
            if path.stat().st_size > MAX_DECODE:
                raise ValueError('input too large')
            result.append({'file': path.name, **inspect(path.read_bytes())})
        except (OSError, ValueError, RuntimeError) as exc:
            result.append({'file': path.name, 'error': str(exc)})
    with a.out.open('x', encoding='utf-8') as f:
        json.dump(result, f, indent=2)
        f.write('\n')
    ok = sum('error' not in x for x in result)
    print(f'{ok}/{len(result)} XTD inspected: {a.out}')
    if ok != len(result):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
