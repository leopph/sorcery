#pragma once

#include <wand/wand.hpp>

#include "sorcery/Bounds.hpp"
#include "sorcery/Math.hpp"


namespace sorcery::rendering {
struct RenderView {
  Matrix4 view_mtx;
  Matrix4 proj_mtx;
  Matrix4 view_proj_mtx;

  Frustum frustum_ws;

  D3D12_VIEWPORT viewport;
  D3D12_RECT scissor;

  float near_plane;
  float far_plane;

  wand::BufferView const* cb;
};
}
