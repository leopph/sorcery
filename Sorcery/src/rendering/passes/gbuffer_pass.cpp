#include "gbuffer_pass.hpp"

#include "rendering/common_samplers.hpp"
#include "rendering/mesh_drawer.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/temporary_render_target_pool.hpp"
#include "rendering/shaders/shader_interop.h"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/gbuffer_velocity_as.h"
#include "rendering/shaders/generated/Debug/gbuffer_velocity_ms.h"
#include "rendering/shaders/generated/Debug/gbuffer_velocity_ps.h"
#else
#include "rendering/shaders/generated/Release/gbuffer_velocity_as.h"
#include "rendering/shaders/generated/Release/gbuffer_velocity_ms.h"
#include "rendering/shaders/generated/Release/gbuffer_velocity_ps.h"
#endif


namespace sorcery::rendering {
GbufferPass::GbufferPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool, MeshDrawer& mesh_drawer) :
  pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .ps = CD3DX12_SHADER_BYTECODE{&g_gbuffer_velocity_ps_bytes, ARRAYSIZE(g_gbuffer_velocity_ps_bytes)},
      .as = CD3DX12_SHADER_BYTECODE{&g_gbuffer_velocity_as_bytes, ARRAYSIZE(g_gbuffer_velocity_as_bytes)},
      .ms = CD3DX12_SHADER_BYTECODE{&g_gbuffer_velocity_ms_bytes, ARRAYSIZE(g_gbuffer_velocity_ms_bytes)},
      .depth_stencil_state = kDepthStencilWrite, .ds_format = kDepthFormat,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{
          .RTFormats = {kGbuffer0Format, kGbuffer1Format, kGbuffer2Format, kGbuffer3Format, kVelocityFormat},
          .NumRenderTargets = 5
        }
      }
    }, sizeof(GBufferDrawParams) / 4)
  },
  rt_pool_{&rt_pool},
  mesh_drawer_{&mesh_drawer} {}


auto GbufferPass::Record(
  wand::CommandList& cmd,
  RenderFrame const& frame,
  CommonSamplers const& samplers,
  std::span<MeshInstance const> const instances,
  PreparedCamera const& cam
) const -> Output {
  auto const rt_width = static_cast<UINT>(cam.view.viewport.Width);
  auto const rt_height = static_cast<UINT>(cam.view.viewport.Height);

  auto const gbuffer0_rt = rt_pool_->Acquire({
    .width = rt_width, .height = rt_height, .color_format = kGbuffer0Format,
    .depth_stencil_format = std::nullopt, .sample_count = 1, .debug_name = L"Camera GBuffer0 RenderTarget",
    .enable_unordered_access = false, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f}
  }, frame);

  auto const gbuffer1_rt = rt_pool_->Acquire({
    .width = rt_width, .height = rt_height, .color_format = kGbuffer1Format,
    .depth_stencil_format = std::nullopt, .sample_count = 1, .debug_name = L"Camera GBuffer1 RenderTarget",
    .enable_unordered_access = false, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f}
  }, frame);

  auto const gbuffer2_rt = rt_pool_->Acquire({
    .width = rt_width, .height = rt_height, .color_format = kGbuffer2Format,
    .depth_stencil_format = std::nullopt, .sample_count = 1, .debug_name = L"Camera GBuffer2 RenderTarget",
    .enable_unordered_access = false, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f}
  }, frame);

  auto const gbuffer3_rt = rt_pool_->Acquire({
    .width = rt_width, .height = rt_height, .color_format = kGbuffer3Format,
    .depth_stencil_format = std::nullopt, .sample_count = 1, .debug_name = L"Camera GBuffer3 RenderTarget",
    .enable_unordered_access = false, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f}
  }, frame);

  auto const velocity_rt = rt_pool_->Acquire({
    .width = rt_width, .height = rt_height, .color_format = kVelocityFormat,
    .depth_stencil_format = std::nullopt, .sample_count = 1, .debug_name = L"Camera Velocity RenderTarget",
    .enable_unordered_access = true, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f}
  }, frame);

  auto const depth_rt = rt_pool_->Acquire({
    .width = rt_width, .height = rt_height, .color_format = std::nullopt,
    .depth_stencil_format = kDepthFormat, .sample_count = 1, .debug_name = L"Camera Depth RenderTarget",
    .enable_unordered_access = false, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f},
    .depth_clear_value = DEPTH_CLEAR_VALUE
  }, frame);

  cmd.SetPipelineState(*pso_);

  auto const gbuffer_velocity_textures = std::array<wand::Texture const*, 5>{
    gbuffer0_rt->GetColorTex().get(), gbuffer1_rt->GetColorTex().get(), gbuffer2_rt->GetColorTex().get(),
    gbuffer3_rt->GetColorTex().get(), velocity_rt->GetColorTex().get()
  };

  cmd.SetRenderTargets(std::span{gbuffer_velocity_textures}, depth_rt->GetDepthStencilTex().get());

  cmd.ClearRenderTarget(*gbuffer0_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
  cmd.ClearRenderTarget(*gbuffer1_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
  cmd.ClearRenderTarget(*gbuffer2_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
  cmd.ClearRenderTarget(*gbuffer3_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
  cmd.ClearRenderTarget(*velocity_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
  cmd.ClearDepthStencil(*depth_rt->GetDepthStencilTex(), D3D12_CLEAR_FLAG_DEPTH, DEPTH_CLEAR_VALUE, 0, {});

  cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, mtl_samp_idx), samplers.af16_wrap.Get());
  cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, jitter_x), cam.jitter_ndc[0]);
  cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, jitter_y), cam.jitter_ndc[1]);
  cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, prev_jitter_x), cam.prev_jitter_ndc[0]);
  cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, prev_jitter_y), cam.prev_jitter_ndc[1]);

  mesh_drawer_->DrawMeshes(instances, cam.view, cmd);

  return Output{
    .gbuffer0 = gbuffer0_rt->GetColorTex().get(),
    .gbuffer1 = gbuffer1_rt->GetColorTex().get(),
    .gbuffer2 = gbuffer2_rt->GetColorTex().get(),
    .gbuffer3 = gbuffer3_rt->GetColorTex().get(),
    .velocity = velocity_rt->GetColorTex().get(),
    .depth = depth_rt->GetDepthStencilTex().get()
  };
}
}
