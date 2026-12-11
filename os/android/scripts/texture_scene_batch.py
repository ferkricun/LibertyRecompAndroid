#!/usr/bin/env python3
"""Build independent optimized copies of explicitly selected scene IMG archives."""
import argparse
import json
import hashlib
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path
from texture_batch_reduce import plan_archive

PROFILES = {'balanced': (512, 1), 'aggressive': (256, 2)}


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1048576), b''):
            h.update(chunk)
    return h.hexdigest()


def process_one(src, key, side, drops, directory, write):
    before = digest(src)
    dest = directory / src.name if write else None
    report = plan_archive(src, key, side, drops, 4096, 256*1048576, dest)
    if digest(src) != before:
        raise RuntimeError('source changed during processing: '+str(src))
    report['source_sha256'] = before
    report['output_sha256'] = digest(dest) if dest is not None and dest.is_file() else None
    with (directory / (src.name+'.json')).open('x') as f:
        json.dump(report, f, indent=2)
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('archives', nargs='+', type=Path)
    p.add_argument('--key-file', required=True, type=Path)
    p.add_argument('--profile', choices=PROFILES, default='balanced')
    p.add_argument('--output-dir', required=True, type=Path)
    p.add_argument('--write', action='store_true', help='publish independent copies; default dry run')
    p.add_argument('--jobs', type=int, default=1, help='parallel archives (1-4)')
    a = p.parse_args()
    if not 1 <= a.jobs <= 4:
        p.error('jobs must be between 1 and 4')
    key = a.key_file.read_bytes()
    if len(key) != 32:
        p.error('invalid key length')
    names = [x.name.casefold() for x in a.archives]
    if len(set(names)) != len(names):
        p.error('duplicate archive names')
    for src in a.archives:
        if not src.is_file() or src.suffix.lower() != '.img':
            p.error('expected existing IMG: '+str(src))
    a.output_dir.mkdir(parents=True, exist_ok=False)
    side, drops = PROFILES[a.profile]
    total = {'archives': 0, 'accepted_members': 0, 'graphics_removed': 0,
             'member_bytes_removed': 0}
    failures = {}
    with ProcessPoolExecutor(max_workers=a.jobs) as pool:
        pending = {pool.submit(process_one, src, key, side, drops, a.output_dir, a.write): src
                   for src in a.archives}
        for future in as_completed(pending):
            src = pending[future]
            try:
                report = future.result()
            except Exception as exc:
                failures[src.name] = str(exc)
                print(src.name, 'FAILED', flush=True)
                continue
            total['archives'] += 1
            total['accepted_members'] += report['accepted_members']
            for item in report['members']:
                if item['status'] == 'candidate':
                    total['graphics_removed'] += item['graphics_before']-item['graphics_after']
                    total['member_bytes_removed'] += item['stored_before']-item['stored_after']
            print(src.name, report['accepted_members'], 'accepted', flush=True)
    total['failures'] = failures
    with (a.output_dir / 'summary.json').open('x') as f:
        json.dump({'profile': a.profile, 'write': a.write, **total}, f, indent=2)
    print(json.dumps(total, indent=2))
    if failures:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
