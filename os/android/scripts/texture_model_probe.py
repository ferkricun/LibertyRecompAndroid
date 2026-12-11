#!/usr/bin/env python3
"""Read-only candidate discovery for embedded Xbox XDR/XDD texture dictionaries.
No model layout or relocation safety is assumed. Reports contain metadata only.
"""
import argparse
import json
import struct
from pathlib import Path
from texture_img_replace import index, PROTECTED
from texture_xtd_probe import unpack_resource, decode_frames, inspect_dict, MAX_DECODE


def discover(system, graphics_size):
    # Candidate PGDictionary headers, with absolute resource-relative pointers.
    # A structural match is not proof of ownership by a drawable shader group.
    roots, seen = [], set()
    for pos in range(0, len(system)-35, 4):
        if system[pos+16] != 0x50 or system[pos+24] != 0x50:
            continue
        h, hc = struct.unpack_from('>HH', system, pos+20)
        n, nc = struct.unpack_from('>HH', system, pos+28)
        if not 0 < n <= 4096 or n != h or n > nc or h > hc:
            continue
        try:
            items = inspect_dict(system, graphics_size, pos)
        except (ValueError, struct.error):
            continue
        if not all(x['name'].lower().endswith('.dds') and x['name'].isascii()
                   and x['name'].isprintable() for x in items):
            continue
        if len({x['object_offset'] for x in items}) != len(items):
            continue
        signature = tuple(x['object_offset'] for x in items)
        if signature in seen:
            continue
        seen.add(signature)
        roots.append({'root': pos, 'textures': items})
    # Separate pointer-like words from confirmed fetch descriptors. The former
    # may be geometry references or unrelated integers: never relocate them.
    fetch_fields = set()
    for root in roots:
        for x in root['textures']:
            fetch_fields.add(x['fetch_offset']+32)
            if x['levels'] > 1:
                fetch_fields.add(x['fetch_offset']+48)
    other = 0
    for pos in range(0, len(system)-3, 4):
        v = struct.unpack_from('>I', system, pos)[0]
        if v >> 28 == 6 and (v & 0x0fffffff) < graphics_size and pos not in fetch_fields:
            other += 1
    return roots, other


def inspect_model(data):
    s,g,frames,_ = unpack_resource(data, (109,))
    raw = decode_frames(frames,s+g)
    roots, other = discover(raw[:s],g)
    return {'system_bytes':s,'graphics_bytes':g,'candidate_dictionaries':roots,
            'other_graphics_pointer_like_words':other,
            'relocation_verified':False}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('archive',type=Path)
    p.add_argument('--key-file',type=Path,required=True)
    p.add_argument('--limit',type=int,default=24)
    p.add_argument('--out',type=Path,required=True)
    a=p.parse_args()
    if not 1 <= a.limit <= 256 or PROTECTED.search(a.archive.name):
        p.error('invalid limit or protected archive')
    key=a.key_file.read_bytes()
    if len(key)!=32:
        p.error('invalid local key size')
    results=[]
    with a.archive.open('rb') as f:
        _,_,_,entries,_=index(f,key)
        candidates=sorted((e for e in entries.values() if e[8] and e[3]==109 and
                           e[1].lower().endswith(('.xdr','.xdd')) and not PROTECTED.search(e[1])
                           and 20<=e[6]<=MAX_DECODE),key=lambda e:(-e[6],e[1]))
        # Sample both extensions independently so XDR cannot crowd out XDD.
        for suffix in ('.xdr','.xdd'):
            for e in [x for x in candidates if x[1].lower().endswith(suffix)][:a.limit]:
                f.seek(e[4]); data=f.read(e[6])
                try:
                    if len(data)!=e[6]: raise ValueError('short member')
                    result=inspect_model(data)
                except (ValueError,struct.error) as exc:
                    result={'error':str(exc)}
                results.append({'member':e[1],**result})
    with a.out.open('x') as f:
        json.dump({'archive':a.archive.name,'results':results},f,indent=2)
    print('inspected',len(results),'models; candidates in',sum(bool(r.get('candidate_dictionaries')) for r in results))


if __name__=='__main__': main()
