#pragma once

#include <cstdint>
#include <vector>

#include "rendering/render_material.hpp"
#include "sorcery/Math.hpp"
#include "sorcery/object_id.hpp"


namespace sorcery::rendering {
struct RenderMeshInstanceState {
  ObjectId src_mesh_id{};
  std::uint64_t src_mesh_rev{};
  Matrix4 prev_frame_transform{Matrix4::Identity()};
  std::vector<RenderMaterial const*> materials;
};
}
