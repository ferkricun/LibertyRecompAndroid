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
    constexpr ImU32 amber = IM_COL32(238, 176, 50, 255);
    auto* font = ImGui::GetFont();
    // One continuous black header covers the retail glyphs. The active
    // section has a restrained underline, rather than a large gray block.
    const float header_bottom = y + gta4::touch::kPauseHeaderHeight * h;
    const float text_y = y + gta4::touch::kPauseHeaderHeight * h * 0.51f;
    const auto draw_cell = [&](gta4::touch::Rect b, const char* label,
                               bool selected, bool action) {
      if (!b.valid()) return;
      const float left = x + b.left*w, right = x + b.right*w;
      const float width = right-left;
      float size = std::min(ImGui::GetFontSize()*1.85f, h*0.052f);
      const float available = width*0.82f;
      auto extent = font->CalcTextSizeA(size, 10000.0f, 0.0f, label);
      if (extent.x > available && extent.x > 0) {
        size *= available/extent.x;
        extent = font->CalcTextSizeA(size, 10000.0f, 0.0f, label);
      }
      const float center_x = (left+right)*0.5f;
      const float center_y = pause_screen ? text_y : (y+header_bottom)*0.5f;
      if (action) {
        const float pad_x = width*0.07f, pad_y = size*0.43f;
        const ImVec2 lo(left+pad_x, center_y-size*0.5f-pad_y);
        const ImVec2 hi(right-pad_x, center_y+size*0.5f+pad_y);
        draw->AddRectFilled(lo, hi, IM_COL32(26, 27, 28, 255), 5.0f);
        draw->AddRect(lo, hi, IM_COL32(100, 96, 88, 255), 5.0f);
      }
      draw->AddText(font,size,ImVec2(center_x-extent.x*0.5f,center_y-extent.y*0.5f),
                    selected ? amber : IM_COL32(224,224,220,255),label);
      if (selected) {
        const float half = std::min(width*0.36f, extent.x*0.5f+width*0.08f);
        const float line_y = center_y + size*0.83f;
        draw->AddRectFilled(ImVec2(center_x-half,line_y),
                            ImVec2(center_x+half,line_y+std::max(2.0f,h*0.004f)),amber);
      }
    };
    if (pause_screen) {
      draw->AddRectFilled(ImVec2(x,y),ImVec2(x+w,header_bottom),IM_COL32(5,5,5,255));
      draw->AddLine(ImVec2(x,header_bottom-1),ImVec2(x+w,header_bottom-1),
                    IM_COL32(65,65,63,255),1.0f);
      const auto& screens = gta4::frontend_menu::policy::kPauseTabScreens;
      for (size_t i=0;i<screens.size();++i) {
        draw_cell(gta4::touch::PauseTabBounds(screens[i]),
                  gta4::touch::kPauseTabLabels[i],screens[i]==pause_screen,false);
      }
      if (scene.map) {
        // Replace only the old controller prompts on the right; retain the
        // native date/time/money on the left and the map itself.
        draw->AddRectFilled(ImVec2(x+w*0.42f,y+h*0.825f),
                            ImVec2(x+w,y+h),IM_COL32(0,0,0,255));
        const char* hint="Tap: waypoint   |   Hold: clear   |   Pinch: zoom";
        float size=std::min(ImGui::GetFontSize()*1.25f,h*0.031f);
        auto extent=font->CalcTextSizeA(size,10000.0f,0.0f,hint);
        if (extent.x>w*0.54f && extent.x>0) {
          size*=w*0.54f/extent.x;
          extent=font->CalcTextSizeA(size,10000.0f,0.0f,hint);
        }
        draw->AddText(font,size,ImVec2(x+w*0.975f-extent.x,y+h*0.9f-extent.y*0.5f),
                      IM_COL32(169,169,165,255),hint);
      }
    }
    using N = gta4::touch::FrontendNavigation;
    draw_cell(gta4::touch::PauseHeaderActionBounds(N::kResume,pause_screen),"Resume",false,true);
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
