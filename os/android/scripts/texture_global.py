#!/usr/bin/env python3
"""Prepare, deploy and restore one offline XTD optimization set via ADB.

All originals are kept on the PC. No RPF, model geometry, radar or script
archives are rewritten. Deploy is explicit; each replacement is hash checked.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor, as_completed
import json
from pathlib import Path, PurePosixPath
import re
import shlex
import shutil
import subprocess
from texture_asset_inventory import ANDROID_GAME, remote_inventory, PROTECTED as UI
from texture_img_replace import PROTECTED
from texture_batch_reduce import plan_archive, reduce_dictionary, MAX_DECODE
from texture_scene_batch import PROFILES, digest

PACKAGE = 'com.libertyrecomp'
BASE = ANDROID_GAME.split('/LibertyRecomp/game')[0]
LEGACY = {
    'xbox360/models/cdimages/vehicles.img': BASE+'/vehicles-original.img',
    'xbox360/data/maps/jersey/nj_01.img': BASE+'/nj_01-original.img',
}


def safe(path):
    p = PurePosixPath(path)
    if p.is_absolute() or '..' in p.parts or not p.parts or str(p)!=path:
        raise ValueError('unsafe path: '+path)
    return p


def eligible(path):
    p = safe(path)
    if PROTECTED.search(p.name) or UI.search(p.name):
        return False
    if p.suffix.lower()=='.img':
        return (path.startswith('xbox360/data/maps/') or
                path.startswith('xbox360/models/cdimages/') or
                path in ('xbox360/anim/cuts.img','xbox360/anim/cutsprops.img',
                         'xbox360/data/cdimages/gtxd.img'))
    return p.suffix.lower()=='.xtd' and path.startswith('xbox360/models/cdimages/')


def adb(prefix,*args):
    return subprocess.run([*prefix,*args],check=True,stdout=subprocess.PIPE).stdout


def shell(prefix,cmd):
    return adb(prefix,'shell','-T',cmd)


def remote_hash(prefix,path):
    result=shell(prefix,'sha256sum '+shlex.quote(path)).decode().split()
    if not result or not re.fullmatch('[0-9a-f]{64}',result[0]):
        raise ValueError('invalid device hash: '+path)
    return result[0]


def pull(prefix,remote,local):
    local.parent.mkdir(parents=True,exist_ok=True)
    adb(prefix,'pull',remote,str(local))
    h=digest(local)
    if remote_hash(prefix,remote)!=h:
        raise ValueError('pull verification failed: '+remote)
    return h


def process_one(root,path,key,profile):
    source=root/'original'/path
    dest=root/'optimized'/path
    dest.parent.mkdir(parents=True,exist_ok=True)
    side,drops=PROFILES[profile]
    if source.suffix.lower()=='.img':
        try:
            report=plan_archive(source,key,side,drops,4096,256*1048576,dest)
        except ValueError as exc:
            # Unsupported archive or rejected publication: keep it unchanged.
            if dest.exists():
                raise RuntimeError('rejected archive unexpectedly published') from exc
            return {'path':path,'status':'unsupported_archive','reason':str(exc),'members':[]}
        members=report['members']
    else:
        if source.stat().st_size>MAX_DECODE:
            return {'path':path,'status':'unsupported_size','members':[]}
        raw=source.read_bytes()
        try:
            changed,info=reduce_dictionary(raw,len(raw),side,drops)
        except ValueError as exc:
            return {'path':path,'status':'unsupported','reason':str(exc),'members':[]}
        members=[info]
        if changed is not None:
            with dest.open('xb') as f: f.write(changed)
        report={'members':members}
    return {'path':path,'status':'optimized' if dest.is_file() else 'unchanged',**report}


def write_json(path,data):
    with path.open('x') as f:
        json.dump(data,f,indent=2)
        f.write('\n')


def prepare(prefix,root,profile,jobs):
    root.mkdir(parents=True,exist_ok=False)
    shell(prefix,'am force-stop '+PACKAGE)
    # Avoid double reduction of prior manual pilots. Use their retained original
    # as the source, and record the live hash separately.
    keyfile=root/'aes_key.bin'
    pull(prefix,ANDROID_GAME+'/aes_key.bin',keyfile)
    key=keyfile.read_bytes()
    if len(key)!=32: raise ValueError('invalid local key')
    candidates=sorted((path,size) for path,size in remote_inventory(prefix,ANDROID_GAME) if eligible(path))
    required=2*sum(size for _,size in candidates)+1024**3
    if shutil.disk_usage(root).free < required:
        raise ValueError('not enough PC disk space for original and optimized copies')
    records={}
    for path,size in candidates:
        live=ANDROID_GAME+'/'+path
        original=live
        legacy=LEGACY.get(path)
        if legacy and shell(prefix,'if test -f '+shlex.quote(legacy)+'; then echo yes; fi').strip()==b'yes':
            original=legacy
        h=pull(prefix,original,root/'original'/path)
        records[path]={'path':path,'original_sha256':h,'live_sha256':remote_hash(prefix,live),
                       'original_bytes':(root/'original'/path).stat().st_size}
        print('pulled',path,flush=True)
    failures={}
    skipped={}
    totals={'files_examined':len(records),'files_optimized':0,'resources_optimized':0,
            'graphics_removed':0,'stored_removed':0,'textures_reductions':0}
    reportdir=root/'reports'
    reportdir.mkdir()
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        pending={pool.submit(process_one,root,path,key,profile):path for path in records}
        for future in as_completed(pending):
            path=pending[future]
            try:
                r=future.result()
            except Exception as exc:
                failures[path]=str(exc)
                continue
            report=reportdir/(path+'.json')
            report.parent.mkdir(parents=True,exist_ok=True)
            write_json(report,r)
            if r['status'].startswith('unsupported'):
                skipped[path]=r.get('reason',r['status'])
            dst=root/'optimized'/path
            record=records[path]
            if dst.is_file():
                record['optimized_sha256']=digest(dst)
                totals['files_optimized']+=1
                for m in r['members']:
                    if m['status']=='candidate':
                        totals['resources_optimized']+=1
                        totals['graphics_removed']+=m['graphics_before']-m['graphics_after']
                        totals['stored_removed']+=m['stored_before']-m['stored_after']
                        totals['textures_reductions']+=len(m['reductions'])
            elif record['live_sha256']!=record['original_sha256']:
                # A previous pilot must be restored even if no new candidate fits.
                record['optimized_sha256']=record['original_sha256']
            print(r['status'],path,flush=True)
    changes=[r for r in records.values() if 'optimized_sha256' in r]
    summary={'profile':profile,**totals,'unsupported_files':skipped,'failures':failures}
    write_json(root/'summary.json',summary)
    write_json(root/'manifest.json',{'schema':1,'changes':changes,'failures':failures})
    print(json.dumps(summary,indent=2))
    if failures: raise SystemExit('unexpected failures; deploy is blocked')


def install_one(prefix,root,record,restore):
    path=record['path']
    if not eligible(path): raise ValueError('unexpected manifest path')
    target=ANDROID_GAME+'/'+path
    orig=record['original_sha256']
    opt=record['optimized_sha256']
    desired=orig if restore else opt
    original=root/'original'/path
    local=original if restore or opt==orig else root/'optimized'/path
    if digest(original)!=orig or digest(local)!=desired:
        raise ValueError('local backup or output hash mismatch: '+path)
    current=remote_hash(prefix,target)
    if current==desired: return
    if current not in {orig,opt,record['live_sha256']}:
        raise ValueError('unknown device version: '+path)
    stage=target+'.liberty-texture-stage'
    q=shlex.quote
    # A stale staging file is not a game resource; refuse rather than overwrite.
    shell(prefix,'test ! -e '+q(stage))
    try:
        adb(prefix,'push',str(local),stage)
        if remote_hash(prefix,stage)!=desired or remote_hash(prefix,target)!=current:
            raise ValueError('staged or live hash mismatch: '+path)
        shell(prefix,'mv '+q(stage)+' '+q(target))
        if remote_hash(prefix,target)!=desired:
            raise ValueError('installed hash mismatch: '+path)
    finally:
        shell(prefix,'rm -f '+q(stage))
    print('restored' if restore else 'installed',path,flush=True)


def apply(prefix,root,restore):
    manifest=json.loads((root/'manifest.json').read_text())
    if manifest['schema']!=1 or (manifest['failures'] and not restore):
        raise ValueError('invalid or incomplete manifest')
    records=manifest['changes']
    shell(prefix,'am force-stop '+PACKAGE)
    # Verify all local backups and live versions before changing any file.
    for r in records:
        path=r['path']
        if not eligible(path): raise ValueError('unsafe manifest path')
        orig,opt=r['original_sha256'],r['optimized_sha256']
        if digest(root/'original'/path)!=orig: raise ValueError('bad backup: '+path)
        if not restore and opt!=orig and digest(root/'optimized'/path)!=opt:
            raise ValueError('bad output: '+path)
        if remote_hash(prefix,ANDROID_GAME+'/'+path) not in {orig,opt,r['live_sha256']}:
            raise ValueError('unknown live file: '+path)
    for r in records:
        install_one(prefix,root,r,restore)
    print('restore complete' if restore else 'deploy complete')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('action',choices=('prepare','deploy','restore'))
    p.add_argument('--work-dir',type=Path,required=True)
    p.add_argument('--profile',choices=PROFILES,default='aggressive')
    p.add_argument('--jobs',type=int,default=2)
    p.add_argument('--serial')
    a=p.parse_args()
    if not 1<=a.jobs<=4: p.error('jobs must be 1-4')
    prefix=['adb']+(['-s',a.serial] if a.serial else [])
    root=a.work_dir.resolve()
    if a.action=='prepare': prepare(prefix,root,a.profile,a.jobs)
    else: apply(prefix,root,a.action=='restore')


if __name__=='__main__': main()
