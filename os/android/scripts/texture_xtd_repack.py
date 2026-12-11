#!/usr/bin/env python3
"""Experimental offline XTD mip relocation; never edit input or IMG archives.
Uses uncompressed LZX blocks solely for format proof. Not a shipping compressor.
Only explicitly selected, large power-of-two tiled BC textures in validated XTDs.
"""
import argparse
import json
from pathlib import Path
import re
import struct
from texture_xtd_probe import unpack_resource, decode_frames, inspect_dict

PAGE = 4096
PROTECTED = re.compile(r'radar|maptile|minimap|hud|font|frontend|menu|phone|policedb|blip|loading|subtitle|icon', re.I)


def pack_bits(bits):
    bits += '0' * (-len(bits) % 16)
    return b''.join(int(bits[i:i+16], 2).to_bytes(2, 'little')
                    for i in range(0, len(bits), 16))


def store_lzx(payload):
    result = bytearray()
    for off in range(0, len(payload), 32768):
        chunk = payload[off:off+32768]
        n = len(chunk)
        # LZX stream Intel flag (first block only), type 3, 24-bit length,
        # word alignment, repeated-offset registers and byte payload.
        block = pack_bits(('0' if off == 0 else '') + '011' + f'{n:024b}')
        block += struct.pack('<III', 1, 1, 1) + chunk + (b'\0' if n & 1 else b'')
        result += b'\xff' + struct.pack('>HH', n, len(block)) + block
    return bytes(result)


