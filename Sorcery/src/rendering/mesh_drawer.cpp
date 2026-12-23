#include "mesh_drawer.hpp"

#include "rendering/render_material.hpp"
#include "rendering/render_mesh.hpp"
#include "rendering/shaders/shader_interop.h"
#include "sorcery/Math.hpp"
#include "sorcery/util.hpp"


namespace sorcery::rendering {
namespace {
auto SetPerInstanceConstants(
  MappedConstantBufferArray<ShaderPerInstanceConstants>& cb,
  std::size_t const idx,
  Matrix4 const& model_mtx,
  Matrix4 const& view_mtx,
  Matrix4 const& proj_mtx,
  Matrix4 const& prev_model_mtx,
  float const max_abs_scaling,
  bool const disable_meshlet_culling
) -> void {
  cb.GetData(idx) = ShaderPerInstanceConstants{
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
  device_{&device} {}


auto MeshDrawer::BeginFrame() -> void {
  cursor_ = {.cur_cb_idx = 0, .cur_elem_idx = 0};
}


auto MeshDrawer::DrawMeshes(
  std::span<MeshInstance const> const instances,
  RenderView const& view,
  wand::BufferView const& per_view_cb,
  std::uint32_t const frame_idx,
  wand::CommandList& cmd) -> void {
  cmd.SetPipelineParameter(WAND_PARAM(MeshDrawParams, view), {
    .per_view_cbv = cmd.ReferenceConstantBuffer(per_view_cb)
  });

  for (auto const& inst : instances) {
    auto const cb_cursor = AcquireCb(frame_idx);
    auto& cb = cbs_[frame_idx][cb_cursor.cur_cb_idx];
    SetPerInstanceConstants(cb, cb_cursor.cur_elem_idx, inst.local_to_world_mtx,
      view.view_mtx, view.proj_mtx, inst.prev_local_to_world_mtx, inst.max_abs_scaling, inst.disable_meshlet_culling);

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
      .per_inst_cbv = cmd.ReferenceConstantBuffer(cb.GetBufferView(cb_cursor.cur_elem_idx)),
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


auto MeshDrawer::AcquireCb(std::uint32_t const frame_idx) -> Cursor {
  if (cursor_.cur_elem_idx == kCbArraySize) {
    cursor_.cur_elem_idx = 0;
    ++cursor_.cur_cb_idx;
  }

  if (cursor_.cur_cb_idx == cbs_[frame_idx].size()) {
    cbs_[frame_idx].emplace_back(*device_, kCbArraySize);
  }

  auto const ret = cursor_;
  ++cursor_.cur_elem_idx;

  return ret;
}
}
