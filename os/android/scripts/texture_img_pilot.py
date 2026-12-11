#!/usr/bin/env python3
"""Build one experimental IMG copy from one explicitly chosen mip chain.
Never modifies source archives, never installs on device, never prints the key.
"""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile
from texture_img_replace import index, replace, PROTECTED
from texture_xtd_repack import repack
from texture_lzx_encode import compact_resource
from texture_xtd_probe import MAX_DECODE


def pilot(source, key, member, texture, expected_sha, output, compressed=False):
    if PROTECTED.search(source.name) or PROTECTED.search(member):
        raise ValueError('protected archive or member')
    if output is not None and (output.exists() or output.resolve() == source.resolve()):
        raise ValueError('output must be a new path')
    with source.open('rb') as f:
        _, _, _, entries, _ = index(f, key)
        entry = entries.get(member.casefold())
        if entry is None or not entry[8] or entry[3] != 7 or not member.lower().endswith('.xtd') or not 20 <= entry[6] <= MAX_DECODE:
            raise ValueError('not a supported XTD member')
        f.seek(entry[4]); original = f.read(entry[6])
    if len(original) != entry[6] or hashlib.sha256(original).hexdigest() != expected_sha.lower():
        raise ValueError('source member differs from expected sample')
    changed, report = repack(original, texture)
    if compressed:
        changed, codec = compact_resource(changed)
        report['compression'] = codec
    if len(changed) > entry[5]:
        raise ValueError('modified XTD does not fit original sector allocation')
    with tempfile.TemporaryDirectory(prefix='xtd-pilot-') as tmp:
        path = Path(tmp) / 'pilot.xtd'
        path.write_bytes(changed)
        result = replace(source, [(member, path)], key, output)
    return {'source_member_sha256': expected_sha.lower(), 'texture': report,
            'replacement_bytes': len(changed), 'archive': result}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('archive', type=Path)
    p.add_argument('--key-file', type=Path)
    p.add_argument('--member', required=True)
    p.add_argument('--texture', required=True)
    p.add_argument('--expected-sha256', required=True)
    p.add_argument('--output', type=Path, help='new IMG; omit for dry run')
    p.add_argument('--compressed', action='store_true', help='experimental Huffman encoder rather than stored LZX')
    a = p.parse_args()
    if len(a.expected_sha256) != 64 or any(c not in '0123456789abcdefABCDEF' for c in a.expected_sha256):
        p.error('expected a SHA-256 hex digest')
    key = a.key_file.read_bytes() if a.key_file else None
    print(json.dumps(pilot(a.archive, key, a.member, a.texture, a.expected_sha256, a.output, a.compressed), indent=2))


if __name__ == '__main__':
    main()
