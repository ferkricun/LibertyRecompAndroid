#!/usr/bin/env python3
"""Experimental fixed-offset IMG3 XTD replacement. Never edits source archives.
No game compatibility claim: verifies index, resource framing and unchanged bytes.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import tempfile

BLOCK = 2048
LIMIT = 64 * 1024 * 1024
MAGIC = 0xA94E2A52
PROTECTED = re.compile(r'radar|minimap|maptile|map_tile|hud|font|frontend|menu|phone|policedb|blip|loading|subtitle|icon|(?:^|[_.-])maps?(?:[_.-]|$)', re.I)


def crypt(data, key, encrypt=False):
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    if key is None or len(key) != 32:
        raise ValueError('encrypted IMG requires a local 32-byte key')
    n = len(data) & ~15
    body = data[:n]
    cipher = Cipher(algorithms.AES(key), modes.ECB())
    for _ in range(16):
        ctx = cipher.encryptor() if encrypt else cipher.decryptor()
        body = ctx.update(body) + ctx.finalize()
    return body + data[n:]


def index(f, key):
    length = f.seek(0, 2)
    f.seek(0)
    raw = f.read(20)
    encrypted = raw[:4] != struct.pack('<I', MAGIC)
    head = crypt(raw, key) if encrypted else raw
    if len(head) != 20:
        raise ValueError('short IMG header')
    magic, version, count, size, stride, _ = struct.unpack('<IIIIHH', head)
    if magic != MAGIC or version != 3 or stride != 16 or not count <= 1000000 or not count * 16 <= size <= 16 * 1024 * 1024 or 20 + size > length:
        raise ValueError('unsupported IMG index')
    raw_table = f.read(size)
    table = crypt(raw_table, key) if encrypted else raw_table
    names = table[count*16:].split(b'\0')
    if len(names) <= count or any(not n for n in names[:count]):
        raise ValueError('invalid name table')
    entries, intervals = {}, []
    for i, name in enumerate(names[:count]):
        name = name.decode('ascii')
        flags, kind, sector, blocks, attrs = struct.unpack_from('<IIIHH', table, i*16)
        offset, allocated = sector * BLOCK, blocks * BLOCK
        resource = bool(flags & 0xc0000000)
        used = allocated - (attrs & 2047) if resource else flags
        if name.casefold() in entries or not 0 <= used <= allocated or offset + allocated > length or (allocated and offset < 20 + size):
            raise ValueError('invalid member bounds or duplicate name')
        if allocated:
            intervals.append((offset, offset+allocated))
        entries[name.casefold()] = (i, name, flags, kind, offset, allocated, used, attrs, resource)
    intervals.sort()
    if any(a[1] > b[0] for a,b in zip(intervals, intervals[1:])):
        raise ValueError('overlapping member extents')
    return raw, table, encrypted, entries, length


def xtd(data):
    order = {b'RSC\x05':'<', b'\x05CSR':'>'}.get(data[:4])
    if not order or len(data) < 20 or data[12:16] != b'\x0f\xf5\x12\xef':
        raise ValueError('unsupported XTD resource header')
    kind, flags = struct.unpack_from(order+'II', data, 4)
    sys = (flags & 2047) << (8 + ((flags >> 11) & 15))
    gfx = ((flags >> 15) & 2047) << (8 + ((flags >> 26) & 15))
    if kind != 7 or not sys or not gfx or sys+gfx > LIMIT or struct.unpack_from('>I',data,16)[0] != len(data)-20:
        raise ValueError('invalid XTD sizes or type')
    pos, total = 20, 0
    while pos < len(data):
        if data[pos] == 255:
            if pos+5 > len(data): raise ValueError('short LZX frame')
            unc, comp = struct.unpack_from('>HH', data, pos+1)
            pos += 5
        else:
            if pos+2 > len(data): raise ValueError('short LZX frame')
            unc, comp = 32768, struct.unpack_from('>H', data, pos)[0]
            pos += 2
        if not 0 < unc <= 32768 or not comp or pos+comp > len(data) or (unc != 32768 and pos+comp != len(data)):
            raise ValueError('invalid LZX frame')
        pos += comp
        total += unc
    if total != sys+gfx: raise ValueError('LZX declared output mismatch')
    return order, flags, sys, gfx


def equal_range(a,b,start,end):
    a.seek(start); b.seek(start)
    while start < end:
        n = min(1024*1024,end-start)
        x,y = a.read(n),b.read(n)
        if len(x)!=n or x!=y: raise ValueError('unexpected archive byte change')
        start += n


def replace(source, replacements, key=None, output=None):
    if PROTECTED.search(source.name): raise ValueError('protected archive')
    if not replacements: raise ValueError('no replacements requested')
    with source.open('rb') as src:
        raw, table, encrypted, entries, length = index(src,key)
        new_table = bytearray(table)
        edits, reports, seen = [], [], set()
        for name,path in replacements:
            folded = name.casefold()
            if folded in seen or folded not in entries or PROTECTED.search(name) or not folded.endswith('.xtd'):
                raise ValueError('duplicate, missing or protected XTD: '+name)
            seen.add(folded)
            i, actual, flags, kind, offset, allocated, used, attrs, resource = entries[folded]
            if not resource or kind!=7 or not 20<=used<=LIMIT or path.stat().st_size>LIMIT:
                raise ValueError('not a bounded XTD member')
            src.seek(offset); original=src.read(used); changed=path.read_bytes()
            a,b=xtd(original),xtd(changed)
            if a[1]!=flags or a[0]!=b[0] or a[2]!=b[2] or b[3]>=a[3] or (a[1]&0xc0007fff)!=(b[1]&0xc0007fff):
                raise ValueError('replacement metadata inconsistent or no graphics reduction')
            blocks=(len(changed)+BLOCK-1)//BLOCK
            if not blocks or blocks*BLOCK>allocated: raise ValueError('replacement exceeds original allocation; fixed-offset mode')
            padding=blocks*BLOCK-len(changed)
            struct.pack_into('<IIIHH',new_table,i*16,b[1],kind,offset//BLOCK,blocks,(attrs&~2047)|padding)
            edits.append((offset,allocated,changed,folded))
            reports.append({'member':actual,'old_bytes':used,'new_bytes':len(changed),'old_blocks':allocated//BLOCK,'new_blocks':blocks,'graphics_before':a[3],'graphics_after':b[3],'sha256':hashlib.sha256(changed).hexdigest()})
        report={'archive':source.name,'encrypted_index':encrypted,'archive_bytes_unchanged':length,'replacements':reports,'written':False}
        if output is None: return report
        if output.exists() or output.resolve()==source.resolve(): raise ValueError('output must be new')
        temp=None
        try:
            with tempfile.NamedTemporaryFile(dir=output.parent,prefix='.img-test-',delete=False) as dst:
                temp=Path(dst.name); src.seek(0); shutil.copyfileobj(src,dst,1024*1024)
                dst.seek(20); dst.write(crypt(bytes(new_table),key,True) if encrypted else new_table)
                for offset,allocated,data,_ in edits:
                    dst.seek(offset); dst.write(data); dst.write(bytes(allocated-len(data)))
            with temp.open('rb') as dst:
                new_raw,actual_table,enc,new_entries,new_length=index(dst,key)
                if new_raw!=raw or actual_table!=new_table or enc!=encrypted or new_length!=length:
                    raise ValueError('output index verification failed')
                cursor=20+len(table)
                for offset,allocated,data,folded in sorted(edits):
                    equal_range(src,dst,cursor,offset)
                    dst.seek(offset)
                    if dst.read(len(data))!=data or any(dst.read(allocated-len(data))) or new_entries[folded][6]!=len(data):
                        raise ValueError('replacement verification failed')
                    cursor=offset+allocated
                equal_range(src,dst,cursor,length)
                if any(new_entries[n]!=e for n,e in entries.items() if n not in seen):
                    raise ValueError('untouched index entry changed')
            os.link(temp,output)  # publish without overwriting even on a race
            report['written']=True
        finally:
            if temp is not None: temp.unlink(missing_ok=True)
        return report


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('archive',type=Path)
    p.add_argument('--replace',action='append',required=True,metavar='NAME=FILE')
    p.add_argument('--key-file',type=Path)
    p.add_argument('--output',type=Path,help='new archive; omit for dry run')
    a=p.parse_args()
    pairs=[]
    for value in a.replace:
        name,sep,path=value.partition('=')
        if not sep or not name or not path: p.error('expected NAME=FILE')
        pairs.append((name,Path(path)))
    key=a.key_file.read_bytes() if a.key_file else None
    print(json.dumps(replace(a.archive,pairs,key,a.output),indent=2))


if __name__=='__main__': main()
