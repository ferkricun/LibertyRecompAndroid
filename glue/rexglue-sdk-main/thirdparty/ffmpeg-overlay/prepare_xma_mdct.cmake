# Build-copy transform for the audited XMAFRAMES codec. On drift, retain upstream.
function(liberty_prepare_xma_mdct_source source output expected_blob result)
    set(${result} "${source}" PARENT_SCOPE)
    execute_process(COMMAND git hash-object --no-filters "${source}"
        RESULT_VARIABLE _hash_status OUTPUT_VARIABLE _blob
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT "${_hash_status}" STREQUAL "0" OR NOT "${_blob}" STREQUAL "${expected_blob}")
        message(WARNING "Android XMA: decoder source not recognized; using upstream")
        return()
    endif()
    file(READ "${source}" _text)
    set(_old [=[    /** init MDCT, FIXME: only init needed sizes */
    for (i = 0; i < WMAPRO_BLOCK_SIZES; i++)
        ff_mdct_init(&s->mdct_ctx[i], WMAPRO_BLOCK_MIN_BITS+1+i, 1,
                     1.0 / (1 << (WMAPRO_BLOCK_MIN_BITS + i - 1))
                     / (1ll << (s->bits_per_sample - 1)));]=])
    set(_new [=[    /** init MDCT only for reachable raw-XMA block sizes */
    for (i = 0; i < WMAPRO_BLOCK_SIZES; i++) {
        /* XMAFRAMES: 512 samples, at most four subframes, each a power of two.
         * Leave unused zero-initialized contexts for the normal cleanup path.
         * All other codecs and unexpected formats keep the full initialization. */
        if (avctx->codec_id == AV_CODEC_ID_XMAFRAMES &&
            s->samples_per_frame == 512 && s->min_samples_per_subframe == 128 &&
            ((1 << (WMAPRO_BLOCK_MIN_BITS + i)) < s->min_samples_per_subframe ||
             (1 << (WMAPRO_BLOCK_MIN_BITS + i)) > s->samples_per_frame))
            continue;
        ff_mdct_init(&s->mdct_ctx[i], WMAPRO_BLOCK_MIN_BITS+1+i, 1,
                     1.0 / (1 << (WMAPRO_BLOCK_MIN_BITS + i - 1))
                     / (1ll << (s->bits_per_sample - 1)));
    }]=])
    string(FIND "${_text}" "${_old}" _first)
    string(FIND "${_text}" "${_old}" _last REVERSE)
    if(_first EQUAL -1 OR NOT _first EQUAL _last)
        message(WARNING "Android XMA: MDCT init anchor changed; using upstream")
        return()
    endif()
    string(REPLACE "${_old}" "${_new}" _text "${_text}")
    set(_write TRUE)
    if(EXISTS "${output}")
        file(READ "${output}" _previous)
        if(_previous STREQUAL _text)
            set(_write FALSE)
        endif()
    endif()
    if(_write)
        get_filename_component(_dir "${output}" DIRECTORY)
        file(MAKE_DIRECTORY "${_dir}")
        file(WRITE "${output}" "${_text}")
    endif()
    set(${result} "${output}" PARENT_SCOPE)
    message(STATUS "Android XMA: raw-frame MDCT initialization restricted to reachable block sizes")
endfunction()
