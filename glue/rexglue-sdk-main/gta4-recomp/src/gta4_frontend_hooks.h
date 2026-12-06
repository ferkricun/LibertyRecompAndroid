#pragma once

#include <cstdint>
#include <filesystem>

#include "gta4_frontend_menu_policy.h"

struct PPCContext;

namespace gta4::frontend_menu {

void SetConfigPath(std::filesystem::path path);
void DrawSliders(PPCContext& ctx, uint8_t* base);
bool SwitchPauseTab(PPCContext& parent, uint8_t* base, policy::PauseTabDirection direction,
                    uint32_t* previous_screen = nullptr, uint32_t* target_screen = nullptr);
// Select a specific retail tab only if the source screen is still current.
bool SwitchPauseTabTo(PPCContext& parent, uint8_t* base, uint32_t expected_screen,
                      uint32_t target_screen);

}  // namespace gta4::frontend_menu
