#pragma once

// Keep desktop behavior unchanged; the Android compact cache reduces the
// snapshot allocation footprint. The inline variant remains available for A/B.
#if defined(__ANDROID__) && !defined(LIBERTY_ANDROID_INLINE_PIPELINE_MEMO)
#include "native_pipeline_lookup_memo_compact.h"
#else
#include "native_pipeline_lookup_memo_inline.h"
#endif
