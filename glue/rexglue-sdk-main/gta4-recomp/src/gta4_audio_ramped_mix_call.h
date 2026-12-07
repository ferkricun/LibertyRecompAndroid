#pragma once
#include <cstdint>

struct PPCContext;
namespace gta4::audio {
// On failure no context, guest memory or saved register has been changed.
// Reviewed callers keep r31, CR6 and XER in locals, so only r31's value is
// needed from the nonvolatile register bank. The ordinary hook requests CR6.
bool TryNativeRampedMix(PPCContext& ctx, uint8_t* base, uint64_t& saved_r31,
                        bool write_cr6);
}  // namespace gta4::audio
