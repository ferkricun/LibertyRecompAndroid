#pragma once

#include <cstdint>
#include <filesystem>

#include "gta4_frontend_menu_policy.h"

struct PPCContext;

namespace gta4::frontend_menu {

void SetConfigPath(std::filesystem::path path);
void DrawSliders(PPCContext& ctx, uint8_t* base);
// Change directly to a validated retail pause tab, on the guest input thread.
bool SelectPauseTab(PPCContext& parent, uint8_t* base, uint32_t target);
bool SwitchPauseTab(PPCContext& parent, uint8_t* base, policy::PauseTabDirection direction,
                    uint32_t* previous_screen = nullptr, uint32_t* target_screen = nullptr);

}  // namespace gta4::frontend_menu
