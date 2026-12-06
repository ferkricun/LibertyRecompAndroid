#include "input/context_touch_overlay.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <vector>
#include <rex/input/absolute_pointer.h>
#include <rex/logging.h>
#include <rex/ui/image_decode.h>

#include "gta4_touch_coordinator.h"
#include "gta4_native_frontend_input.h"
#include "gta4_touch_policy.h"
#include "input/context_touch_context.h"
#include "input/context_touch_settings.h"
#include "input/gamepad_touch_overlay.h"

namespace gta4::input {

ContextTouchOverlay::ContextTouchOverlay(rex::ui::ImGuiDrawer* drawer,
                                         rex::ui::ImmediateDrawer* immediate,
                                         std::filesystem::path icon_directory,
                                         rex::ui::Window* window)
    : ImGuiDialog(drawer), immediate_(immediate), icon_directory_(std::move(icon_directory)) {
  if (window) editor_mouse_ = std::make_unique<ContextTouchEditorMouse>(window);
}

void ContextTouchOverlay::SetIconResolver(ContextTouchIconResolver resolver, void* context) noexcept {
  icon_resolver_ = resolver;
  icon_context_ = context;
}

bool ContextTouchOverlay::ResolveIcon(void* context, std::string_view id, ContextTouchIcon* icon) {
  auto& self = *static_cast<ContextTouchOverlay*>(context);
  if (!icon || !self.immediate_ || self.icon_directory_.empty() || id.empty() ||
      !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; })) return false;
  const std::string key(id);
  auto found = self.icons_.find(key);
  if (found == self.icons_.end()) {
    if (self.icons_.size() >= 256) return false;
    // Share a bounded upload retry cooldown on the render thread. Missing or
    // invalid files are still negatively cached below.
    static thread_local std::chrono::steady_clock::time_point upload_retry_after{};
    if (std::chrono::steady_clock::now() < upload_retry_after) return false;
    std::unique_ptr<rex::ui::ImmediateTexture> texture;
    std::ifstream file(self.icon_directory_ / (key + ".png"), std::ios::binary | std::ios::ate);
    if (file) {
      const auto length = file.tellg();
      if (length > 0 && length <= 4194304) {
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        file.seekg(0);
        if (file.read(reinterpret_cast<char*>(bytes.data()), length)) {
          int width = 0, height = 0;
          const auto rgba = rex::ui::DecodeImageRGBA(bytes.data(), bytes.size(), width, height, 1024, 1024);
          if (!rgba.empty() && width > 0 && height > 0 &&
              rgba.size() <= 33554432 - self.decoded_icon_bytes_) {
            texture = self.immediate_->CreateTexture(static_cast<uint32_t>(width),
                static_cast<uint32_t>(height), rex::ui::ImmediateTextureFilter::kLinear, false, rgba.data());
            if (texture) {
              self.decoded_icon_bytes_ += rgba.size();
            } else {
              upload_retry_after = std::chrono::steady_clock::now() + std::chrono::seconds(2);
              REXLOG_WARN("touch-icons: texture upload failed for {}; retry deferred", key);
              return false;
            }
          }
        }
      }
    }
    if (texture) REXLOG_INFO("touch-icons: loaded {}", key);
    else REXLOG_WARN("touch-icons: unavailable {}", (self.icon_directory_ / (key + ".png")).string());
    found = self.icons_.emplace(key, std::move(texture)).first;
  }
  if (!found->second) return false;
  icon->texture = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(found->second.get()));
  icon->aspect = float(found->second->width) / float(found->second->height);
  return true;
}