def repack(data, target, allow_single=False):
    sys_size, gfx_size, frames, order = unpack_resource(data)
    raw = decode_frames(frames, sys_size + gfx_size)
    system, gfx = bytearray(raw[:sys_size]), raw[sys_size:]
    items = inspect_dict(system, gfx_size)
    matches = [x for x in items if x['name'] == target]
    if len(matches) != 1 or any(PROTECTED.search(x['name']) for x in items):
        raise ValueError('target not unique or dictionary protected')
    t = matches[0]
    words = lambda x: [int(v, 16) for v in x['fetch_words']]
    w = words(t)
    width, height, levels = t['width'], t['height'], t['levels']
    single = levels == 1
    allowed = (128, 256, 512, 1024, 2048)
    if (width not in allowed or height not in allowed or max(width, height) < 256 or
            (levels < 3 and not (single and allow_single)) or
            levels > max(width, height).bit_length() or t['format_id'] not in (18, 19, 20) or
            not w[0] & 0x80000000 or (w[0] >> 22) & 511 != width // 32 or
            w[1] & 1024 or w[2] >> 26 or (w[5] >> 9) & 3 != 1 or
            (w[4] >> 2) & 15 or (w[4] >> 6) & 15 != levels - 1):
        raise ValueError('unsupported target layout')
    block_bytes = 8 if t['format_id'] == 18 else 16
    start = t['graphics_base_offset']
    old_mip = t['graphics_mip_offset']
    # BC block rows/columns occupy 32x32-block tiles, including small mips.
    def storage(w, h):
        return ((w + 127) // 128) * ((h + 127) // 128) * 1024 * block_bytes
    end = start + storage(width, height)
    first_retained_size = storage(width // 2, height // 2)
    if first_retained_size >= end - start:
        raise ValueError('tile padding eliminates reduction')
    if any(x % PAGE for x in (start, end, first_retained_size)) or (not single and old_mip % PAGE):
        raise ValueError('unaligned selected texture storage')
    pointers = {}
    for x in items:
        off = x['fetch_offset'] + 28
        pointers[off + 4] = x['graphics_base_offset']
        if x['levels'] > 1:
            pointers[off + 20] = x['graphics_mip_offset']
    addresses = sorted(pointers.values())
    if len(set(addresses)) != len(addresses) or any(a % PAGE for a in addresses):
        raise ValueError('shared or unaligned graphics pointers')
    # Only remove an entire exclusive span bounded by known adjacent pointers.
    if next((a for a in addresses if a > start), gfx_size) != end:
        raise ValueError('base interval not exclusive and exact')
    if not single and (start <= old_mip < end or old_mip + first_retained_size >= next((a for a in addresses if a > old_mip), gfx_size)):
        raise ValueError('retained mip span not exclusive')
    # Reject unrecognized aligned candidate graphics pointers conservatively.
    for off in range(0, sys_size - 3, 4):
        v = struct.unpack_from('>I', system, off)[0]
        if v >> 28 == 6 and (v & 0x0fffffff) < gfx_size and off not in pointers:
            raise ValueError(f'unrecognized possible graphics reference at {off:#x}')
    replacement = b''
    if single:
        if re.search(r'(?:[_-](?:n|nm|normal|spec|s|mask|bump|gloss|ao))(?:[_.-]|$)', target, re.I):
            raise ValueError('single-level shader-data texture protected')
        from texture_bc_reduce import halve_bc
        if w[5] & 0xfffff800:
            raise ValueError('single-level experiment requires unpacked BC')
        replacement = halve_bc(gfx[start:end], width, height, (w[1] >> 6) & 3, t['format_id'])
        if len(replacement) != first_retained_size:
            raise ValueError('unexpected resampled storage size')
    removed = end - start - len(replacement)
    new_gfx = gfx[:start] + replacement + gfx[end:]
    def relocate(a):
        if start <= a < end:
            raise ValueError('pointer into deleted interval')
        return a - removed if a >= end else a
    def set_pointer(off, address):
        old = struct.unpack_from('>I', system, off)[0]
        if address % PAGE or not 0 <= address < len(new_gfx):
            raise ValueError('bad relocated graphics pointer')
        struct.pack_into('>I', system, off, (old & 0xf0000fff) | address)
    base_word = t['fetch_offset'] + 32
    mip_word = t['fetch_offset'] + 48
    for off, address in pointers.items():
        if off == base_word and single:
            set_pointer(off, start)
            continue
        if off == base_word:
            address = old_mip
        elif off == mip_word:
            address = old_mip + first_retained_size
        set_pointer(off, relocate(address))
    new_width, new_height = width // 2, height // 2
    new_levels = 1 if single else levels - 1
    struct.pack_into('>HHI', system, t['object_offset'] + 28, new_width, new_height, new_levels)
    fetch = t['fetch_offset'] + 28
    struct.pack_into('>I', system, fetch, (w[0] & ~(511 << 22)) | ((max(128, new_width) // 32) << 22))
    struct.pack_into('>I', system, fetch + 8, (new_width-1) | ((new_height-1) << 13))
    struct.pack_into('>I', system, fetch + 16, (w[4] & ~(15 << 6)) | ((new_levels-1) << 6))
    flags = struct.unpack_from(order + 'I', data, 8)[0]
    quantum = 1 << (8 + ((flags >> 26) & 15))
    if len(new_gfx) % quantum or not 0 < len(new_gfx) // quantum <= 2047:
        raise ValueError('new graphics size not representable without changing page quantum')
    new_flags = (flags & ~(2047 << 15)) | ((len(new_gfx) // quantum) << 15)
    payload = bytes(system) + new_gfx
    encoded = store_lzx(payload)
    result = data[:8] + struct.pack(order + 'I', new_flags) + data[12:16] + struct.pack('>I', len(encoded)) + encoded
    ns, ng, nf, _ = unpack_resource(result)
    assert (ns, ng) == (sys_size, len(new_gfx))
    decoded = decode_frames(nf, ns + ng)
    if decoded != payload:
        raise ValueError('LZX round-trip mismatch')
    new_items = inspect_dict(decoded[:ns], ng)
    if len(items) != len(new_items):
        raise ValueError('dictionary count changed')
    for old, new in zip(items, new_items):
        if old['name'] != new['name'] or old['hash'] != new['hash']:
            raise ValueError('dictionary identity changed')
        expected = (new_width, new_height, new_levels) if old is t else (old['width'], old['height'], old['levels'])
        if (new['width'], new['height'], new['levels']) != expected or new['format_id'] != old['format_id']:
            raise ValueError('unexpected texture descriptor change')
    return result, {'texture': target, 'old_side': width, 'new_side': new_width,
                    'old_height': height, 'new_height': new_height,
                    'method': 'BC resample' if single else 'reuse mip',
                    'graphics_before': gfx_size, 'graphics_after': ng, 'removed': removed,
                    'stored_before': len(data), 'stored_after': len(result),
                    'roundtrip': 'exact', 'codec': 'LZX stored blocks, experimental'}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('input', type=Path)
    p.add_argument('--texture', required=True)
    p.add_argument('--resample-single', action='store_true', help='explicitly allow experimental BC resampling')
    p.add_argument('--output', type=Path, help='optional NEW standalone XTD; never an installed asset')
    a = p.parse_args()
    if PROTECTED.search(a.input.name):
        p.error('protected input')
    if a.input.stat().st_size > 64 * 1024 * 1024:
        p.error('input exceeds safety limit')
    result, report = repack(a.input.read_bytes(), a.texture, a.resample_single)
    print(json.dumps(report, indent=2))
    if a.output:
        # No overwrite, including original input, and no archive publication.
        with a.output.open('xb') as f:
            f.write(result)


if __name__ == '__main__':
    main()
