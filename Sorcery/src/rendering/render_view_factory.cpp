#include "render_view_factory.hpp"

#include "rendering/constant_buffer_allocator.hpp"
#include "shaders/shader_interop.h"


namespace sorcery::rendering {
auto CreateRenderView(
  RenderViewDesc const& desc,
  ConstantBufferAllocator<ShaderPerViewConstants>& allocator
) -> RenderView {
  auto const [data, cbv] = allocator.Allocate();

  // View-space camera center: (0,0,0,1) for perspective, (0,0,-1,0) for ortho,
  // i.e. the direction back toward the viewer (the view looks down +Z).
  auto const eye_vs = Vector4{0, 0, -desc.proj_mtx[3][3], desc.proj_mtx[2][3]};
  auto const view_proj_mtx = desc.view_mtx * desc.proj_mtx;
  auto const inv_view_mtx = desc.view_mtx.Inverse();
  auto const frustum_ws = Frustum{view_proj_mtx};

  auto shader_constants = ShaderPerViewConstants{
    .viewMtx = desc.view_mtx,
    .invViewMtx = inv_view_mtx,
    .projMtx = desc.proj_mtx,
    .invProjMtx = desc.proj_mtx.Inverse(),
    .viewProjMtx = view_proj_mtx,
    .invViewProjMtx = view_proj_mtx.Inverse(),
    .prev_view_proj_mtx = desc.prev_view_proj_mtx,
    .frustum_planes_ws = {},
    .eye_ws = eye_vs * inv_view_mtx,
    .near_clip_plane = desc.near_plane,
    .far_clip_plane = desc.far_plane,
    .screenSize = Vector2{desc.viewport.Width, desc.viewport.Height}
  };

  for (auto i = 0; i < 6; i++) {
    shader_constants.frustum_planes_ws[i] = frustum_ws.GetPlanes()[i];
  }

  *data = shader_constants;

  return RenderView{
    .view_mtx = desc.view_mtx,
    .proj_mtx = desc.proj_mtx,
    .view_proj_mtx = view_proj_mtx,
    .frustum_ws = frustum_ws,
    .viewport = desc.viewport,
    .scissor = desc.scissor,
    .near_plane = desc.near_plane,
    .far_plane = desc.far_plane,
    .cb = cbv
  };
}
}
