#pragma once

#include "sorcery/Math.hpp"


namespace sorcery::rendering {
class SkinnedRenderMeshInstance;
class RenderMesh;


struct SkinningInstance {
  SkinnedRenderMeshInstance const* skinned_instance;
  RenderMesh const* mesh;
  Matrix4 world_to_local_mtx;
};
}
