#!/usr/bin/env python3
"""Offline BC1/BC2/BC3 2D resampling for Xbox tiled textures. Experimental, explicit opt-in.
Uses Pillow DDS DXT1/DXT3/DXT5 and the renderer's 32x32-block address permutation.
"""
import io


def tiled_offset(x, y, pitch, bpp_log2=4):
    pitch = (pitch + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (bpp_log2 + 7)
    micro = ((x & 7) + ((y & 14) << 2)) << bpp_log2
    offset = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 1) << 4)
    return ((offset & ~511) << 3) + ((y & 16) << 7) + ((offset & 448) << 2) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 63)


def swap(block, endian):
    order = {0:(0,1,2,3), 1:(1,0,3,2), 2:(3,2,1,0), 3:(2,3,0,1)}[endian]
    return bytes(block[i+j] for i in range(0, len(block), 4) for j in order)


def convert(data, width, height, endian, to_tiled=False, block_bytes=16):
    if block_bytes not in (8, 16):
        raise ValueError('unsupported BC block size')
    log2 = block_bytes.bit_length() - 1
    if width % 4 or height % 4 or min(width,height) < 4:
        raise ValueError('invalid BC extent')
    w,h = width//4,height//4
    pitch = (w+31)&~31
    storage = pitch * ((h+31)&~31) * block_bytes
    expected = w*h*block_bytes if to_tiled else storage
    if len(data) != expected:
        raise ValueError('invalid BC storage size')
    out = bytearray(storage if to_tiled else w*h*block_bytes)
    for y in range(h):
        for x in range(w):
            linear=(y*w+x)*block_bytes
            tiled=tiled_offset(x,y,pitch,log2)
            if tiled+block_bytes>storage:
                raise ValueError('tiled address outside resource')
            src,dst=(linear,tiled) if to_tiled else (tiled,linear)
            out[dst:dst+block_bytes]=swap(data[src:src+block_bytes],endian)
    return bytes(out)


def halve_bc(data, width, height, endian, format_id):
    try:
        from PIL import Image
    except ImportError as exc:
        raise ValueError('single-level BC needs Pillow with DDS encoder') from exc
    if min(width,height)<128 or max(width,height)>2048:
        raise ValueError('unsupported BC dimensions')
    if format_id not in (18, 19, 20):
        raise ValueError('unsupported BC format')
    fourcc = {18:'DXT1', 19:'DXT3', 20:'DXT5'}[format_id]
    block_bytes = 8 if format_id == 18 else 16
    def dds(im):
        stream=io.BytesIO()
        im.save(stream,format='DDS',pixel_format=fourcc)
        raw=stream.getvalue()
        if raw[:4]!=b'DDS ' or raw[84:88]!=fourcc.encode() or len(raw)!=128+im.width*im.height*block_bytes//16:
            raise ValueError('Pillow DDS encoder does not support expected BC format')
        return raw
    linear=convert(data,width,height,endian,block_bytes=block_bytes)
    header=dds(Image.new('RGBA',(width,height)))[:128]
    source=Image.open(io.BytesIO(header+linear)).convert('RGBA')
    reduced=source.resize((width//2,height//2),Image.Resampling.BOX)
    if format_id == 18:
        # BC1 stores only binary alpha. Do not silently alter alpha coverage.
        if source.getchannel('A').getextrema() != (255,255):
            raise ValueError('BC1 cutout resampling requires separate alpha coverage policy')
    encoded=dds(reduced)[128:]
    tiled=convert(encoded,width//2,height//2,endian,True,block_bytes)
    if convert(tiled,width//2,height//2,endian,block_bytes=block_bytes)!=encoded:
        raise ValueError('BC tiling round-trip failed')
    return tiled


def halve_bc3(data, width, height, endian):
    return halve_bc(data,width,height,endian,20)
