#include "skinning_pass.hpp"

#include "rendering/render_mesh.hpp"
#include "rendering/skinned_render_mesh_instance.hpp"
#include "rendering/shaders/shader_interop.h"
#include "sorcery/host/rendering/render_frame.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/vtx_skinning_cs.h"
#else
#include "rendering/shaders/generated/Release/vtx_skinning_cs.h"
#endif


namespace sorcery::rendering {
SkinningPass::SkinningPass(wand::GraphicsDevice& device)
  :
  pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .cs = CD3DX12_SHADER_BYTECODE{&g_vtx_skinning_cs_bytes, ARRAYSIZE(g_vtx_skinning_cs_bytes)}
    }, sizeof(VertexSkinningDrawParams) / 4)
  } {}


auto SkinningPass::PrepareFrame(
  wand::CommandList& cmd,
  RenderFrame& frame,
  std::span<SkinningInstance const> instances
) -> void {
  for (auto const& [inst, mesh, world_to_local_mtx] : instances) {
    auto const inv_bind_matrices = mesh->GetInverseBindMatrices();
    auto const bone_transforms = inst->BoneTransforms();

    bone_matrices_.resize(inv_bind_matrices.size());

    auto bone_matrices = std::vector<Matrix4>(inv_bind_matrices.size());

    for (auto i = 0uz; i < inv_bind_matrices.size(); i++) {
      if (i >= bone_transforms.size() || !bone_transforms[i]) {
        bone_matrices[i] = Matrix4::Identity();
        continue;
      }

      bone_matrices[i] = inv_bind_matrices[i] * *bone_transforms[i] * world_to_local_mtx;
    }

    frame.GetUploadArena().UploadBuffer(cmd, inst->GetBoneMatrixBuffer(frame.GetIndex()), 0,
      as_bytes(std::span{bone_matrices}));
  }
}


auto SkinningPass::Record(
  wand::CommandList& cmd,
  RenderFrame const& frame,
  std::span<SkinningInstance const> const instances
) const -> void {
  if (!instances.empty()) {
    cmd.SetPipelineState(*pso_);
  }

  for (auto& [inst, mesh, world_to_local_mtx] : instances) {
    cmd.SetPipelineParameter(wand::ParamField<VertexSkinningDrawParams>{}, {
      .vtx_buf_idx = cmd.ReferenceShaderResource(*mesh->GetPositionBuffer()),
      .norm_buf_idx = cmd.ReferenceShaderResource(*mesh->GetNormalBuffer()),
      .tan_buf_idx = cmd.ReferenceShaderResource(*mesh->GetTangentBuffer()),
      .bone_weight_buf_idx = cmd.ReferenceShaderResource(*mesh->GetBoneWeightBuffer()),
      .bone_idx_buf_idx = cmd.ReferenceShaderResource(*mesh->GetBoneIndexBuffer()),
      .bone_buf_idx = cmd.ReferenceShaderResource(*inst->GetBoneMatrixBuffer(frame.GetIndex())),
      .skinned_vtx_buf_idx = cmd.ReferenceUnorderedAccess(*inst->GetSkinnedPositionBuffer(frame.GetIndex())),
      .skinned_norm_buf_idx = cmd.ReferenceUnorderedAccess(*inst->GetSkinnedNormalBuffer(frame.GetIndex())),
      .skinned_tan_buf_idx = cmd.ReferenceUnorderedAccess(*inst->GetSkinnedTangentBuffer(frame.GetIndex())),
      .vtx_count = static_cast<std::uint32_t>(mesh->GetVertexCount())
    });

    cmd.Dispatch(static_cast<UINT>((mesh->GetVertexCount() + SKINNING_CS_THREADS - 1) / SKINNING_CS_THREADS), 1, 1);
  }
}
}
