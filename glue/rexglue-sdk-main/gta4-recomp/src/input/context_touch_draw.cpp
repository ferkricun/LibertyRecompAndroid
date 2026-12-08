#include "input/context_touch_draw.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string_view>

namespace gta4::input {
namespace {

// Original procedural pictograms; no texture assets or per-frame allocations.
bool DrawMobileGlyph(ImDrawList* d, const ContextTouchControl& control, ImVec2 center,
                     float r, ImU32 ink, ImU32 shadow) {
  using A = TouchAction;
  const auto p = [&](float x, float y) { return ImVec2(center.x+x*r, center.y+y*r); };
  const auto line = [&](float x,float y,float u,float v) {
    d->AddLine(p(x,y),p(u,v),shadow,r*.17f);
    d->AddLine(p(x,y),p(u,v),ink,r*.10f);
  };
  const auto ring = [&](float x,float y,float s) {
    d->AddCircle(p(x,y),r*s,shadow,24,r*.17f);
    d->AddCircle(p(x,y),r*s,ink,24,r*.10f);
  };
  const auto rect = [&](float x,float y,float u,float v) {
    d->AddRect(p(x,y),p(u,v),shadow,r*.06f,0,r*.17f);
    d->AddRect(p(x,y),p(u,v),ink,r*.06f,0,r*.10f);
  };
  const std::string_view label(control.label.data());
  switch(control.action) {
    case A::kRunSprint:
      if (label=="BLOCK") return false;
      d->AddCircleFilled(p(.23f,-.47f),r*.15f,ink,24);
      d->AddQuadFilled(p(.08f,-.32f),p(.31f,-.20f),p(-.02f,.18f),p(-.26f,.02f),ink);
      d->AddQuadFilled(p(-.18f,.02f),p(.02f,.13f),p(-.25f,.49f),p(-.51f,.57f),ink);
      d->AddQuadFilled(p(-.03f,.08f),p(.12f,.03f),p(.49f,.48f),p(.29f,.53f),ink);
      d->AddQuadFilled(p(.12f,-.29f),p(.25f,-.18f),p(.53f,-.04f),p(.46f,.10f),ink);
      d->AddQuadFilled(p(.04f,-.30f),p(-.04f,-.15f),p(-.48f,-.02f),p(-.52f,-.17f),ink);
      return true;
    case A::kJumpClimb:
      if(label=="KICK") return false;
      d->AddTriangleFilled(p(0,-.65f),p(-.48f,-.10f),p(.48f,-.10f),ink);
      d->AddRectFilled(p(-.19f,-.12f),p(.19f,.53f),ink,r*.04f);
      return true;
    case A::kAim: case A::kFreeAim:
      ring(0,0,.38f); line(-.58f,0,-.24f,0); line(.24f,0,.58f,0);
      line(0,-.58f,0,-.24f); line(0,.24f,0,.58f); return true;
    case A::kFire: case A::kVehicleFire: case A::kVehicleAltFire:
      if(label=="PUNCH" || label=="ATTACK") {
        d->AddRectFilled(p(-.46f,-.28f),p(.44f,.27f),ink,r*.14f);
        for(int i=0;i<4;++i) d->AddCircleFilled(p(-.34f+i*.22f,-.27f),r*.13f,ink,20);
        d->AddRectFilled(p(-.23f,.20f),p(.30f,.54f),ink,r*.08f);
        d->AddLine(p(-.36f,.04f),p(.13f,.04f),shadow,r*.07f);
      } else {
        d->AddRectFilled(p(-.55f,-.32f),p(.56f,-.06f),ink,r*.04f);
        d->AddQuadFilled(p(-.42f,-.08f),p(-.10f,-.08f),p(-.22f,.52f),p(-.55f,.52f),ink);
        d->AddRect(p(-.12f,-.06f),p(.21f,.20f),ink,r*.08f,0,r*.09f);
      } return true;
    case A::kAccelerate: case A::kBrake: case A::kHandbrake: {
      const bool gas=control.action==A::kAccelerate;
      if(control.action==A::kHandbrake){ring(0,0,.40f);line(-.58f,-.30f,-.58f,.30f);line(.58f,-.30f,.58f,.30f);line(-.13f,-.23f,-.13f,.23f);line(-.13f,-.23f,.18f,-.23f);line(.18f,-.23f,.18f,0);line(.18f,0,-.13f,0);return true;}
      const float x=gas?.24f:.51f, y=gas?.56f:.31f;
      rect(-x,-y,x,y);
      for(int i=-1;i<=1;++i) line(-x*.65f,i*y*.48f,x*.65f,i*y*.48f);
      return true;
    }
    case A::kContext:
      if (label=="EXIT" || label=="EXIT VEHICLE") {
        // Open car door and outward arrow distinguish exit from entry.
        d->AddRectFilled(p(-.57f,-.23f),p(.18f,.22f),ink,r*.08f);
        d->AddQuadFilled(p(-.42f,-.24f),p(-.22f,-.47f),p(.05f,-.47f),p(.18f,-.24f),ink);
        d->AddQuadFilled(p(.04f,-.20f),p(.40f,-.42f),p(.40f,.08f),p(.04f,.25f),ink);
        d->AddCircleFilled(p(-.37f,.29f),r*.12f,ink,20);
        d->AddCircleFilled(p(.08f,.29f),r*.12f,ink,20);
        line(.20f,.39f,.62f,.39f);
        d->AddTriangleFilled(p(.67f,.39f),p(.43f,.22f),p(.43f,.56f),ink);
        return true;
      }
      if(label!="ENTER" && label!="EXIT" && label!="ENTER VEHICLE" && label!="EXIT VEHICLE") return false;
      rect(-.48f,-.25f,.48f,.27f); line(-.48f,-.25f,-.26f,-.49f);line(-.26f,-.49f,.26f,-.49f);line(.26f,-.49f,.48f,-.25f);
      ring(-.30f,.37f,.10f);ring(.30f,.37f,.10f);return true;
    case A::kPhone: rect(-.29f,-.54f,.29f,.54f);line(-.13f,.37f,.13f,.37f);return true;
    case A::kPause: line(-.19f,-.43f,-.19f,.43f);line(.19f,-.43f,.19f,.43f);return true;
    case A::kCover: rect(.04f,-.53f,.48f,.53f);ring(-.27f,-.25f,.12f);line(-.27f,-.09f,-.35f,.27f);line(-.35f,.27f,-.12f,.48f);return true;
    case A::kReload: ring(0,0,.39f);line(.38f,-.05f,.55f,-.30f);line(.38f,-.05f,.15f,-.25f);return true;
    case A::kHorn: line(-.49f,-.15f,-.23f,-.15f);line(-.49f,.15f,-.23f,.15f);line(-.49f,-.15f,-.49f,.15f);line(-.23f,-.15f,.15f,-.40f);line(-.23f,.15f,.15f,.40f);line(.15f,-.40f,.15f,.40f);line(.32f,-.25f,.53f,-.39f);line(.32f,.25f,.53f,.39f);return true;
    case A::kCameraCycle: rect(-.48f,-.30f,.48f,.35f);ring(0,.02f,.19f);line(-.24f,-.30f,-.12f,-.46f);line(-.12f,-.46f,.12f,-.46f);return true;
    case A::kMore: for(int i=-1;i<=1;++i)d->AddCircleFilled(p(i*.30f,0),r*.08f,ink,12);return true;
    default: return false;
  }
}

void DrawContextTouchLayer(ImDrawList* draw, ImFont* font, float font_size,
                             const ContextTouchLayout& layout, const ContextTouchOverlaySnapshot* input, float fade_alpha,
                             float logical_width, float logical_height,
                             ContextTouchIconResolver resolver, void* icon_context) {
  if (!draw || !font || !std::isfinite(font_size) || font_size <= 0.0f ||
      layout.mode == ContextTouchMode::kFrontend ||
      layout.mode == ContextTouchMode::kMap) return;
  const auto transform = BuildContextTouchOverlayTransform(layout.viewport,
                                                          logical_width, logical_height);
  if (!transform.valid) return;
  const float radius_scale = std::min(transform.scale_x, transform.scale_y);
  const float opacity = std::clamp(layout.opacity, 0.2f, 1.0f) *
                        std::clamp(fade_alpha, 0.0f, 1.0f);
  if (!std::isfinite(opacity) || opacity <= 0.0f) return;
  const auto color = [opacity](int r, int g, int b, float alpha) {
    return IM_COL32(r, g, b, static_cast<int>(std::clamp(alpha * opacity, 0.0f, 255.0f)));
  };
  const auto point = [&](float x, float y) {
    return ImVec2(transform.offset_x + x * transform.scale_x,
                  transform.offset_y + y * transform.scale_y);
  };
  for (size_t i = 0; i < layout.control_count; ++i) {
    const auto& control = layout.controls[i];
    if (!control.visible || control.native_hud || control.kind == ContextTouchControlKind::kLookSurface) continue;
    const ImVec2 center = control.kind == ContextTouchControlKind::kMovementStick && (input && input->movement_owned)
        ? point((input ? input->movement_origin_x : 0.0f), (input ? input->movement_origin_y : 0.0f))
        : point(control.center_x, control.center_y);
    const float radius = control.radius * radius_scale;
    if (!std::isfinite(radius) || radius <= 0.0f) continue;
    const bool active = (input ? input->active[i] : 0) != 0;
    if (control.kind == ContextTouchControlKind::kActivitySurface) {
      const auto lo = point(control.minimum_x, control.minimum_y);
      const auto hi = point(control.maximum_x, control.maximum_y);
      const float rounding = radius * 0.18f;
      draw->AddRectFilled(lo, hi, color(10, 10, 10, active ? 140.0f : 85.0f), rounding);
      draw->AddRect(lo, hi, color(255, 255, 255, active ? 225.0f : 105.0f), rounding);
      const float label_size = std::min(font_size, radius * 0.22f);
      const auto size = font->CalcTextSizeA(label_size, FLT_MAX, 0.0f, control.label.data());
      draw->AddText(font, label_size, ImVec2(center.x - size.x * 0.5f, lo.y + rounding),
                    color(255, 255, 255, 245.0f), control.label.data());
      using G = TouchActivityGesture;
      const auto gesture = control.activity_gesture;
      const bool circular = gesture == G::kCircleRight;
      const bool horizontal = gesture == G::kAlternatingHorizontal || gesture == G::kHorizontalLeft;
      const bool vertical = gesture == G::kStrokeRight || gesture == G::kAlternatingVertical;
      const float length = radius * 0.55f, tip = radius * 0.15f;
      if (circular) {
        draw->AddCircle(center, length, color(255,255,255,160.0f), 32, 2.0f);
        draw->AddTriangleFilled(ImVec2(center.x + length, center.y + tip),
            ImVec2(center.x + length - tip, center.y - tip),
            ImVec2(center.x + length + tip, center.y - tip), color(255,255,255,200.0f));
      } else if (horizontal || vertical) {
        const ImVec2 a(center.x - (horizontal ? length : 0.0f), center.y - (vertical ? length : 0.0f));
        const ImVec2 b(center.x + (horizontal ? length : 0.0f), center.y + (vertical ? length : 0.0f));
        draw->AddLine(a, b, color(255,255,255,150.0f), 2.0f);
        if (horizontal) {
          draw->AddTriangleFilled(a, ImVec2(a.x+tip,a.y-tip), ImVec2(a.x+tip,a.y+tip), color(255,255,255,190.0f));
          draw->AddTriangleFilled(b, ImVec2(b.x-tip,b.y-tip), ImVec2(b.x-tip,b.y+tip), color(255,255,255,190.0f));
        } else {
          draw->AddTriangleFilled(a, ImVec2(a.x-tip,a.y+tip), ImVec2(a.x+tip,a.y+tip), color(255,255,255,190.0f));
          draw->AddTriangleFilled(b, ImVec2(b.x-tip,b.y-tip), ImVec2(b.x+tip,b.y-tip), color(255,255,255,190.0f));
        }
      } else {
        draw->AddCircle(center, length, color(255,255,255,120.0f), 24, 1.0f);
        draw->AddCircleFilled(center, tip, color(255,255,255,180.0f), 16);
      }
      continue;
    }
    const auto draw_texture = [&](const char* id, ImVec2 pos, float bound, float alpha) {
      ContextTouchIcon icon;
      if (!resolver || !resolver(icon_context, id, &icon) || !icon.texture ||
          !std::isfinite(icon.aspect) || icon.aspect <= 0.0f) return false;
      const float w = icon.aspect >= 1.0f ? bound : bound * icon.aspect;
      const float h = icon.aspect >= 1.0f ? bound / icon.aspect : bound;
      draw->AddImage(icon.texture, ImVec2(pos.x-w,pos.y-h), ImVec2(pos.x+w,pos.y+h),
                     icon.uv_min, icon.uv_max, color(255,255,255,alpha));
      return true;
    };
    if (control.kind == ContextTouchControlKind::kMovementStick || control.kind == ContextTouchControlKind::kRightStick) {
      const bool right = control.kind == ContextTouchControlKind::kRightStick;
      const float x = std::clamp(right ? (input ? input->right_x : 0.0f) : (input ? input->movement_x : 0.0f), -255.0f, 255.0f) / 255.0f;
      const float y = std::clamp(right ? (input ? input->right_y : 0.0f) : (input ? input->movement_y : 0.0f), -255.0f, 255.0f) / 255.0f;
      const float magnitude = std::max(1.0f, std::hypot(x, y));
      const ImVec2 thumb(center.x + x / magnitude * radius * 0.55f,
                         center.y + y / magnitude * radius * 0.55f);
      if (!draw_texture("joystick_base", center, radius, active ? 255.0f : 210.0f)) {
        draw->AddCircleFilled(center, radius, active ? color(255, 255, 255, 100.0f)
                                                   : color(12, 18, 27, 95.0f), 48);
        draw->AddCircle(center, radius, color(255, 255, 255, active ? 245.0f : 155.0f), 48,
                        std::max(1.0f, radius * 0.025f));
      }
      if (!draw_texture("joystick_thumb", thumb, radius * 0.34f, 230.0f))
        draw->AddCircleFilled(thumb, radius * 0.34f, color(255,255,255,210.0f), 32);
      continue; // Keep the moving thumb unobstructed by a static icon or label.
    }
    using A = TouchAction;
    // A contextual script label carries information a generic pictogram
    // cannot express (e.g. Power X vs Power Y, or a mission-specific action).
    const bool captioned = control.kind == ContextTouchControlKind::kScriptButton ||
        control.action == A::kWeaponSelect || control.action == A::kWeaponWheel ||
        (control.action >= A::kEditDone && control.action <= A::kEditAimSpeed) ||
        control.action == A::kEditVehicleSpeed || control.action == A::kEditFlightSpeed ||
        control.action == A::kEditInvertY ||
        control.action == A::kFreeAim || control.action == A::kHeliAction ||
        (control.action == A::kHeadlights && std::string_view(control.label.data()) != "LIGHTS") ||
        std::string_view(control.icon_id.data()) == "action";
    const ImVec2 icon_center(center.x, center.y - (captioned ? radius * .14f : 0.0f));
    if (control.icon_id[0] &&
        draw_texture(control.icon_id.data(), icon_center, radius * (captioned ? .82f : 1.0f),
                     active ? 255.0f : 210.0f)) {
      if (captioned && control.label[0]) {
        const float natural_size = std::min(font_size, radius * .43f);
        const auto natural = font->CalcTextSizeA(natural_size, FLT_MAX, 0.0f, control.label.data());
        const float size = natural.x > 0.0f ? std::min(natural_size, natural_size * radius * 1.9f / natural.x) : natural_size;
        const auto extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, control.label.data());
        const ImVec2 pos(center.x - extent.x * .5f, center.y + radius * .59f - extent.y * .5f);
        draw->AddRectFilled(ImVec2(pos.x-2, pos.y-1), ImVec2(pos.x+extent.x+2, pos.y+extent.y+1),
                            color(0,0,0,220.0f), 3.0f);
        draw->AddText(font, size, pos, color(255,255,255,255.0f), control.label.data());
      }
      if (control.action == A::kRadioPrevious || control.action == A::kRadioNext) {
        const char* sign = control.action == A::kRadioPrevious ? "-" : "+";
        const float size = radius * 0.48f;
        const ImVec2 pos(center.x + radius * 0.40f, center.y + radius * 0.32f);
        draw->AddText(font, size, ImVec2(pos.x+1,pos.y+1), color(0,0,0,255.0f), sign);
        draw->AddText(font, size, pos, color(255,255,255,255.0f), sign);
      }
      continue;
    }
    draw->AddCircleFilled(center, radius, active ? color(255, 255, 255, 100.0f)
                                               : color(12, 18, 27, 95.0f), 48);
    draw->AddCircle(center, radius, color(255, 255, 255, active ? 245.0f : 155.0f), 48,
                    std::max(1.0f, radius * 0.025f));
    if (DrawMobileGlyph(draw, control, center, radius, color(255,255,255,255.0f),
                               color(0,0,0,240.0f))) {
      continue;
    } else if (control.label[0]) {
      const ImVec2 natural = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, control.label.data());
      const float fitted_size = natural.x > 0.0f
          ? std::min(font_size, font_size * radius * 1.55f / natural.x) : font_size;
      const ImVec2 size = font->CalcTextSizeA(fitted_size, FLT_MAX, 0.0f, control.label.data());
      draw->AddText(font, fitted_size, ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f),
                     color(255, 255, 255, 255.0f), control.label.data());
    }
  }
}

}  // namespace

void DrawContextTouchOverlay(ImDrawList* draw, ImFont* font, float font_size,
                             const ContextTouchOverlaySnapshot& snapshot,
                             float logical_width, float logical_height,
                             ContextTouchIconResolver resolver, void* icon_context) {
  if (!snapshot.visible) return;
  if (snapshot.outgoing_layout && snapshot.outgoing_alpha > 0.0f)
    DrawContextTouchLayer(draw, font, font_size, *snapshot.outgoing_layout, nullptr,
        snapshot.fade_alpha * snapshot.outgoing_alpha, logical_width, logical_height, resolver, icon_context);
  DrawContextTouchLayer(draw, font, font_size, snapshot.layout, &snapshot,
      snapshot.fade_alpha * snapshot.layout_alpha, logical_width, logical_height, resolver, icon_context);
}
}  // namespace gta4::input
