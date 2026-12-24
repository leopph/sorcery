#include "shadow_pass.hpp"

#include "rendering/common_samplers.hpp"
#include "rendering/mesh_drawer.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/shadow_map_config.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/depth_only_as.h"
#include "rendering/shaders/generated/Debug/depth_only_ms.h"
#include "rendering/shaders/generated/Debug/depth_only_ps.h"
#else
#include "rendering/shaders/generated/Release/depth_only_as.h"
#include "rendering/shaders/generated/Release/depth_only_ms.h"
#include "rendering/shaders/generated/Release/depth_only_ps.h"
#endif


namespace sorcery::rendering {
ShadowPass::ShadowPass(wand::GraphicsDevice& device, MeshDrawer& mesh_drawer) :
  pso_{
    [&] {
#ifdef REVERSE_Z
      auto constexpr depth_bias_multiplier = -1;
#else
      auto constexpr depth_bias_multiplier = 1;
#endif

      return device.CreatePipelineState(wand::PipelineDesc{
        .ps = CD3DX12_SHADER_BYTECODE{&g_depth_only_ps_bytes, ARRAYSIZE(g_depth_only_ps_bytes)},
        .as = CD3DX12_SHADER_BYTECODE{&g_depth_only_as_bytes, ARRAYSIZE(g_depth_only_as_bytes)},
        .ms = CD3DX12_SHADER_BYTECODE{&g_depth_only_ms_bytes, ARRAYSIZE(g_depth_only_ms_bytes)},
        .depth_stencil_state = kDepthStencilWrite, .ds_format = kDepthFormat,
        .rasterizer_state = CD3DX12_RASTERIZER_DESC{
          D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_BACK, FALSE, depth_bias_multiplier * 1, 0.F,
          depth_bias_multiplier * 2.5F,
          TRUE, FALSE, FALSE, 0, D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF
        }
      }, sizeof(DepthOnlyDrawParams) / 4);
    }()
  },
  mesh_drawer_{&mesh_drawer},
  dir_shadow_map_arr_{std::make_unique<ShadowMapArray>(&device, kDepthFormat, kDirShadowMapSize,MAX_CASCADE_COUNT)},
  pos_shadow_atlas_{std::make_unique<ShadowAtlas>(&device, kDepthFormat, kPosShadowAtlasSize)} {
  dir_shadow_map_arr_->GetTex()->SetDebugName(L"Directional Shadow Map Array");
  pos_shadow_atlas_->GetTex()->SetDebugName(L"Positional Shadow Atlas");
}


auto ShadowPass::Record(
  wand::CommandList& cmd,
  CommonSamplers const& samplers,
  std::span<MeshInstance const> const instances,
  CameraShadows const& cam_shadows,
  std::uint32_t const cascade_count,
  std::span<PreparedPositionalShadow const> const pos_shadows
) const -> Output {
  if (cam_shadows.dir_shadows) {
    RecordDirectionalShadows(cmd, samplers, instances, *cam_shadows.dir_shadows, cascade_count);
  }

  auto const cam_pos_shadows = std::span{pos_shadows}.subspan(cam_shadows.first_pos_shadow,
    cam_shadows.pos_shadow_count);
  RecordPositionalShadows(cmd, samplers, instances, cam_pos_shadows);

  return Output{
    .dir_shadow_map_array = dir_shadow_map_arr_->GetTex().get(),
    .pos_shadow_atlas = pos_shadow_atlas_->GetTex().get()
  };
}


auto ShadowPass::RecordDirectionalShadows(
  wand::CommandList& cmd,
  CommonSamplers const& samplers,
  std::span<MeshInstance const> const instances,
  PreparedDirectionalShadows const& shadows,
  std::uint32_t const cascade_count
) const -> void {
  cmd.SetPipelineState(*pso_);
  cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, samp_idx), samplers.af16_wrap.Get());
  cmd.SetRenderTargets({}, dir_shadow_map_arr_->GetTex().get());
  cmd.ClearDepthStencil(*dir_shadow_map_arr_->GetTex(), D3D12_CLEAR_FLAG_DEPTH, DEPTH_CLEAR_VALUE, 0, {});

  for (auto i = 0u; i < cascade_count; ++i) {
    RecordShadowPass(instances, shadows.views[i], i, cmd);
  }
}


auto ShadowPass::RecordPositionalShadows(
  wand::CommandList& cmd,
  CommonSamplers const& samplers,
  std::span<MeshInstance const> const instances,
  std::span<PreparedPositionalShadow const> const shadows
) const -> void {
  cmd.SetPipelineState(*pso_);
  cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, samp_idx), samplers.af16_wrap.Get());
  cmd.SetRenderTargets({}, pos_shadow_atlas_->GetTex().get());
  cmd.ClearDepthStencil(*pos_shadow_atlas_->GetTex(), D3D12_CLEAR_FLAG_DEPTH, DEPTH_CLEAR_VALUE, 0, {});

  for (auto const& shadow : shadows) {
    for (auto shadow_idx = 0u; shadow_idx < 6; shadow_idx++) {
      if ((shadow.allocated_mask & (1 << shadow_idx)) != 0) {
        RecordShadowPass(instances, shadow.views[shadow_idx], 0, cmd);
      }
    }
  }
}


auto ShadowPass::RecordShadowPass(
  std::span<MeshInstance const> const instances,
  RenderView const& view,
  std::uint32_t const rt_idx,
  wand::CommandList& cmd
) const -> void {
  cmd.SetViewports(std::span{&view.viewport, 1});
  cmd.SetScissorRects(std::span{&view.scissor, 1});

  cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, rt_idx), rt_idx);
  mesh_drawer_->DrawMeshes(instances, view, cmd);
}
}
