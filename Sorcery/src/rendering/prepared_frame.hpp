#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "rendering/render_view.hpp"
#include "sorcery/Math.hpp"


namespace sorcery::rendering {
class RenderTarget;


struct PreparedDirectionalShadows {
  // Index into the camera's culled light index slice.
  std::uint32_t local_culled_light_idx;

  std::uint32_t first_view;
  std::uint32_t view_count;
};


struct PreparedPositionalShadow {
  // Index into the camera's culled light index slice.
  std::uint32_t local_culled_light_idx;

  // Bit N means shadow map / cube face N was successfully allocated.
  std::uint8_t allocated_mask;

  // Valid if bit N is set.
  std::array<std::uint32_t, 6> view_indices;
};


struct PreparedCamera {
  RenderView view;
  Matrix4 prev_view_proj_mtx;
  Vector2 jitter_ndc;
  Vector2 prev_jitter_ndc;
  RenderTarget* rt;
  RenderTarget* taa_history_rt;
  bool history_valid;

  std::optional<PreparedDirectionalShadows> dir_shadows;

  std::uint32_t first_pos_shadow;
  std::uint32_t pos_shadow_count;
};


struct PreparedFrameData {
  std::vector<PreparedCamera> cameras;
  std::vector<std::uint32_t> culled_light_indices;
  std::vector<RenderView> views;
  std::vector<PreparedPositionalShadow> pos_shadows;
};
}
