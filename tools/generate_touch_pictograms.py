#!/usr/bin/env python3
"""Original supplemental touch pictograms. Deterministic, standard library only."""
import argparse
import math
import re
from pathlib import Path
import struct
import zlib

# 128x128 logical canvas; C circle, E ring, L rounded line, R rectangle,
# O outlined rectangle, P filled polygon. Monochrome translucent round buttons.
GLYPHS = {
    "melee_kick": "C 46 31 8;L 43 44 56 61 10;L 56 61 87 51 10;L 87 51 104 51 9;L 55 61 43 81 10;L 43 81 29 98 9;L 38 47 24 63 7;L 44 47 61 39 7",
    "pick_up": "L 27 86 45 77 8;L 45 77 59 81 8;L 59 81 79 73 8;L 79 73 101 55 8;L 35 87 62 96 8;L 62 96 94 77 8;L 64 59 64 27 7;L 49 42 64 27 7;L 79 42 64 27 7",
    "put_away": "L 27 87 45 77 8;L 45 77 61 81 8;L 61 81 80 73 8;L 80 73 101 55 8;L 36 87 61 96 8;L 61 96 94 77 8;L 64 25 64 57 7;L 49 42 64 57 7;L 79 42 64 57 7",
    "cover": "R 79 26 96 101;C 48 35 8;L 48 49 42 70 10;L 42 70 64 82 10;L 64 82 62 98 8;L 42 70 29 95 8;L 50 52 72 55 7",
    "crouch": "C 67 32 9;L 63 45 45 67 11;L 45 67 74 72 10;L 74 72 56 95 9;L 45 67 30 94 9;L 58 48 81 60 8;L 25 99 96 99 4",
    "phone": "O 40 22 88 106 6;L 51 34 77 34 4;L 52 90 76 90 4",
    "pause": "R 44 31 57 97;R 71 31 84 97",
    "confirm": "L 30 63 53 85 10;L 53 85 99 40 10",
    "cancel": "L 38 38 90 90 10;L 90 38 38 90 10",
    "up": "L 64 94 64 34 9;L 38 59 64 33 9;L 90 59 64 33 9",
    "down": "L 64 34 64 94 9;L 38 69 64 95 9;L 90 69 64 95 9",
    "back": "L 93 64 36 64 9;L 62 38 36 64 9;L 62 90 36 64 9",
    "zoom_in": "E 52 52 25 7;L 70 70 99 99 9;L 37 52 67 52 6;L 52 37 52 67 6",
    "zoom_out": "E 52 52 25 7;L 70 70 99 99 9;L 37 52 67 52 6",
    "deploy": "P 24 56 31 39 44 29 64 25 84 29 97 39 104 56 84 48 64 56 44 48;L 24 56 64 86 4;L 104 56 64 86 4;L 64 56 64 86 4;C 64 89 6;L 64 96 64 108 5",
    "parachute_brake_left": "P 25 46 34 32 50 25 64 24 78 25 94 32 103 46 84 41 64 47 44 41;L 25 46 64 75 4;L 103 46 64 75 4;L 45 63 45 99 7;L 33 86 45 100 7;L 57 86 45 100 7",
    "parachute_brake_right": "P 25 46 34 32 50 25 64 24 78 25 94 32 103 46 84 41 64 47 44 41;L 25 46 64 75 4;L 103 46 64 75 4;L 83 63 83 99 7;L 71 86 83 100 7;L 95 86 83 100 7",
    "detach": "L 29 37 52 60 8;L 76 68 99 91 8;E 36 44 13 6;E 92 84 13 6;L 50 94 79 34 8",
    "smoke": "L 28 91 51 91 8;L 51 91 51 73 8;L 51 73 78 73 8;L 78 73 78 53 8;L 78 53 100 53 8;L 32 63 45 50 7;L 45 50 32 37 7;L 61 43 74 30 7;L 74 30 67 21 7",
    "weapon_wheel": "E 64 64 35 5;L 64 29 64 99 5;L 29 64 99 64 5;C 64 64 10",
    "weapon_select": "P 26 42 102 42 102 56 74 56 74 72 62 72 50 96 32 96 46 57 26 57;L 59 60 83 60 5;L 83 60 83 76 5;L 83 76 64 76 5",
    "next": "P 32 32 81 64 32 96;R 88 32 96 96",
    "previous": "P 96 32 47 64 96 96;R 32 32 40 96",
    "action": "E 64 64 35 6;L 64 43 64 66 8;C 64 82 5",
    "settings": "E 64 64 23 8;E 64 64 9 5;L 64 25 64 40 8;L 64 88 64 103 8;L 25 64 40 64 8;L 88 64 103 64 8;L 36 36 47 47 8;L 81 81 92 92 8;L 36 92 47 81 8;L 81 47 92 36 8",
    "more": "C 36 64 7;C 64 64 7;C 92 64 7",
    "reset": "E 64 64 31 7;P 28 35 54 30 37 55;L 64 48 64 64 6;L 64 64 81 64 6",
    "plus": "L 34 64 94 64 9;L 64 34 64 94 9",
    "minus": "L 34 64 94 64 9",
    "opacity": "E 64 64 35 6;P 64 29 64 99 42 91 31 75 31 53 42 37",
    "handedness": "L 27 64 101 64 7;L 27 64 43 47 7;L 27 64 43 81 7;L 101 64 85 47 7;L 101 64 85 81 7;C 64 39 6;C 64 89 6",
    "speed": "E 64 65 35 6;L 64 65 86 42 7;C 64 65 6;L 33 78 95 78 5",
    "invert": "L 48 32 48 96 7;L 35 46 48 32 7;L 61 46 48 32 7;L 80 32 80 96 7;L 67 82 80 96 7;L 93 82 80 96 7",
    "delete": "O 42 43 86 98 6;L 32 38 96 38 7;L 53 29 75 29 6;L 55 55 55 86 4;L 73 55 73 86 4",
    "score": "P 40 27 88 27 85 59 77 72 51 72 43 59;L 40 36 25 36 6;L 25 36 30 56 6;L 30 56 43 60 6;L 88 36 103 36 6;L 103 36 98 56 6;L 98 56 85 60 6;L 64 72 64 93 7;L 43 98 85 98 8",
    "help": "E 64 64 36 5;L 52 45 61 38 7;L 61 38 75 42 7;L 75 42 78 54 7;L 78 54 64 65 7;L 64 65 64 73 7;C 64 87 5",
    "exit": "O 34 28 70 100 6;L 55 64 101 64 8;L 85 48 101 64 8;L 85 80 101 64 8",
    "drink": "P 36 29 92 29 81 95 47 95;L 43 49 85 49 4;L 77 32 92 19 5",
    "throw": "C 81 39 11;L 30 86 66 53 8;L 50 52 66 53 7;L 66 53 67 69 7;L 26 65 42 53 5",
    "view": "P 19 64 36 47 53 41 75 41 92 47 109 64 92 81 75 87 53 87 36 81;E 64 64 16 5",
}
N = 128
SS = 2
W = N * SS

