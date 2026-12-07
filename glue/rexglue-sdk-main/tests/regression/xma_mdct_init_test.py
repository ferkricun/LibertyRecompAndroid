#!/usr/bin/env python3
"""Exercise the real CMake transform and the exact upstream MDCT init loop.

This is an isolated call-selection regression, not FFmpeg decoding.
Run: python3 glue/rexglue-sdk-main/tests/regression/xma_mdct_init_test.py
"""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
TRANSFORM = ROOT / "thirdparty/ffmpeg-overlay/prepare_xma_mdct.cmake"
ANCHOR = """    /** init MDCT, FIXME: only init needed sizes */
    for (i = 0; i < WMAPRO_BLOCK_SIZES; i++)
        ff_mdct_init(&s->mdct_ctx[i], WMAPRO_BLOCK_MIN_BITS+1+i, 1,
                     1.0 / (1 << (WMAPRO_BLOCK_MIN_BITS + i - 1))
                     / (1ll << (s->bits_per_sample - 1)));"""
FIXTURE = """#include <assert.h>
#include <stdint.h>
#include <string.h>
#define WMAPRO_BLOCK_MIN_BITS 6
#define WMAPRO_BLOCK_SIZES 8
#define AV_CODEC_ID_XMAFRAMES 1
typedef struct { int nbits, inverse; double scale; } Slot;
typedef struct { int codec_id; } Codec;
typedef struct { int samples_per_frame, min_samples_per_subframe, bits_per_sample; Slot mdct_ctx[8]; } State;
static void ff_mdct_init(Slot *s, int nbits, int inverse, double scale) {
    assert(!s->nbits); s->nbits = nbits; s->inverse = inverse; s->scale = scale;
}
void init(Codec *avctx, State *s) { int i;\n""" + ANCHOR + "\n}\n"
HARNESS = """
int main(void) {
    const int lengths[] = {64, 128, 256, 512, 1024, 8192};
    for (int codec = 0; codec < 4; ++codec)
    for (unsigned max = 0; max < sizeof(lengths)/sizeof(lengths[0]); ++max)
    for (unsigned min = 0; min <= max; ++min)
    for (int depth = 1; depth <= 32; ++depth) {
        Codec c = {codec};
        State s = {lengths[max], lengths[min], depth, {{0}}};
        init(&c, &s);
        const int restricted = codec == AV_CODEC_ID_XMAFRAMES && lengths[max] == 512 && lengths[min] == 128;
        for (int i = 0; i < 8; ++i) {
            const int used = !restricted || (i >= 1 && i <= 3);
            if (used) {
                assert(s.mdct_ctx[i].nbits == 7+i);
                assert(s.mdct_ctx[i].inverse == 1);
                assert(s.mdct_ctx[i].scale == 1.0 / (1 << (5+i)) / (1ll << (depth-1)));
            } else assert(s.mdct_ctx[i].nbits == 0 && s.mdct_ctx[i].scale == 0);
        }
    }
    return 0;
}
"""


def blob(data):
    return hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest()


def transform(root, text, expected, should_change):
    source = root / "original.c"
    output = root / "generated" / "wmaprodec.c"
    source.write_text(text)
    driver = root / "driver.cmake"
    driver.write_text(f'''include("{TRANSFORM.as_posix()}")
liberty_prepare_xma_mdct_source("{source.as_posix()}" "{output.as_posix()}" "{expected}" selected)
file(WRITE "{(root / 'selected').as_posix()}" "${{selected}}")
''')
    subprocess.run(["cmake", "-P", str(driver)], check=True)
    assert (root / "selected").read_text() == str(output if should_change else source)
    assert source.read_text() == text
    return output, driver


def main():
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        output, driver = transform(root, FIXTURE, blob(FIXTURE.encode()), True)
        before = output.stat().st_mtime_ns
        subprocess.run(["cmake", "-P", str(driver)], check=True)
        assert output.stat().st_mtime_ns == before
        test = root / "test.c"
        test.write_text(output.read_text() + HARNESS)
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=undefined", "-fno-sanitize-recover=all", str(test), "-o", str(root / "test")], check=True)
        subprocess.run([str(root / "test")], check=True)
        transform(root, FIXTURE + "\n/* drift */\n", blob(FIXTURE.encode()), False)
        changed = FIXTURE.replace("FIXME: only init needed sizes", "changed")
        transform(root, changed, blob(changed.encode()), False)
        duplicate = FIXTURE + "\n" + ANCHOR
        transform(root, duplicate, blob(duplicate.encode()), False)
    print("XMA MDCT call selection, exact scales, source guard and idempotence passed")


if __name__ == "__main__":
    main()
