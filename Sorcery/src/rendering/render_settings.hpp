#pragma once

#include <array>
#include <cstdint>

#include "wand/wand.hpp"

#include "rendering/render_formats.hpp"
#include "rendering/ssao_params.hpp"
#include "rendering/shaders/shader_interop.h"
#include "sorcery/Core.hpp"


namespace sorcery::rendering {
enum class ShadowFilteringMode : std::uint8_t {
  kNone,
  kHardwarePcf,
  kPcf3X3,
  kPcfTent3X3,
  kPcfTent5X5
};


struct ShadowParams {
  std::array<float, MAX_CASCADE_COUNT - 1> normalized_cascade_splits{0.1f, 0.3f, 0.6f};
  unsigned cascade_count{4};
  bool visualize_cascades{false};
  float distance{100};
  ShadowFilteringMode filtering_mode{ShadowFilteringMode::kPcfTent5X5};

  auto operator==(ShadowParams const&) const -> bool = default;
};


struct SsrParams {
  float max_roughness{0.3f};
  float thickness_vs{0.35f};
  float stride{1};
  float max_trace_dist_vs{1000};
  float ray_start_bias_vs{0.1f};

  auto operator==(SsrParams const&) const -> bool = default;
};


struct RenderSettings {
  ShadowParams shadow;
  SsaoParams ssao;
  SsrParams ssr;
  float gamma{2.2f};
  bool ssao_enabled{true};
  bool ssr_enabled{false};
  DXGI_FORMAT color_buffer_format{kStandardColorBufferFormat};

  [[nodiscard]] SORCERYAPI auto IsUsingPreciseColorFormat() const -> bool;
  SORCERYAPI auto SetUsePreciseColorFormat(bool precise) -> void;

  auto operator==(RenderSettings const&) const -> bool = default;
};
}
