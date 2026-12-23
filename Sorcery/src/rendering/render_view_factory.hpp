#pragma once

#include "rendering/render_view.hpp"


struct ShaderPerViewConstants;


namespace sorcery::rendering {
template<typename T>
class ConstantBufferAllocator;


struct RenderViewDesc {
  Matrix4 view_mtx;
  Matrix4 proj_mtx;
  Matrix4 prev_view_proj_mtx;
  D3D12_VIEWPORT viewport;
  D3D12_RECT scissor;
  float near_plane;
  float far_plane;
};


[[nodiscard]]
auto CreateRenderView(
  RenderViewDesc const& desc,
  ConstantBufferAllocator<ShaderPerViewConstants>& allocator
) -> RenderView;
}
