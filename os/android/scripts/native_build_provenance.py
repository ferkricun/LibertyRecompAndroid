"""Build configuration evidence, not a claim about runtime state."""
import hashlib
from pathlib import Path
import re


def sha256_file(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def read_native_cache(path):
    values = {}
    for line in Path(path).read_text(encoding='utf-8').splitlines():
        match = re.fullmatch(r'(LIBERTY_ANDROID_[A-Z0-9_]+|CMAKE_BUILD_TYPE|ANDROID_ABI|ANDROID_PLATFORM):([^=]+)=(.*)', line)
        if match:
            name, kind, value = match.groups()
            if name == 'LIBERTY_ANDROID_PGO':
                if not value:
                    values[name] = {'mode': 'off'}
                elif value == 'generate':
                    values[name] = {'mode': 'generate'}
                else:
                    values[name] = {'mode': 'use', 'sha256': sha256_file(value)}
            elif kind == 'BOOL' or name in {'CMAKE_BUILD_TYPE', 'ANDROID_ABI', 'ANDROID_PLATFORM'}:
                values[name] = value
    return values


def parse_installed_apk_paths(output):
    paths = [line[len('package:'):] for line in output.splitlines() if line.startswith('package:')]
    if len(paths) != 1 or not paths[0].startswith('/') or not paths[0].endswith('.apk'):
        return None
    return paths[0]


def parse_apk_sha256(output):
    match = re.fullmatch(r'([0-9a-fA-F]{64})(?:[ \t]+[^\r\n]+)?\s*', output)
    return match.group(1).lower() if match else None


def match_apk_record(record, installed_sha):
    if not isinstance(record, dict) or record.get('schema') != 1 or not installed_sha:
        return None
    if record.get('apk_sha256') != installed_sha:
        return None
    build = record.get('native_build')
    return build if isinstance(build, dict) else None