void ContextTouchOverlay::OnDraw(ImGuiIO& io) {
  (void)FlushContextTouchSettings();
  if (GamepadTouchLayoutSelected()) {
    repaint_needed_ = UpdateAndDrawGamepadTouchOverlay(
        ImGui::GetForegroundDrawList(), ImGui::GetFont(), ImGui::GetFontSize(), io.DisplaySize.x,
        io.DisplaySize.y);
    return;
  }
  const auto snapshot = GetContextTouchDrawableOverlaySnapshot();
  // Native menu navigation is drawn independently of the gameplay overlay.
  const auto draw_navigation = [&]() {
    rex::input::TouchPresentationState presentation;
    const auto scene = GetTouchContextSnapshot();
    if (!scene.valid || !scene.input_user_known || scene.loading || scene.cutscene ||
        (!scene.frontend && !scene.map) || GTA4_TouchTitleInputOwned() ||
        !rex::input::TouchPointerInputActive() || !rex::input::TouchControlsActive() ||
        ContextTouchEditorCapturesInput() ||
        !rex::input::GetTouchPresentationState(&presentation) ||
        !presentation.valid || !presentation.focused ||
        presentation.output_width <= 0 || presentation.output_height <= 0 ||
        presentation.physical_surface_width <= 0 || presentation.physical_surface_height <= 0)
      return false;
    const float sx = io.DisplaySize.x / presentation.physical_surface_width;
    const float sy = io.DisplaySize.y / presentation.physical_surface_height;
    const float w = presentation.physical_output_width * sx;
    const float h = presentation.physical_output_height * sy;
    const float x = presentation.physical_output_x * sx;
    const float y = presentation.physical_output_y * sy;
    if (!(w > 0 && h > 0)) return false;
    const uint32_t pause_screen = GTA4_TouchPauseScreen();
    if (scene.map && pause_screen != gta4::frontend_menu::policy::kPauseTabScreens.front())
      return false;
    auto* draw = ImGui::GetForegroundDrawList();
    auto draw_cell = [&](gta4::touch::Rect b, const char* label, bool selected, bool action) {
      if (!b.valid()) return;
      const ImVec2 lo(x + b.left * w, y + b.top * h);
      const ImVec2 hi(x + b.right * w, y + b.bottom * h);
      if (selected || action) {
        draw->AddRectFilled(lo, hi, selected ? IM_COL32(43, 49, 55, 255)
                                             : IM_COL32(25, 29, 33, 255));
      }
      if (selected) {
        const float underline = std::max(2.0f, (hi.y - lo.y) * 0.045f);
        draw->AddRectFilled(ImVec2(lo.x, hi.y - underline), hi, IM_COL32(239, 176, 45, 255));
      }
      auto* font = ImGui::GetFont();
      float size = std::min(ImGui::GetFontSize() * 1.70f, (hi.y - lo.y) * 0.32f);
      const float available = (hi.x - lo.x) * 0.86f;
      auto extent = font->CalcTextSizeA(size, 10000.0f, 0.0f, label);
      if (extent.x > available && extent.x > 0.0f) {
        size *= available / extent.x;
        extent = font->CalcTextSizeA(size, 10000.0f, 0.0f, label);
      }
      draw->AddText(font, size, ImVec2((lo.x + hi.x - extent.x) * 0.5f,
                                      (lo.y + hi.y - extent.y) * 0.5f),
                    selected ? IM_COL32(239, 176, 45, 255) :
                        action ? IM_COL32_WHITE : IM_COL32(205, 209, 214, 255), label);
    };
    if (pause_screen) {
      draw->AddRectFilled(ImVec2(x, y),
                          ImVec2(x + w, y + gta4::touch::kPauseHeaderHeight * h),
                          IM_COL32(12, 15, 18, 255));
      const auto& screens = gta4::frontend_menu::policy::kPauseTabScreens;
      for (size_t i = 0; i < screens.size(); ++i) {
        draw_cell(gta4::touch::PauseTabBounds(screens[i]),
                  gta4::touch::kPauseTabLabels[i], screens[i] == pause_screen, false);
      }
    }
    using N = gta4::touch::FrontendNavigation;
    draw_cell(gta4::touch::PauseHeaderActionBounds(N::kMarker, pause_screen), "PIN", false, true);
    draw_cell(gta4::touch::PauseHeaderActionBounds(N::kResume, pause_screen), "RESUME", false, true);
    return true;
  };
  const bool navigation_visible = draw_navigation();
  repaint_needed_ = navigation_visible ||
      (snapshot.visible && snapshot.layout.mode != ContextTouchMode::kFrontend &&
       snapshot.layout.mode != ContextTouchMode::kMap);
  DrawContextTouchOverlay(ImGui::GetForegroundDrawList(), ImGui::GetFont(), ImGui::GetFontSize(),
                          snapshot, io.DisplaySize.x, io.DisplaySize.y,
                          icon_resolver_ ? icon_resolver_ : ResolveIcon,
                          icon_resolver_ ? icon_context_ : this);
}

}  // namespace gta4::input
