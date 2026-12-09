#pragma once
#include <string_view>
#include "native_performance_samples.h"

namespace rex::graphics::gta4_native::performance {
// Diagnostic fallback only. It never changes render phases, pipelines,
// culling or shader selection. The label explicitly describes shader families
// because the title may submit them outside a tagged render-phase scope.
inline GpuRange ProfileShaderCategory(std::string_view vs, std::string_view ps) {
  const auto has = [](std::string_view name, std::string_view family) {
    return name.find(family) != std::string_view::npos;
  };
  if (has(vs,"/shadowzdir/")) return GpuRange::kDirectionalShadowShaders;
  if (has(vs,"/shadowz/") || has(vs,"/shadowzspot/")) return GpuRange::kLocalShadowShaders;
  if (has(ps,"/rage_postfx") || has(ps,"/gta_postfx")) return GpuRange::kComposite;
  if (has(ps,"/sky") || has(ps,"/clouds")) return GpuRange::kSkyShaders;
  if (has(vs,"/gta_im/") || has(ps,"/gta_im/")) return GpuRange::kImmediateShaders;
  if (has(ps,"/gta_particle") || has(ps,"/particle")) return GpuRange::kParticleShaders;
  if (has(vs,"/gta_default/") || has(vs,"/gta_normal") || has(vs,"/gta_spec/") ||
      has(vs,"/gta_vehicle") || has(vs,"/gta_ped/") || has(vs,"/gta_emissive"))
    return GpuRange::kMaterialShaders;
  return GpuRange::kUnattributed;
}

// The original classifier is an ordered OR of predicates that each depend
// on only one shader name. Evaluate each name once at shader registration,
// then select the earlier category. Do not use the unrelated GpuRange enum
// ordinal as the precedence. Missing shaders are kUnattributed.
constexpr unsigned ProfileShaderCategoryPriority(GpuRange category) {
  switch (category) {
    case GpuRange::kDirectionalShadowShaders: return 0;
    case GpuRange::kLocalShadowShaders: return 1;
    case GpuRange::kComposite: return 2;
    case GpuRange::kSkyShaders: return 3;
    case GpuRange::kImmediateShaders: return 4;
    case GpuRange::kParticleShaders: return 5;
    case GpuRange::kMaterialShaders: return 6;
    default: return 7;
  }
}
constexpr GpuRange CombineProfileShaderCategories(GpuRange vertex, GpuRange pixel) {
  return ProfileShaderCategoryPriority(vertex) <= ProfileShaderCategoryPriority(pixel)
      ? vertex : pixel;
}
}  // namespace rex::graphics::gta4_native::performance
