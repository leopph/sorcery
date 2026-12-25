#pragma once

#include <memory>
#include <span>

#include "wand/wand.hpp"

#include "sorcery/Bounds.hpp"
#include "sorcery/Math.hpp"
#include "sorcery/viewport.hpp"
#include "sorcery/host/rendering/view_history_key.hpp"
#include "sorcery/rendering/Camera.hpp"
#include "sorcery/scene/LightComponents.hpp"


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
  bool disable_culling;
  AABB bounds_ws;
};


struct CameraView {
  Vector3 position;
  Vector3 right;
  Vector3 up;
  Vector3 forward;

  float near_plane;
  float far_plane;

  Camera::Type type;
  float fov_vert_deg;
  float size_vert;

  NormalizedViewport normalized_viewport;

  std::shared_ptr<RenderTarget> rt;

  ViewHistoryKey history;
};


struct LightData {
  Vector3 color;
  float intensity;

  Vector3 direction;
  Vector3 position;

  LightComponent::Type type;
  float range;
  float inner_angle;
  float outer_angle;

  bool casts_shadow;
  float shadow_near_plane;
  float shadow_normal_bias;
  float shadow_depth_bias;
  float shadow_extension;

  Matrix4 local_to_world_mtx_no_scale;
};
}
