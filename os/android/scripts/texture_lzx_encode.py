#!/usr/bin/env python3
"""Experimental offline Xbox LZX encoder, 17-bit window, 32 KiB frames.

Greedy frame-local matches, verbatim Huffman blocks and stored fallback. This
is a resource-tool encoder, not a replacement for the runtime decoder.
Every produced resource is decoded independently with libarchive and compared.
"""
from bisect import bisect_right
from collections import Counter
import heapq
import struct

from texture_xtd_probe import unpack_resource, decode_frames
from texture_xtd_repack import store_lzx

FRAME = 32768
SLOTS = 34
MAIN = 256 + 8 * SLOTS
LENGTH = 249
EXTRA = [0 if i < 4 else i // 2 - 1 for i in range(SLOTS)]
BASE = [0]
for e in EXTRA:
    BASE.append(BASE[-1] + (1 << e))


class Bits:
    def __init__(self):
        self.out = bytearray()
        self.value = self.count = 0

    def put(self, value, count):
        if not 0 <= count <= 24 or not 0 <= value < 1 << count:
            raise ValueError('invalid bit field')
        self.value = (self.value << count) | value
        self.count += count
        while self.count >= 16:
            self.count -= 16
            self.out += struct.pack('<H', self.value >> self.count)
            self.value &= (1 << self.count) - 1

    def finish(self):
        if self.count:
            self.put(0, 16 - self.count)
        return bytes(self.out)


def lengths(freq, size):
    counts = dict(freq)
    for i in range(size):
        if len(counts) >= 2:
            break
        counts.setdefault(i, 1)
    heap = [(n, i, i) for i, n in counts.items()]
    heapq.heapify(heap)
    serial = size
    while len(heap) > 1:
        a, _, x = heapq.heappop(heap)
        b, _, y = heapq.heappop(heap)
        heapq.heappush(heap, (a+b, serial, (x,y)))
        serial += 1
    result = [0] * size
    stack = [(heap[0][2], 0)]
    while stack:
        node, depth = stack.pop()
        if isinstance(node, int):
            result[node] = depth
        else:
            stack.extend((child, depth+1) for child in node)
    if max(result) > 16:
        # Complete balanced tree over the used symbols, frequent symbols first.
        symbols = sorted(counts, key=lambda i: (-counts[i], i))
        k = (len(symbols)-1).bit_length()
        short = (1 << k) - len(symbols)
        result = [0] * size
        for i, symbol in enumerate(symbols):
            result[symbol] = k-1 if i < short else k
    return result


def codes(lens):
    result, code, prev = {}, 0, 0
    for n, symbol in sorted((n, i) for i, n in enumerate(lens) if n):
        code <<= n - prev
        if code >= 1 << n:
            raise ValueError('oversubscribed Huffman tree')
        result[symbol] = (code, n)
        prev = n
        code += 1
    if not prev or code != 1 << prev:
        raise ValueError('incomplete Huffman tree')
    return result


PRE = [4] * 12 + [5] * 8
PRE_CODES = codes(PRE)


def write_lengths(bits, old, new):
    for n in PRE:
        bits.put(n, 4)
    i = 0
    while i < len(new):
        if not new[i]:
            end = i + 1
            while end < min(i+51, len(new)) and not new[end]:
                end += 1
            run = end - i
            if run >= 20:
                bits.put(*PRE_CODES[18]); bits.put(run-20, 5)
                i += run; continue
            if run >= 4:
                bits.put(*PRE_CODES[17]); bits.put(run-4, 4)
                i += run; continue
        bits.put(*PRE_CODES[(old[i]-new[i]) % 17])
        i += 1


def tokenize(chunk, registers):
    last = {}
    r = list(registers)
    tokens, p = [], 0
    while p < len(chunk):
        key = chunk[p:p+3]
        candidates = last.get(key, ()) if len(key) == 3 else ()
        offsets = [p-q for q in reversed(candidates)]
        offsets.extend(x for x in r if x <= p and x not in offsets)
        best, distance = 2, 0
        limit = min(257, len(chunk)-p)
        for off in offsets:
            q = p-off
            if chunk[q:q+best+1] != chunk[p:p+best+1]:
                continue
            lo, hi = best+1, limit
            while lo < hi:
                mid = (lo+hi+1)//2
                if chunk[q:q+mid] == chunk[p:p+mid]:
                    lo = mid
                else:
                    hi = mid-1
            if lo > best:
                best, distance = lo, off
                if best == limit:
                    break
        if distance and best >= 3:
            if distance in r:
                slot = r.index(distance)
                if slot:
                    r[0], r[slot] = r[slot], r[0]
                extra = nbits = 0
            else:
                slot = bisect_right(BASE, distance+2)-1
                nbits = EXTRA[slot]
                extra = distance+2-BASE[slot]
                r = [distance, r[0], r[1]]
            sym = 256 + slot*8 + min(best-2, 7)
            tokens.append((sym, best-9 if best >= 9 else None, extra, nbits))
            advance = best
        else:
            tokens.append((chunk[p], None, 0, 0))
            advance = 1
        for q in range(p, min(p+advance, len(chunk)-2)):
            k = chunk[q:q+3]
            positions = last.setdefault(k, [])
            positions.append(q)
            if len(positions) > 4:
                del positions[0]
        p += advance
    return tokens, tuple(r)


def verbatim(chunk, first, main_prev, len_prev, registers):
    tokens, new_regs = tokenize(chunk, registers)
    main_lens = lengths(Counter(t[0] for t in tokens), MAIN)
    len_lens = lengths(Counter(t[1] for t in tokens if t[1] is not None), LENGTH)
    main_codes, len_codes = codes(main_lens), codes(len_lens)
    b = Bits()
    if first:
        b.put(0, 1)  # Intel E8 transform disabled
    b.put(1, 3); b.put(len(chunk), 24)
    write_lengths(b, main_prev[:256], main_lens[:256])
    write_lengths(b, main_prev[256:], main_lens[256:])
    write_lengths(b, len_prev, len_lens)
    for sym, footer, extra, nbits in tokens:
        b.put(*main_codes[sym])
        if footer is not None:
            b.put(*len_codes[footer])
        if nbits:
            b.put(extra, nbits)
    return b.finish(), main_lens, len_lens, new_regs


def encode(payload):
    if not payload:
        raise ValueError('empty LZX payload')
    result = bytearray()
    main, lens, regs = [0]*MAIN, [0]*LENGTH, (1,1,1)
    stats = {'compressed_frames': 0, 'stored_frames': 0}
    for off in range(0, len(payload), FRAME):
        chunk = payload[off:off+FRAME]
        block, new_main, new_lens, new_regs = verbatim(chunk, off == 0, main, lens, regs)
        # Stored-block header occupies four bytes even without the first E8 bit.
        stored = store_lzx(chunk)[5:]
        if off:
            b = Bits(); b.put(3, 3); b.put(len(chunk), 24)
            stored = b.finish() + struct.pack('<III',1,1,1) + chunk + (b'\0' if len(chunk)&1 else b'')
        if len(block) < len(stored):
            main, lens, regs = new_main, new_lens, new_regs
            stats['compressed_frames'] += 1
        else:
            block, regs = stored, (1,1,1)
            stats['stored_frames'] += 1
        result += b'\xff' + struct.pack('>HH',len(chunk),len(block)) + block
    return bytes(result), stats


def compact_resource(data):
    system, graphics, frames, _ = unpack_resource(data)
    raw = decode_frames(frames, system + graphics)
    encoded, stats = encode(raw)
    result = data[:16] + struct.pack('>I',len(encoded)) + encoded
    s,g,f,_ = unpack_resource(result)
    if (s,g) != (system,graphics) or decode_frames(f,s+g) != raw:
        raise ValueError('compressed resource failed independent decode')
    return result, stats
