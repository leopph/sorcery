#include "mesh_drawer.hpp"

#include "rendering/render_material.hpp"
#include "rendering/render_mesh.hpp"
#include "rendering/shaders/shader_interop.h"
#include "sorcery/Math.hpp"
#include "sorcery/util.hpp"


namespace sorcery::rendering {
namespace {
auto SetPerInstanceConstants(
  ShaderPerInstanceConstants& constants,
  Matrix4 const& model_mtx,
  Matrix4 const& view_mtx,
  Matrix4 const& proj_mtx,
  Matrix4 const& prev_model_mtx,
  float const max_abs_scaling,
  bool const disable_meshlet_culling
) -> void {
  constants = ShaderPerInstanceConstants{
    .modelMtx = model_mtx,
    .invTranspModelMtx = model_mtx.Inverse().Transpose(),
    .model_view_mtx = model_mtx * view_mtx,
    .model_view_proj_mtx = model_mtx * view_mtx * proj_mtx,
    .prev_model_mtx = prev_model_mtx,
    .max_abs_scaling = max_abs_scaling,
    .disable_meshlet_culling = disable_meshlet_culling
  };
}
}


MeshDrawer::MeshDrawer(wand::GraphicsDevice& device) :
  cb_allocators_{
    ConstantBufferAllocator<ShaderPerInstanceConstants>{device},
    ConstantBufferAllocator<ShaderPerInstanceConstants>{device}
  } {}


auto MeshDrawer::BeginFrame(std::uint32_t const frame_idx) -> void {
  frame_idx_ = frame_idx;
  cb_allocators_[frame_idx].Reset();
}


auto MeshDrawer::DrawMeshes(
  std::span<MeshInstance const> const instances,
  RenderView const& view,
  wand::CommandList& cmd) -> void {
  cmd.SetPipelineParameter(WAND_PARAM(MeshDrawParams, view), {
    .per_view_cbv = cmd.ReferenceConstantBuffer(*view.cb)
  });

  for (auto const& inst : instances) {
    if (!inst.disable_culling && !view.frustum_ws.Intersects(inst.bounds_ws)) {
      continue;
    }

    auto const cb_alloc = cb_allocators_[frame_idx_].Allocate();

    SetPerInstanceConstants(*cb_alloc.data, inst.local_to_world_mtx, view.view_mtx, view.proj_mtx,
      inst.prev_local_to_world_mtx, inst.max_abs_scaling, inst.disable_culling);

    cmd.SetPipelineParameter(WAND_PARAM(MeshDrawParams, instance), {
      .pos_buf_srv = cmd.ReferenceShaderResource(*inst.streams.pos),
      .norm_buf_srv = cmd.ReferenceShaderResource(*inst.streams.norm),
      .tan_buf_srv = cmd.ReferenceShaderResource(*inst.streams.tan),
      .uv_buf_srv = cmd.ReferenceShaderResource(*inst.mesh->GetUvBuffer()),
      .prev_frame_pos_buf_srv = inst.streams.prev_pos
                                  ? cmd.ReferenceShaderResource(*inst.streams.prev_pos)
                                  : INVALID_RES_IDX,
      .vertex_idx_buf_srv = cmd.ReferenceShaderResource(*inst.mesh->GetVertexIndexBuffer()),
      .prim_idx_buf_srv = cmd.ReferenceShaderResource(*inst.mesh->GetPrimitiveIndexBuffer()),
      .meshlet_buf_srv = cmd.ReferenceShaderResource(*inst.mesh->GetMeshletBuffer()),
      .cull_data_buf_srv = cmd.ReferenceShaderResource(*inst.mesh->GetCullDataBuffer()),
      .idx32 = inst.mesh->Has32BitIndices(),
      .per_inst_cbv = cmd.ReferenceConstantBuffer(*cb_alloc.view),
      .pad = {}
    });

    for (auto const& sm : inst.mesh->GetSubmeshes()) {
      if (sm.mtl_idx >= inst.materials.size() || !inst.materials[sm.mtl_idx]) {
        continue;
      }

      auto constexpr max_dispatch_thread_group_count = 65535u;
      auto constexpr max_meshlet_count_per_dispatch = AS_THREAD_GROUP_SIZE * max_dispatch_thread_group_count;

      auto const submesh_meshlet_end = sm.first_meshlet + sm.meshlet_count;

      for (auto meshlet_offset = sm.first_meshlet; meshlet_offset < submesh_meshlet_end;
           meshlet_offset += max_meshlet_count_per_dispatch) {
        auto const this_dispatch_meshlet_count = std::min(submesh_meshlet_end - meshlet_offset,
          max_meshlet_count_per_dispatch);

        auto const this_dispatch_thread_group_count = DivRoundUp<UINT>(this_dispatch_meshlet_count,
          AS_THREAD_GROUP_SIZE);

        auto const& mtl = *inst.materials[sm.mtl_idx];

        cmd.SetPipelineParameter(WAND_PARAM(MeshDrawParams, dispatch), {
          .mtl_buf_cbv = cmd.ReferenceConstantBuffer(*mtl.GetBufferView()),
          .meshlet_count = this_dispatch_meshlet_count,
          .meshlet_offset = meshlet_offset,
          .base_vertex = sm.base_vertex,
        });

        cmd.DispatchMesh(this_dispatch_thread_group_count, 1, 1);
      }
    }
  }
}
}