def segment(x, y, x1, y1, x2, y2):
    dx, dy = x2-x1, y2-y1
    t = max(0, min(1, ((x-x1)*dx+(y-y1)*dy)/(dx*dx+dy*dy or 1)))
    return (x-x1-t*dx)**2+(y-y1-t*dy)**2

def shape(kind, a):
    if kind == "C":
        x,y,r = a
        return (x-r,y-r,x+r,y+r), lambda u,v: (u-x)**2+(v-y)**2 <= r*r
    if kind == "E":
        x,y,r,w = a
        return (x-r-w,y-r-w,x+r+w,y+r+w), lambda u,v: (r-w/2)**2 <= (u-x)**2+(v-y)**2 <= (r+w/2)**2
    if kind == "L":
        x,y,u,v,w = a
        return (min(x,u)-w,min(y,v)-w,max(x,u)+w,max(y,v)+w), lambda i,j: segment(i,j,x,y,u,v) <= (w/2)**2
    if kind == "R":
        x,y,u,v = a
        return (x,y,u,v), lambda i,j: x<=i<=u and y<=j<=v
    if kind == "O":
        x,y,u,v,w = a
        return (x-w,y-w,u+w,v+w), lambda i,j: min(segment(i,j,x,y,u,y),segment(i,j,u,y,u,v),segment(i,j,u,v,x,v),segment(i,j,x,v,x,y)) <= (w/2)**2
    pts = list(zip(a[::2], a[1::2]))
    def polygon(x,y):
        inside = False
        for (u,v),(p,q) in zip(pts,pts[1:]+pts[:1]):
            if (v>y)!=(q>y) and x<(p-u)*(y-v)/(q-v)+u:
                inside = not inside
        return inside
    return (min(a[::2]),min(a[1::2]),max(a[::2]),max(a[1::2])), polygon

