#include "gta4_population_policy.h"

#include <bit>
#include <cstdint>
#include <string_view>

#include <rex/cvar.h>
#include <rex/diagnostics/policy.h>
#include <rex/logging.h>

#include "gta4_init.h"

#if defined(__ANDROID__)
REXCVAR_DECLARE(double, gta4_draw_distance_dynamic_factor);
REXCVAR_DECLARE(bool, gta4_dynamic_draw_distance);
REXCVAR_DEFINE_BOOL(gta4_android_adaptive_population, false, "GTA IV/Performance",
                    "Reduce new ambient traffic and pedestrians under sustained load; "
                    "retain scenario pedestrians, parked cars and guest suppression");
#endif

namespace {
#if defined(__ANDROID__)
constexpr double kDefaultPopulationScale = 1.0;
#else
constexpr double kDefaultPopulationScale = 1.25;
#endif
}  // namespace

REXCVAR_DEFINE_DOUBLE(gta4_traffic_density_scale, kDefaultPopulationScale, "GTA IV/Population",
                      "Scale GTA IV's requested ambient traffic density")
    .range(0.0, 4.0)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(gta4_parked_car_density_scale, kDefaultPopulationScale, "GTA IV/Population",
                      "Scale GTA IV's requested parked-car density")
    .range(0.0, 4.0)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(gta4_ped_density_scale, kDefaultPopulationScale, "GTA IV/Population",
                      "Scale GTA IV's requested ambient pedestrian density")
    .range(0.0, 4.0)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(gta4_scenario_ped_density_scale, kDefaultPopulationScale, "GTA IV/Population",
                      "Scale GTA IV's requested scenario-pedestrian density")
    .range(0.0, 4.0)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {

// These are the canonical population multiplier globals written by the
// generated setters and consumed by GTA IV's ambient vehicle/ped generators.
constexpr uint32_t kRandomCarDensity = 0x82AA1888;
constexpr uint32_t kParkedCarDensity = 0x82AA188C;
constexpr uint32_t kPedDensity = 0x82AA2940;
constexpr uint32_t kScenarioPedDensityCurrent = 0x82AA2944;
constexpr uint32_t kScenarioPedDensityNext = 0x82AA2948;

float LoadGuestFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(REX_LOAD_U32(address));
}

void StoreGuestFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

bool PopulationDiagnosticsEnabled() {
  return rex::diagnostics::IsEnabled(rex::diagnostics::Category::kGuestHooks) &&
         rex::diagnostics::IsEnabled(rex::diagnostics::Category::kLogging);
}

void ScaleGuestMultiplier(uint8_t* base, uint32_t address,
                          double configured_scale,
                          std::string_view source, std::string_view channel) {
  const bool diagnostics = PopulationDiagnosticsEnabled();
  // At stock density the original setter already wrote the exact guest value.
  if (configured_scale == 1.0 && !diagnostics) return;
  const float requested = LoadGuestFloat(base, address);
  const float effective =
      gta4::population::ScaleMultiplier(requested, configured_scale);
  if (std::bit_cast<uint32_t>(effective) != std::bit_cast<uint32_t>(requested)) {
    StoreGuestFloat(base, address, effective);
  }
  if (diagnostics) {
    REXLOG_INFO(
        "gta4-population: source={} channel={} requested={} scale={} effective={}",
        source, channel, requested, configured_scale, effective);
  }
}

double AmbientScale(double configured_scale) {
#if defined(__ANDROID__)
  if (!REXCVAR_GET(gta4_android_adaptive_population) ||
      !REXCVAR_GET(gta4_dynamic_draw_distance)) return configured_scale;
  return gta4::population::AndroidAmbientScale(
      configured_scale, REXCVAR_GET(gta4_draw_distance_dynamic_factor), true);
#else
  return configured_scale;
#endif
}

void ScaleTraffic(uint8_t* base, std::string_view source) {
  ScaleGuestMultiplier(base, kRandomCarDensity,
                       AmbientScale(REXCVAR_GET(gta4_traffic_density_scale)), source,
                       "traffic");
}

void ScaleParkedCars(uint8_t* base, std::string_view source) {
  ScaleGuestMultiplier(base, kParkedCarDensity,
                       REXCVAR_GET(gta4_parked_car_density_scale), source,
                       "parked-cars");
}

void ScalePeds(uint8_t* base, std::string_view source) {
  ScaleGuestMultiplier(base, kPedDensity,
                       AmbientScale(REXCVAR_GET(gta4_ped_density_scale)), source, "peds");
}

void ScaleScenarioPeds(uint8_t* base, std::string_view source) {
  const double scale = REXCVAR_GET(gta4_scenario_ped_density_scale);
  ScaleGuestMultiplier(base, kScenarioPedDensityCurrent, scale, source,
                       "scenario-peds-current");
  ScaleGuestMultiplier(base, kScenarioPedDensityNext, scale, source,
                       "scenario-peds-next");
}

}  // namespace

// Script/native handler: set both random and parked vehicle multipliers.
extern "C" void sub_82598EB0(PPCContext& ctx, uint8_t* base) {
  __imp__sub_82598EB0(ctx, base);
  ScaleTraffic(base, "sub_82598EB0");
  ScaleParkedCars(base, "sub_82598EB0");
}

// Script/native handler: set the random vehicle multiplier.
extern "C" void sub_82598ED0(PPCContext& ctx, uint8_t* base) {
  __imp__sub_82598ED0(ctx, base);
  ScaleTraffic(base, "sub_82598ED0");
}

// Script/native handler: set the parked vehicle multiplier.
extern "C" void sub_82598EE8(PPCContext& ctx, uint8_t* base) {
  __imp__sub_82598EE8(ctx, base);
  ScaleParkedCars(base, "sub_82598EE8");
}

// Canonical lower-level ambient pedestrian multiplier setter.
extern "C" void sub_823F2AB0(PPCContext& ctx, uint8_t* base) {
  __imp__sub_823F2AB0(ctx, base);
  ScalePeds(base, "sub_823F2AB0");
}

// Canonical lower-level current/next scenario pedestrian multiplier setter.
extern "C" void sub_823F2AC0(PPCContext& ctx, uint8_t* base) {
  __imp__sub_823F2AC0(ctx, base);
  ScaleScenarioPeds(base, "sub_823F2AC0");
}

// Vehicle population startup reset writes the globals directly.
extern "C" void sub_823A5330(PPCContext& ctx, uint8_t* base) {
  __imp__sub_823A5330(ctx, base);
  ScaleTraffic(base, "sub_823A5330");
  ScaleParkedCars(base, "sub_823A5330");
}

// Pedestrian population startup reset writes all three globals directly.
extern "C" void sub_823F4860(PPCContext& ctx, uint8_t* base) {
  __imp__sub_823F4860(ctx, base);
  ScalePeds(base, "sub_823F4860");
  ScaleScenarioPeds(base, "sub_823F4860");
}
