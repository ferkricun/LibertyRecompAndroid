#!/usr/bin/env python3
"""Asset-free regression for tiled BC3 and rectangular XTD relocation."""
import io
import random
import struct
from PIL import Image
from texture_bc_reduce import convert, halve_bc3
from texture_xtd_probe import unpack_resource, decode_frames, inspect
from texture_xtd_repack import repack, store_lzx


def fixture(graphics, fmt, levels, mip):
    system = bytearray(4096)
    def u32(off, value):
        struct.pack_into('>I', system, off, value)
    u32(16, 0x50000030)
    struct.pack_into('>HH', system, 20, 1, 1)
    u32(24, 0x50000034)
    struct.pack_into('>HH', system, 28, 1, 1)
    u32(48, 123)
    u32(52, 0x50000040)
    u32(84, 0x500000c0)
    u32(88, 0x50000080)
    struct.pack_into('>HHI', system, 92, 256, 128, levels)
    struct.pack_into('>6I', system, 156, 0x82000002, 0x60000040 | fmt,
                     255 | (127 << 13), 0x0d10, (levels-1)<<6,
                     (0x60000000 | mip | 0x200) if mip else 0x200)
    system[192:200] = b'city.dds'
    flags = 0xc0000000 | 16 | ((len(graphics)//256)<<15)
    frames = store_lzx(bytes(system)+graphics)
    return b'RSC\x05'+struct.pack('<II',7,flags)+b'\x0f\xf5\x12\xef'+struct.pack('>I',len(frames))+frames


def raw_graphics(data):
    s,g,f,_ = unpack_resource(data)
    return decode_frames(f,s+g)[s:]


def main():
    rng = random.Random(35)
    for w,h in [(128,128),(256,128),(128,256),(512,256),(256,512),(64,128),(128,64)]:
        for endian in range(4):
            linear = rng.randbytes(w*h)
            tiled = convert(linear,w,h,endian,True)
            assert convert(tiled,w,h,endian) == linear
    graphics = rng.randbytes(32768)
    old = fixture(graphics,18,3,16384)
    new,report = repack(old,'city.dds')
    assert report['removed'] == 16384 and raw_graphics(new) == graphics[16384:]
    item = inspect(new)['textures'][0]
    assert (item['width'],item['height'],item['levels']) == (128,64,2)
    assert item['graphics_base_offset'] == 0 and item['graphics_mip_offset'] == 8192
    # A solid semi-transparent texture checks channel order, filtering and alpha.
    stream = io.BytesIO()
    Image.new('RGBA',(256,128),(120,20,99,128)).save(stream,format='DDS',pixel_format='DXT5')
    dds = stream.getvalue()
    tiled = convert(dds[128:],256,128,1,True)
    old = fixture(tiled,20,1,0)
    try:
        repack(old,'city.dds')
    except ValueError:
        pass
    else:
        raise AssertionError('single-level resampling was not opt-in')
    new,report = repack(old,'city.dds',True)
    assert report['removed'] == 16384
    item = inspect(new)['textures'][0]
    assert (item['width'],item['height'],item['levels']) == (128,64,1)
    header = bytearray(dds[:128])
    struct.pack_into('<II',header,12,64,128)
    decoded = Image.open(io.BytesIO(header+convert(raw_graphics(new),128,64,1))).convert('RGBA')
    assert all(abs(a-b)<=8 for a,b in zip(decoded.getpixel((10,10)),(120,20,99,128)))
    assert raw_graphics(new) == halve_bc3(tiled,256,128,1)
    print('28 tiled round trips; rectangular mip relocation and opt-in BC3 resampling passed')


if __name__ == '__main__':
    main()
