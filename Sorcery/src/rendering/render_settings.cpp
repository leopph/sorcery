#include "rendering/render_settings.hpp"

#include "rendering/render_formats.hpp"
#include "sorcery/reflection.hpp"

RTTR_REGISTRATION {
  using namespace sorcery::rendering;

  rttr::registration::enumeration<ShadowFilteringMode>("ShadowFilteringMode")(
    rttr::value("None", ShadowFilteringMode::kNone),
    rttr::value("HardwarePcf", ShadowFilteringMode::kHardwarePcf),
    rttr::value("Pcf3x3", ShadowFilteringMode::kPcf3X3),
    rttr::value("PcfTent3x3", ShadowFilteringMode::kPcfTent3X3),
    rttr::value("PcfTent5x5", ShadowFilteringMode::kPcfTent5X5)
  );

  // Cascade visualization is a debug toggle, so it is left out on purpose.
  rttr::registration::class_<ShadowParams>("ShadowParams")
    .property("distance", &ShadowParams::distance)
    .property("filtering_mode", &ShadowParams::filtering_mode)
    .property("cascade_count", &ShadowParams::cascade_count)
    .property("normalized_cascade_splits", &ShadowParams::normalized_cascade_splits);

  rttr::registration::class_<SsaoParams>("SsaoParams")
    .property("radius", &SsaoParams::radius)
    .property("bias", &SsaoParams::bias)
    .property("power", &SsaoParams::power)
    .property("sample_count", &SsaoParams::sample_count);

  rttr::registration::class_<SsrParams>("SsrParams")
    .property("max_roughness", &SsrParams::max_roughness)
    .property("thickness_vs", &SsrParams::thickness_vs)
    .property("stride", &SsrParams::stride)
    .property("max_trace_dist_vs", &SsrParams::max_trace_dist_vs)
    .property("ray_start_bias_vs", &SsrParams::ray_start_bias_vs);

  rttr::registration::class_<RenderSettings>("RenderSettings")
    .property("gamma", &RenderSettings::gamma)
    .property("precise_color_format", &RenderSettings::IsUsingPreciseColorFormat,
      &RenderSettings::SetUsePreciseColorFormat)
    .property("shadow", &RenderSettings::shadow)
    .property("ssao_enabled", &RenderSettings::ssao_enabled)
    .property("ssao", &RenderSettings::ssao)
    .property("ssr_enabled", &RenderSettings::ssr_enabled)
    .property("ssr", &RenderSettings::ssr);
}


namespace sorcery::rendering {
auto RenderSettings::IsUsingPreciseColorFormat() const -> bool {
  return color_buffer_format == kPreciseColorBufferFormat;
}


auto RenderSettings::SetUsePreciseColorFormat(bool const precise) -> void {
  color_buffer_format = precise ? kPreciseColorBufferFormat : kStandardColorBufferFormat;
}
}
