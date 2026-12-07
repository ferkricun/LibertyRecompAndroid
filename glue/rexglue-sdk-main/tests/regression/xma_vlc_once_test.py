#!/usr/bin/env python3
"""Test the actual build-copy transformation with a concurrent stub codec."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

TRANSFORM = Path(__file__).resolve().parents[2] / 'thirdparty/ffmpeg-overlay/prepare_xma_vlc.cmake'
# Allow running an isolated copy of this test outside the full SDK tree.
TRANSFORM = Path(os.environ.get('XMA_VLC_TRANSFORM', TRANSFORM))
BLOCK = '''    INIT_VLC_STATIC(&sf_vlc, SCALEVLCBITS, HUFF_SCALE_SIZE,
                    scale_huffbits, 1, 1,
                    scale_huffcodes, 2, 2, 616);

    INIT_VLC_STATIC(&sf_rl_vlc, VLCBITS, HUFF_SCALE_RL_SIZE,
                    scale_rl_huffbits, 1, 1,
                    scale_rl_huffcodes, 4, 4, 1406);

    INIT_VLC_STATIC(&coef_vlc[0], VLCBITS, HUFF_COEF0_SIZE,
                    coef0_huffbits, 1, 1,
                    coef0_huffcodes, 4, 4, 2108);

    INIT_VLC_STATIC(&coef_vlc[1], VLCBITS, HUFF_COEF1_SIZE,
                    coef1_huffbits, 1, 1,
                    coef1_huffcodes, 4, 4, 3912);

    INIT_VLC_STATIC(&vec4_vlc, VLCBITS, HUFF_VEC4_SIZE,
                    vec4_huffbits, 1, 1,
                    vec4_huffcodes, 2, 2, 604);

    INIT_VLC_STATIC(&vec2_vlc, VLCBITS, HUFF_VEC2_SIZE,
                    vec2_huffbits, 1, 1,
                    vec2_huffcodes, 2, 2, 562);

    INIT_VLC_STATIC(&vec1_vlc, VLCBITS, HUFF_VEC1_SIZE,
                    vec1_huffbits, 1, 1,
                    vec1_huffcodes, 2, 2, 562);'''
FIXTURE = '''#include <inttypes.h>
#include <assert.h>
#include <stdatomic.h>
#include <stddef.h>
#define av_cold
static int sf_vlc, sf_rl_vlc, coef_vlc[2], vec4_vlc, vec2_vlc, vec1_vlc;
static atomic_int builds;
#define INIT_VLC_STATIC(vlc,bits,a,b,c,d,e,f,g,size) do { *(vlc) = size; atomic_fetch_add(&builds,1); } while (0)
typedef struct { int marker; } WMAProDecodeCtx;
typedef struct { int marker; } AVCodecContext;
static av_cold int decode_init(WMAProDecodeCtx *s, AVCodecContext *avctx, int num_stream)
{
''' + BLOCK + '''
    s->marker = avctx->marker + num_stream;
    return 0;
}
'''
HARNESS = '''
static void *worker(void *unused) {
    (void)unused;
    for (int i=0; i<10000; ++i) {
        WMAProDecodeCtx s = {0}; AVCodecContext a = {i};
        assert(decode_init(&s,&a,1) == 0 && s.marker == i+1);
        assert(sf_vlc==616 && sf_rl_vlc==1406 && coef_vlc[0]==2108 && coef_vlc[1]==3912);
        assert(vec4_vlc==604 && vec2_vlc==562 && vec1_vlc==562);
    }
    return NULL;
}
int main(void) {
    pthread_t threads[8];
    for (int i=0;i<8;++i) assert(!pthread_create(&threads[i],NULL,worker,NULL));
    for (int i=0;i<8;++i) assert(!pthread_join(threads[i],NULL));
    assert(atomic_load(&builds)==7);
    return 0;
}
'''


def blob(data):
    return hashlib.sha1(f'blob {len(data)}\0'.encode() + data).hexdigest()


def run(root, original, source, expected, changed):
    orig, inp, out = (root / n for n in ('original.c', 'input.c', 'output.c'))
    orig.write_text(original)
    inp.write_text(source)
    driver = root / 'driver.cmake'
    driver.write_text(f'''include("{TRANSFORM}")
liberty_prepare_xma_vlc_source("{orig}" "{inp}" "{out}" "{expected}" selected)
file(WRITE "{root / 'selected'}" "${{selected}}")
''')
    subprocess.run(['cmake', '-P', str(driver)], check=True)
    assert (root/'selected').read_text() == str(out if changed else inp)
    assert orig.read_text() == original and inp.read_text() == source
    return out, driver


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        expected = blob(FIXTURE.encode())
        out, driver = run(root, FIXTURE, FIXTURE+'\n/* independent MDCT transform */\n', expected, True)
        text = out.read_text()
        assert text.count(BLOCK)==1 and text.index(BLOCK)<text.index('static av_cold int decode_init')
        assert 'independent MDCT transform' in text
        before = out.stat().st_mtime_ns
        subprocess.run(['cmake','-P',str(driver)],check=True)
        assert out.stat().st_mtime_ns == before
        test = root/'test.c'
        test.write_text(text+HARNESS)
        subprocess.run([os.environ.get('CC','cc'),'-std=c11','-O2','-pthread','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(test),'-o',str(root/'test')],check=True)
        subprocess.run([str(root/'test')],check=True)
        run(root,FIXTURE+'\n/* drift */',FIXTURE,expected,False)
        run(root,FIXTURE,FIXTURE.replace('INIT_VLC_STATIC(&sf_vlc','OTHER(&sf_vlc'),expected,False)
        run(root,FIXTURE,FIXTURE+'\n'+BLOCK,expected,False)
        run(root,FIXTURE,FIXTURE.replace('INIT_VLC_STATIC(&vec2_vlc','OTHER(&vec2_vlc'),expected,False)
    print('80,000 concurrent initializations, exactly seven table builds; guard and idempotence passed')


if __name__ == '__main__':
    main()
