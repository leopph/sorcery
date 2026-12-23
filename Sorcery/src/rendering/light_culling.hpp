#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "rendering/prepared_frame.hpp"
#include "rendering/scene_snapshot.hpp"


namespace sorcery::rendering {
auto CullLights(
  std::span<PreparedCamera const> cameras,
  std::span<LightData const> lights,
  std::vector<CameraLights>& out_cam_lights,
  std::vector<std::uint32_t>& out_culled_lights
) -> void;
}
