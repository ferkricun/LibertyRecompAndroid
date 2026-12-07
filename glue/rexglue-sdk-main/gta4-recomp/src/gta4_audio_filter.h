#pragma once
#include <cstdint>

struct PPCContext;
namespace gta4::audio {
// False means no guest state was modified; execute the original loop.
bool TryNativeFilterBlock(PPCContext& ctx, uint8_t* base, bool a, bool b);
}