def png_chunk(kind, payload):
    return struct.pack(">I", len(payload))+kind+payload+struct.pack(">I", zlib.crc32(kind+payload))

def render(description):
    mask = bytearray(W*W)
    for instruction in description.split(";"):
        kind,*args = instruction.split()
        bounds,hit = shape(kind, list(map(float,args)))
        x0,y0,x1,y1 = bounds
        for y in range(max(0,int(y0*SS)),min(W,math.ceil(y1*SS)+1)):
            for x in range(max(0,int(x0*SS)),min(W,math.ceil(x1*SS)+1)):
                if hit((x+.5)/SS,(y+.5)/SS):
                    mask[y*W+x]=1
    raw=bytearray()
    for y in range(N):
        raw.append(0)
        for x in range(N):
            alpha=lum=0
            for dy in range(SS):
                for dx in range(SS):
                    xx=x+(dx+.5)/SS
                    yy=y+(dy+.5)/SS
                    rr=math.hypot(xx-64,yy-64)
                    if rr>63.5:
                        continue
                    aa=255 if rr>=58.5 else 220
                    ll=180 if rr>=60.5 else 75 if rr>=58.5 else int(65-yy*.22-rr*.18)
                    if mask[(y*SS+dy)*W+x*SS+dx]:
                        aa,ll=255,238
                    alpha+=aa
                    lum+=aa*ll
            gray=round(lum/alpha) if alpha else 0
            raw.extend((gray,gray,gray,round(alpha/(SS*SS))))
    return (b"\x89PNG\r\n\x1a\n"+png_chunk(b"IHDR",struct.pack(">IIBBBBB",N,N,8,6,0,0,0))
            +png_chunk(b"IDAT",zlib.compress(raw,9))+png_chunk(b"IEND",b""))

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--audit",action="store_true",help="Require every static layout icon in the staged resource directory")
    args=p.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    for name,description in GLYPHS.items():
        target=args.output/(name+".png")
        # Hand-authored/replaced art takes precedence over generated defaults.
        if not target.exists():
            target.write_bytes(render(description))
        data=target.read_bytes()
        if data[:8]!=b"\x89PNG\r\n\x1a\n" or len(data)<33:
            raise ValueError(f"Invalid touch icon: {target}")
    if args.audit:
        layout = Path(__file__).resolve().parents[1]/"glue/rexglue-sdk-main/gta4-recomp/src/input/context_touch_layout.cpp"
        source = layout.read_text(encoding="utf-8")
        table = re.search(r'const char\* ActionIconId[\s\S]*?constexpr std::array names = \{([\s\S]*?)\};',source)
        labels = re.search(r'const char\* ContextTouchLabelIcon[\s\S]*?\n\}',source)
        if not table or not labels:
            raise RuntimeError("Touch icon catalog not found")
        ids = set(re.findall(r'"([a-z_]+)"',table.group(1)))
        ids.update(re.findall(r'return "([a-z_]+)"',labels.group(0)))
        ids.update(("punch","enter_vehicle","exit_vehicle","joystick_base","joystick_thumb","next"))
        for name in sorted(ids):
            path=args.output/(name+".png")
            data=path.read_bytes()
            if data[:8]!=b"\x89PNG\r\n\x1a\n" or len(data)<33 or data[12:16]!=b"IHDR":
                raise ValueError(f"Invalid touch icon: {path}")
            w,h=struct.unpack(">II",data[16:24])
            if not (0<w<=1024 and 0<h<=1024):
                raise ValueError(f"Unsupported touch icon dimensions: {path}: {w}x{h}")
        print(f"Touch icon audit: {len(ids)} distinct referenced PNGs present")
    print(f"Touch pictograms: {len(GLYPHS)} supplemental PNGs available")
if __name__=="__main__":
    main()
