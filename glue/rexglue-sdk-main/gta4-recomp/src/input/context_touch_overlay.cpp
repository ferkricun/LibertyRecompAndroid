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

uint32_t GTA4_TouchMapStickVisual() noexcept;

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
    auto* draw = ImGui::GetForegroundDrawList();
    if (scene.map) {
      const ImVec2 center(x + 0.12f * w, y + 0.78f * h);
      const float radius = 0.11f * h;
      draw->AddCircleFilled(center, radius, IM_COL32(15, 18, 22, 150), 48);
      draw->AddCircle(center, radius, IM_COL32(255, 255, 255, 190), 48, 2.0f);
      const uint32_t stick = GTA4_TouchMapStickVisual();
      ImVec2 thumb = center;
      if (stick & (1u << 20)) {
        thumb.x += radius * 0.58f * (int((stick >> 10) & 1023u) - 255) / 255.0f;
        thumb.y += radius * 0.58f * (int(stick & 1023u) - 255) / 255.0f;
      }
      draw->AddCircleFilled(thumb, radius * 0.42f, IM_COL32(255, 255, 255, 120), 32);
    }
    const uint32_t pause_screen = GTA4_TouchPauseScreen();
    if (pause_screen) {
      constexpr std::array<const char*, 7> labels{
          "MAP", "BRIEF", "STATS", "CONTROLS", "AUDIO", "DISPLAY", "GAME"};
      const auto& screens = gta4::frontend_menu::policy::kPauseTabScreens;
      for (size_t i = 0; i < screens.size(); ++i) {
        const auto b = gta4::touch::PauseTabBounds(screens[i]);
        const ImVec2 lo(x + b.left * w, y + b.top * h);
        const ImVec2 hi(x + b.right * w, y + b.bottom * h);
        const bool selected = screens[i] == pause_screen;
        const float rounding = (hi.y - lo.y) * 0.16f;
        draw->AddRectFilled(lo, hi, selected ? IM_COL32(55, 100, 145, 235)
                                             : IM_COL32(15, 18, 22, 205), rounding);
        draw->AddRect(lo, hi, IM_COL32(255, 255, 255, 190), rounding);
        auto* font = ImGui::GetFont();
        float size = std::min(ImGui::GetFontSize(), (hi.y - lo.y) * 0.42f);
        const auto extent = font->CalcTextSizeA(size, 10000.0f, 0.0f, labels[i]);
        if (extent.x > (hi.x - lo.x) * 0.9f)
          size *= (hi.x - lo.x) * 0.9f / extent.x;
        const auto fitted = font->CalcTextSizeA(size, 10000.0f, 0.0f, labels[i]);
        draw->AddText(font, size, ImVec2((lo.x + hi.x - fitted.x) * 0.5f,
                                        (lo.y + hi.y - fitted.y) * 0.5f),
                      IM_COL32_WHITE, labels[i]);
      }
    }
    using N = gta4::touch::FrontendNavigation;
    for (const auto action : {N::kPrevious, N::kNext, N::kResume, N::kMarker}) {
      if (pause_screen && (action == N::kPrevious || action == N::kNext)) continue;
      if (action == N::kMarker && !scene.map) continue;
      const auto b = gta4::touch::FrontendNavigationBounds(
          action, float(presentation.output_width) / presentation.output_height);
      if (!b.valid()) continue;
      const ImVec2 lo(x + b.left * w, y + b.top * h);
      const ImVec2 hi(x + b.right * w, y + b.bottom * h);
      const float rounding = (hi.y - lo.y) * 0.24f;
      draw->AddRectFilled(lo, hi, IM_COL32(15, 18, 22, 190), rounding);
      draw->AddRect(lo, hi, IM_COL32(255, 255, 255, 190), rounding);
      const char* label = action == N::kPrevious ? "<" : action == N::kNext ? ">" : action == N::kMarker ? "PIN" : "RESUME";
      auto* font = ImGui::GetFont();
      const float size = std::min(ImGui::GetFontSize(), (hi.y - lo.y) * 0.45f);
      const auto extent = font->CalcTextSizeA(size, hi.x - lo.x, 0.0f, label);
      draw->AddText(font, size, ImVec2((lo.x + hi.x - extent.x) * 0.5f,
                                      (lo.y + hi.y - extent.y) * 0.5f),
                    IM_COL32_WHITE, label);
    }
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
