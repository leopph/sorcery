#pragma once

#include <span>

#include "wand/wand.hpp"

#include "sorcery/Math.hpp"


namespace sorcery::rendering {
class SkinnedRenderMeshInstance;
class RenderMesh;
class RenderMaterial;


struct SkinningInstance {
  SkinnedRenderMeshInstance const* skinned_instance;
  RenderMesh const* mesh;
  Matrix4 world_to_local_mtx;
};


struct VertexStreams {
  wand::BufferView const* pos;
  wand::BufferView const* norm;
  wand::BufferView const* tan;
  wand::BufferView const* prev_pos;
};


struct MeshInstance {
  RenderMesh const* mesh;
  VertexStreams streams;
  std::span<RenderMaterial const* const> materials;
  Matrix4 local_to_world_mtx;
  Matrix4 prev_local_to_world_mtx;
  float max_abs_scaling;
  bool disable_meshlet_culling;
};
}
