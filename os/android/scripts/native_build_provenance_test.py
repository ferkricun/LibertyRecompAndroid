import tempfile
import unittest
from pathlib import Path
from native_build_provenance import (
    match_apk_record, parse_apk_sha256, parse_installed_apk_paths,
    read_native_cache, sha256_file,
)


class ProvenanceTest(unittest.TestCase):
    def test_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            cache = Path(directory) / 'CMakeCache.txt'
            profile = Path(directory) / 'profile with spaces.profdata'
            profile.write_bytes(b'profile')
            cache.write_text(f'// Comment\nLIBERTY_ANDROID_PGO:STRING={profile}\n'
                             'LIBERTY_ANDROID_FAST_LZX_MATCH:BOOL=ON\n'
                             'LIBERTY_ANDROID_DIRECT_VERTEX_WORD_UPLOAD:BOOL=OFF\n'
                             'CMAKE_BUILD_TYPE:STRING=Release\n'
                             'OTHER:STRING=private\n', encoding='utf-8')
            self.assertEqual(read_native_cache(cache), {
                'LIBERTY_ANDROID_PGO': {'mode': 'use', 'sha256': sha256_file(profile)},
                'LIBERTY_ANDROID_FAST_LZX_MATCH': 'ON',
                'LIBERTY_ANDROID_DIRECT_VERTEX_WORD_UPLOAD': 'OFF',
                'CMAKE_BUILD_TYPE': 'Release',
            })
            for value, expected in [('', 'off'), ('generate', 'generate')]:
                cache.write_text(f'LIBERTY_ANDROID_PGO:STRING={value}\n')
                self.assertEqual(read_native_cache(cache)['LIBERTY_ANDROID_PGO'], {'mode': expected})

    def test_installed_identity(self):
        self.assertEqual(parse_installed_apk_paths('package:/data/app/base.apk\n'), '/data/app/base.apk')
        self.assertIsNone(parse_installed_apk_paths('package:/base.apk\npackage:/split.apk\n'))
        self.assertIsNone(parse_installed_apk_paths('UNAVAILABLE: denied'))
        self.assertIsNone(parse_installed_apk_paths('package:relative.apk'))
        self.assertEqual(parse_apk_sha256('A' * 64 + '  /data/app/base.apk\n'), 'a' * 64)
        self.assertIsNone(parse_apk_sha256('UNAVAILABLE: denied'))
        self.assertIsNone(parse_apk_sha256('a' * 63))

    def test_match(self):
        record = {'schema': 1, 'apk_sha256': 'a' * 64, 'native_build': {'options': {}}}
        self.assertEqual(match_apk_record(record, 'a' * 64), {'options': {}})
        self.assertIsNone(match_apk_record(record, 'b' * 64))
        self.assertIsNone(match_apk_record(record, None))
        self.assertIsNone(match_apk_record({'schema': 2}, 'a' * 64))


if __name__ == '__main__':
    unittest.main()
