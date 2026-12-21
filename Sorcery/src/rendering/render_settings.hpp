#pragma once

#include <cstdint>

#include "wand/wand.hpp"

#include "rendering/ssao_params.hpp"
#include "rendering/shaders/shader_interop.h"


namespace sorcery::rendering {
enum class ShadowFilteringMode : std::uint8_t {
  kNone,
  kHardwarePcf,
  kPcf3X3,
  kPcfTent3X3,
  kPcfTent5X5
};


struct ShadowParams {
  std::array<float, MAX_CASCADE_COUNT - 1> normalized_cascade_splits;
  unsigned cascade_count;
  bool visualize_cascades;
  float distance;
  ShadowFilteringMode filtering_mode;
};


struct SsrParams {
  float max_roughness;
  float thickness_vs;
  float stride;
  float max_trace_dist_vs;
  float ray_start_bias_vs;
};


struct RenderSettings {
  ShadowParams shadow;
  SsaoParams ssao;
  SsrParams ssr;
  float inv_gamma;
  bool ssao_enabled;
  bool ssr_enabled;
  DXGI_FORMAT color_buffer_format;
};
}
