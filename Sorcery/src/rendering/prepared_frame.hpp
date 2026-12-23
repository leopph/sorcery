#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "ShadowCascadeBoundary.hpp"
#include "rendering/render_view.hpp"
#include "sorcery/Math.hpp"


namespace sorcery::rendering {
class RenderTarget;


struct PreparedDirectionalShadows {
  // Index into the camera's culled light index slice.
  std::uint32_t local_culled_light_idx;

  // Valid up to the runtime cascade count
  std::array<RenderView, MAX_CASCADE_COUNT> views;
};


struct PreparedPositionalShadow {
  // Index into the camera's culled light index slice.
  std::uint32_t local_culled_light_idx;

  // Bit N means shadow map / cube face N was successfully allocated.
  std::uint8_t allocated_mask;

  // Valid if bit N is set.
  std::array<RenderView, 6> views;
};


struct PreparedCamera {
  RenderView view;
  Matrix4 prev_view_proj_mtx;
  Vector2 jitter_ndc;
  Vector2 prev_jitter_ndc;
  RenderTarget* rt;
  RenderTarget* taa_history_rt;
  bool history_valid;
};


struct CameraLights {
  std::uint32_t first_light;
  std::uint32_t light_count;
};


struct CameraShadows {
  ShadowCascadeBoundaries cascades;
  std::optional<PreparedDirectionalShadows> dir_shadows;
  std::uint32_t first_pos_shadow;
  std::uint32_t pos_shadow_count;
};


struct PreparedFrame {
  std::vector<PreparedCamera> cameras;
  std::vector<CameraLights> camera_lights;
  std::vector<CameraShadows> camera_shadows;
  std::vector<std::uint32_t> culled_lights;
  std::vector<PreparedPositionalShadow> pos_shadows;
};
}
