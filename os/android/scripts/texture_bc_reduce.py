#!/usr/bin/env python3
"""Offline BC3 2D resampling for Xbox tiled textures. Experimental, explicit opt-in.
Uses Pillow DDS BC3 and the renderer's 32x32-block address permutation.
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


def convert(data, width, height, endian, to_tiled=False):
    if width % 4 or height % 4 or min(width,height) < 4:
        raise ValueError('invalid BC3 extent')
    w,h = width//4,height//4
    pitch = (w+31)&~31
    storage = pitch * ((h+31)&~31) * 16
    expected = w*h*16 if to_tiled else storage
    if len(data) != expected:
        raise ValueError('invalid BC3 storage size')
    out = bytearray(storage if to_tiled else w*h*16)
    for y in range(h):
        for x in range(w):
            linear=(y*w+x)*16
            tiled=tiled_offset(x,y,pitch)
            if tiled+16>storage:
                raise ValueError('tiled address outside resource')
            src,dst=(linear,tiled) if to_tiled else (tiled,linear)
            out[dst:dst+16]=swap(data[src:src+16],endian)
    return bytes(out)


def halve_bc3(data, width, height, endian):
    try:
        from PIL import Image
    except ImportError as exc:
        raise ValueError('single-level BC3 needs Pillow with DDS DXT5 encoder') from exc
    if min(width,height)<128 or max(width,height)>2048:
        raise ValueError('unsupported BC3 dimensions')
    def dds(im):
        stream=io.BytesIO()
        im.save(stream,format='DDS',pixel_format='DXT5')
        raw=stream.getvalue()
        if raw[:4]!=b'DDS ' or raw[84:88]!=b'DXT5' or len(raw)!=128+im.width*im.height:
            raise ValueError('Pillow DDS encoder does not support expected BC3 format')
        return raw
    linear=convert(data,width,height,endian)
    header=dds(Image.new('RGBA',(width,height)))[:128]
    source=Image.open(io.BytesIO(header+linear)).convert('RGBA')
    reduced=source.resize((width//2,height//2),Image.Resampling.BOX)
    encoded=dds(reduced)[128:]
    tiled=convert(encoded,width//2,height//2,endian,True)
    if convert(tiled,width//2,height//2,endian)!=encoded:
        raise ValueError('BC3 tiling round-trip failed')
    return tiled
