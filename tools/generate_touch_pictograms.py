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
    "melee_kick": "C 34 29 10;P 34 42 45 39 60 62 49 73 38 61;L 49 69 43 94 12;L 43 94 28 97 9;L 53 65 76 51 13;L 76 51 98 48 12;L 98 48 104 38 8;L 38 45 23 58 8;L 23 58 32 66 7;L 44 45 61 33 8;L 61 33 69 39 7;L 108 58 117 63 4;L 109 46 118 46 4;L 103 27 111 21 4",
    "pick_up": "P 22 78 35 78 47 65 73 65 81 72 74 79 57 79 57 84 79 84 94 69 102 69 107 76 83 99 55 99 35 91 22 91;R 20 74 30 100;C 54 42 12;L 84 52 84 22 8;P 70 33 84 16 98 33",
    "put_away": "L 25 64 25 87 7;L 25 87 42 101 7;L 42 101 86 101 7;L 86 101 103 87 7;L 103 87 103 64 7;L 25 64 43 64 7;L 85 64 103 64 7;L 64 26 64 75 11;P 45 60 64 82 83 60;C 64 19 8",
    "cover": "R 81 22 98 105;C 49 42 9;L 47 54 35 77 12;L 35 77 60 84 11;L 60 84 50 101 9;L 35 77 25 98 9;L 49 56 70 67 8;L 70 67 80 64 7",
    "crouch": "C 73 41 11;P 59 51 70 52 79 62 58 72 35 72 32 62;L 42 67 77 77 13;L 77 77 57 96 11;L 57 96 79 96 8;L 42 72 32 88 10;L 32 88 45 96 8;L 66 56 87 70 9;L 87 70 89 84 8",
    "phone": "O 40 22 88 106 6;L 51 34 77 34 4;L 52 90 76 90 4",
    "pause": "R 44 31 57 97;R 71 31 84 97",
    "confirm": "L 30 63 53 85 10;L 53 85 99 40 10",
    "cancel": "L 38 38 90 90 10;L 90 38 38 90 10",
    "up": "P 64 24 103 61 79 61 79 101 49 101 49 61 25 61",
    "down": "P 64 104 103 67 79 67 79 27 49 27 49 67 25 67",
    "back": "L 29 51 55 51 8;L 55 51 83 51 8;L 83 51 94 65 8;L 94 65 83 83 8;L 83 83 61 83 8;L 49 32 29 51 8;L 49 70 29 51 8",
    "zoom_in": "E 52 52 25 7;L 70 70 99 99 9;L 37 52 67 52 6;L 52 37 52 67 6",
    "zoom_out": "E 52 52 25 7;L 70 70 99 99 9;L 37 52 67 52 6",
    "deploy": "P 21 53 25 40 35 30 49 24 64 22 79 24 93 30 103 40 107 53 93 47 78 53 64 47 50 53 35 47;L 22 53 58 79 4;L 106 53 70 79 4;L 64 48 64 75 4;C 64 82 7;L 64 92 64 104 7;L 64 99 55 111 5;L 64 99 73 111 5",
    "parachute_brake_left": "P 25 46 34 32 50 25 64 24 78 25 94 32 103 46 84 41 64 47 44 41;L 25 46 64 75 4;L 103 46 64 75 4;L 45 63 45 99 7;L 33 86 45 100 7;L 57 86 45 100 7",
    "parachute_brake_right": "P 25 46 34 32 50 25 64 24 78 25 94 32 103 46 84 41 64 47 44 41;L 25 46 64 75 4;L 103 46 64 75 4;L 83 63 83 99 7;L 71 86 83 100 7;L 95 86 83 100 7",
    "detach": "P 21 44 25 33 35 25 49 20 64 18 79 20 93 25 103 33 107 44 93 40 78 44 64 40 50 44 35 40;L 22 44 54 66 4;L 106 44 74 66 4;C 64 84 8;L 64 94 64 107 7;L 64 100 54 111 5;L 64 100 74 111 5;L 91 66 104 79 6;L 104 66 91 79 6",
    "smoke": "C 81 36 9;C 62 44 10;C 43 55 10;C 34 74 9;L 31 92 55 92 7;L 55 92 71 80 7;L 71 80 88 80 7;L 88 80 99 67 7",
    "weapon_wheel": "E 64 64 37 6;L 64 28 64 43 5;L 64 85 64 100 5;L 28 64 43 64 5;L 85 64 100 64 5;P 43 49 83 49 83 60 64 60 56 80 44 80 51 60 43 60",
    "weapon_select": "P 27 36 99 36 99 51 70 51 70 66 58 66 48 94 32 94 46 52 27 52;L 59 55 78 55 5;L 78 55 78 72 5;L 78 72 59 72 5",
    "next": "P 32 32 81 64 32 96;R 88 32 96 96",
    "previous": "P 96 32 47 64 96 96;R 32 32 40 96",
    "action": "C 64 31 8;P 53 53 53 44 60 44 60 69 68 60 77 60 77 69 85 65 92 69 92 83 78 103 56 103 38 77 41 69 49 71 53 78",
    "settings": "E 64 64 23 8;E 64 64 9 5;L 64 25 64 40 8;L 64 88 64 103 8;L 25 64 40 64 8;L 88 64 103 64 8;L 36 36 47 47 8;L 81 81 92 92 8;L 36 92 47 81 8;L 81 47 92 36 8",
    "more": "C 36 64 7;C 64 64 7;C 92 64 7",
    "reset": "L 33 45 47 31 7;L 47 31 72 28 7;L 72 28 92 42 7;L 92 42 100 64 7;L 100 64 93 87 7;L 93 87 72 100 7;L 72 100 49 97 7;L 49 97 33 82 7;P 24 30 25 56 51 53",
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
    "drink": "L 36 32 92 32 7;L 36 32 47 96 7;L 92 32 81 96 7;L 47 96 81 96 7;P 44 56 84 56 78 91 50 91;L 76 30 90 17 6",
    "throw": "C 40 32 9;L 42 45 51 65 11;L 51 65 31 92 10;L 51 65 67 94 10;L 43 46 64 53 8;L 64 53 78 39 8;L 40 46 25 66 7;C 94 26 10;L 78 23 68 28 4;L 82 12 73 16 4",
    "view": "L 20 64 38 46 7;L 38 46 55 39 7;L 55 39 73 39 7;L 73 39 90 46 7;L 90 46 108 64 7;L 108 64 90 82 7;L 90 82 73 89 7;L 73 89 55 89 7;L 55 89 38 82 7;L 38 82 20 64 7;E 64 64 17 6;C 64 64 7",
    "pop_cork": "P 49 104 83 104 83 71 73 57 73 40 59 40 59 57 49 71;L 51 82 81 82 5;R 61 21 73 31;L 43 30 34 20 4;L 88 27 99 18 4;L 66 14 66 8 4",
    "golf_swing": "C 49 24 8;L 49 37 62 58 10;L 62 58 49 85 10;L 49 85 37 99 8;L 62 58 78 96 9;L 48 40 69 48 7;L 69 48 83 31 7;L 83 31 105 51 5;L 105 51 99 59 8;C 94 100 5",
    "rotate_left": "L 33 39 50 27 7;L 50 27 74 27 7;L 74 27 92 40 7;L 92 40 100 62 7;L 100 62 93 85 7;L 93 85 72 99 7;L 72 99 48 97 7;P 26 25 25 50 51 47",
    "rotate_right": "L 95 39 78 27 7;L 78 27 54 27 7;L 54 27 36 40 7;L 36 40 28 62 7;L 28 62 35 85 7;L 35 85 56 99 7;L 56 99 80 97 7;P 102 25 103 50 77 47",
    "power": "P 72 21 35 67 60 67 52 108 94 54 69 54",
    "dance": "C 64 29 9;L 64 44 56 69 11;L 56 69 36 92 9;L 56 69 79 91 9;L 63 45 36 34 8;L 36 34 26 20 7;L 63 45 90 34 8;L 90 34 102 20 7",
    "opponent": "C 47 38 12;C 81 44 10;P 22 88 25 70 35 61 58 61 68 70 72 88;P 78 70 91 65 103 75 106 88 78 88",
    "free_aim": "L 25 64 45 64 6;L 83 64 103 64 6;L 64 25 64 45 6;L 64 83 64 103 6;C 64 64 5;L 37 37 44 44 4;L 84 44 91 37 4;L 37 91 44 84 4;L 84 84 91 91 4",
    "look_behind": "L 27 70 43 55 6;L 43 55 64 52 6;L 64 52 85 55 6;L 85 55 101 70 6;L 101 70 85 85 6;L 85 85 64 88 6;L 64 88 43 85 6;L 43 85 27 70 6;C 64 70 10;L 92 43 81 32 7;L 81 32 63 27 7;L 63 27 46 31 7;L 46 31 34 41 7;P 24 28 25 49 46 47",
    "place_ball": "C 64 31 12;L 64 47 64 77 7;P 51 66 64 81 77 66;L 30 91 98 91 6;L 30 91 38 101 6;L 98 91 90 101 6",
    "reload": "P 36 42 57 42 57 83 50 91 36 91;R 31 90 61 98;L 78 91 93 80 7;L 93 80 97 57 7;L 97 57 87 39 7;L 87 39 69 32 7;P 69 17 51 32 69 47",
    "horizontal": "L 25 64 103 64 7;P 25 64 45 46 45 82;P 103 64 83 46 83 82",
    "vertical": "L 64 25 64 103 7;P 64 25 46 45 82 45;P 64 103 46 83 82 83",
}
# These legacy PNGs were visually ambiguous; deliberately replace only these
# during resource staging. All other existing art keeps precedence.
REFRESH_LEGACY = {"free_aim", "look_behind", "reload"}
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
        # Existing artwork takes precedence except for the three intentionally
        # refreshed legacy icons. Android staging starts with a clean directory.
        if name in REFRESH_LEGACY or not target.exists():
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
