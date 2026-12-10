#!/usr/bin/env python3
"""Extract reviewed filter2 loops for a standalone host experiment (not a build transform)."""
import argparse
from pathlib import Path
import re

START = 'DEFINE_REX_FUNC(sub_82936CE0) {'
SPECS = (
    ('a', 'loc_82936DA4:', '\t// stfs f4,92(r1)', 0x7908ac1979e43faa,
     (0, 6, 11, 7, 10, 13, 5, 12, 4), (9, 1, 8, 3, 6, 7, 5, 4)),
    ('b', 'loc_82937010:', 'loc_829371A8:', 0xa4e72133ae3dacc,
     (0, 6, 11, 10, 13, 12, 5), (9, 8, 3, 1, 6, 5)),
)


def fingerprint(value):
    h = 14695981039346656037
    for byte in value.encode('utf-8'):
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return h


def extract(source):
    if source.count(START) != 1:
        raise ValueError('reviewed function missing or ambiguous')
    start = source.index(START)
    end = source.index('\nDEFINE_REX_FUNC(', start + len(START))
    function = source[start:end]
    if len(function) != 27168 or fingerprint(function) != 0x0afcbe7ba01165bc:
        raise ValueError('reviewed function changed')
    bodies = {}
    for name, label, end_label, expected, _, _ in SPECS:
        start = function.index(label)
        end = function.index(end_label, start + len(label))
        body = '\n'.join(line for line in function[start:end].splitlines()
                         if line.strip() and not line.strip().startswith('//')
                         and 'disableFlushMode' not in line)
        replacements = ((r'ctx\.f(\d+)\.f64', r'F\1'),
                        (r'f(2[4-9]|3[01])\.f64', r'L\1'),
                        (r'ctx\.r11\.u32', 'ADDR'), (r'ctx\.r11\.s64', 'ADDR64'),
                        (r'ctx\.r10\.s64', 'COUNT64'), (r'ctx\.r10\.u32', 'COUNT'),
                        (r'r31\.u32', 'OBJ'), (r'temp\.u32', 'U'), (r'temp\.f32', 'T'),
                        (r'REX_LOAD_U32', 'R'), (r'REX_STORE_U32', 'W'),
                        (r'double\(float\(std::fma\((.*?)\)\)\)', r'M(\1)'),
                        (r'double\(float\((.*?)\)\)', r'D(\1)'), (r'^\s+', ''))
        for pattern, replacement in replacements:
            body = re.sub(pattern, replacement, body, flags=re.M)
        if fingerprint(body) != expected:
            raise ValueError(f'reviewed loop {name} changed')
        bodies[name] = body
    return bodies


def generate(bodies):
    out = []
    for name, _, _, expected, live, writes in SPECS:
        body = bodies[name]
        if fingerprint(body) != expected:
            raise ValueError(f'reviewed loop {name} changed')
        for variant in range(3):
            code = (f'__attribute__((noinline)) void {name}{variant}(Context& ctx, uint8_t* base, uint32_t OBJ) {{\n'
                    '  Reg temp{}; CR cr6{}; int xer=0;\n'
                    '  double L24{}, L25{}, L26{}, L27{}, L28{}, L29{}, L30{}, L31{};\n')
            if variant == 1:
                code += '  ' + ' '.join(f'double F{i} = ctx.f[{i}];' if i in live else f'double F{i};'
                                        for i in sorted(set(live+writes))) + '\n'
                contents = body
            else:
                contents = re.sub(r'\bF(\d+)\b', r'ctx.f[\1]', body)
            if variant == 2:
                code += '  Reg local_address=ctx.r11, local_count=ctx.r10;\n'
                for old, new in (('ADDR64','local_address.s64'), ('ADDR','local_address.u32'),
                                 ('COUNT64','local_count.s64'), ('COUNT','local_count.u32')):
                    contents = re.sub(r'\b'+old+r'\b', new, contents)
            code += contents + '\n'
            if variant == 1:
                code += '  ' + ' '.join(f'ctx.f[{i}] = F{i};' for i in writes) + '\n'
            elif variant == 2:
                code += '  ctx.r11=local_address; ctx.r10=local_count;\n'
            out.append(code + '}\n')
    return ''.join(out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    args.output.write_text(generate(extract(args.source.read_text(encoding='utf-8'))), encoding='utf-8')
