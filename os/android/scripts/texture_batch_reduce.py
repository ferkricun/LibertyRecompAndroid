#!/usr/bin/env python3
"""Offline XTD/IMG reduction planner. Explicit new output only; no installation.

Prefer stored LZX when it fits; use verified compression only when needed.
no texture enlargement, no archive growth, no source overwrites.
"""
import argparse
import json
from pathlib import Path
import tempfile

from texture_xtd_probe import inspect, MAX_DECODE
from texture_xtd_repack import repack, PROTECTED as TEXTURE_PROTECTED
from texture_lzx_encode import compact_resource
from texture_img_replace import index, replace, PROTECTED as ARCHIVE_PROTECTED


def reduce_dictionary(original, budget, min_side=256, max_drops=1, allow_compression=True):
    """Try large candidates first; retain the best fitting intermediate result."""
    # Fixed IMG allocation is only a ceiling; do not increase streaming I/O.
    budget = min(budget, len(original))
    meta = inspect(original)
    if any(TEXTURE_PROTECTED.search(x['name']) for x in meta['textures']):
        return None, {'status': 'protected_dictionary', 'attempts': []}
    candidates = sorted(meta['textures'], key=lambda x: (-x['width'] * x['height'], x['name']))
    current, best, best_count = original, None, 0
    attempts, accepted = [], []
    for item in candidates:
        name = item['name']
        width, height = item['width'], item['height']
        if max(width, height) < min_side or min(width, height) < 128 or item['levels'] < 3 or item['format_id'] not in (18, 19, 20):
            continue
        for _ in range(max_drops):
            if max(width, height) < min_side or min(width, height) < 128:
                break
            try:
                changed, info = repack(current, name)
            except ValueError as exc:
                attempts.append({'texture': name, 'status': 'unsupported', 'reason': str(exc)})
                break
            if (info['new_side'], info['new_height']) != (width // 2, height // 2) or info['graphics_after'] >= info['graphics_before']:
                raise RuntimeError('repack returned inconsistent reduction')
            current = changed
            width, height = info['new_side'], info['new_height']
            accepted.append(info)
            attempts.append({'texture': name, 'status': 'reduced', 'bytes': len(current)})
            # Some first steps are larger than the source after stored LZX
            # encoding. Keep trying locally, but never publish those steps.
            if len(current) <= budget:
                best, best_count = current, len(accepted)
    codec = {'mode': 'stored'}
    if len(accepted) > best_count and allow_compression:
        try:
            compact, stats = compact_resource(current)
        except ValueError as exc:
            # A failed independent decode must never publish the candidate.
            # Preserve any earlier verified stored-block reduction.
            attempts.append({'status': 'compression_rejected', 'reason': str(exc)})
        else:
            attempts.append({'status': 'recompressed', 'bytes': len(compact), **stats})
            if len(compact) <= budget:
                best, best_count = compact, len(accepted)
                codec = {'mode': 'hybrid', **stats}
    if best is None:
        return None, {'status': 'no_fitting_reduction', 'attempts': attempts}
    final = inspect(best)
    if final['graphics_bytes'] >= meta['graphics_bytes']:
        raise RuntimeError('no verified graphics saving')
    return best, {'status': 'candidate', 'attempts': attempts,
                  'reductions': accepted[:best_count], 'graphics_before': meta['graphics_bytes'],
                  'graphics_after': final['graphics_bytes'], 'stored_before': len(original),
                  'stored_after': len(best), 'budget': budget, 'codec': codec}


def plan_archive(source, key, min_side, max_drops, max_members, stage_limit, output, allow_compression=True):
    if ARCHIVE_PROTECTED.search(source.name):
        raise ValueError('protected archive')
    if output is not None and (output.exists() or output.resolve() == source.resolve()):
        raise ValueError('output must be a new independent archive')
    reports, pairs, staged = [], [], 0
    with tempfile.TemporaryDirectory(prefix='gta-xtd-stage-') as temp, source.open('rb') as src:
        _, _, encrypted, entries, length = index(src, key)
        eligible = sorted((e for e in entries.values() if e[8] and e[3] == 7 and
                           e[1].lower().endswith('.xtd') and not ARCHIVE_PROTECTED.search(e[1])),
                          key=lambda e: (-e[6], e[1]))
        for e in eligible[:max_members]:
            _, name, _, _, offset, allocated, used, _, _ = e
            if not 20 <= used <= MAX_DECODE:
                reports.append({'member': name, 'status': 'unsupported_size'})
                continue
            src.seek(offset)
            original = src.read(used)
            if len(original) != used:
                raise ValueError('source member truncated')
            try:
                changed, report = reduce_dictionary(original, allocated, min_side, max_drops, allow_compression)
            except ValueError as exc:
                reports.append({'member': name, 'status': 'unsupported', 'reason': str(exc)})
                continue
            report['member'] = name
            if changed is not None:
                if staged + len(changed) > stage_limit:
                    report['status'] = 'stage_budget_exceeded'
                else:
                    path = Path(temp) / (str(len(pairs)) + '.xtd')
                    path.write_bytes(changed)
                    pairs.append((name, path))
                    staged += len(changed)
            reports.append(report)
        result = replace(source, pairs, key, output) if pairs else None
    return {'archive': source.name, 'encrypted_index': encrypted, 'archive_bytes': length,
            'eligible_members': len(eligible), 'examined_members': len(reports),
            'accepted_members': len(pairs), 'staged_bytes': staged, 'members': reports,
            'publication': result, 'experimental': True}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('input', type=Path)
    p.add_argument('--key-file', type=Path)
    p.add_argument('--min-side', type=int, choices=(256, 512, 1024), default=512)
    p.add_argument('--max-drops', type=int, choices=(1, 2), default=1)
    p.add_argument('--max-members', type=int, default=64)
    p.add_argument('--stage-limit-mib', type=int, default=64)
    p.add_argument('--stored-only', action='store_true', help='disable compressed LZX fallback')
    p.add_argument('--output', type=Path, help='optional NEW IMG or XTD; omit for dry run')
    a = p.parse_args()
    if not 1 <= a.max_members <= 4096 or not 1 <= a.stage_limit_mib <= 256:
        p.error('invalid member or staging limit')
    if a.output is not None and (a.output.exists() or a.output.resolve() == a.input.resolve()):
        p.error('output must be new')
    if ARCHIVE_PROTECTED.search(a.input.name):
        p.error('protected input')
    if a.input.suffix.lower() == '.img':
        key = a.key_file.read_bytes() if a.key_file else None
        if key is not None and len(key) != 32:
            p.error('invalid local key length')
        result = plan_archive(a.input, key, a.min_side, a.max_drops, a.max_members,
                              a.stage_limit_mib * 1048576, a.output, not a.stored_only)
    elif a.input.suffix.lower() == '.xtd':
        if a.input.stat().st_size > MAX_DECODE:
            p.error('input too large')
        original = a.input.read_bytes()
        changed, result = reduce_dictionary(original, len(original), a.min_side, a.max_drops, not a.stored_only)
        result['written'] = False
        if changed is not None and a.output:
            with a.output.open('xb') as f:
                f.write(changed)
            result['written'] = True
    else:
        p.error('expected XTD or IMG input')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
