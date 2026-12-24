#include "deferred_lighting_pass.hpp"

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/temporary_render_target_pool.hpp"
#include "sorcery/host/rendering/render_frame.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/deferred_lighting_ps.h"
#include "rendering/shaders/generated/Debug/deferred_lighting_vs.h"
#else
#include "rendering/shaders/generated/Release/deferred_lighting_ps.h"
#include "rendering/shaders/generated/Release/deferred_lighting_vs.h"
#endif


namespace sorcery::rendering {
DeferredLightingPass::DeferredLightingPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool) :
  device_{&device},
  rt_pool_{&rt_pool} {}


auto DeferredLightingPass::PrepareFrame(
  wand::CommandList& cmd,
  RenderFrame& frame,
  RenderSettings const& settings
) -> void {
  if (!pso_ || color_format_ != settings.color_buffer_format) {
    if (pso_) {
      frame.GetDeferredReleaseQueue().Release(pso_);
    }

    pso_ = device_->CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_deferred_lighting_vs_bytes, ARRAYSIZE(g_deferred_lighting_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_deferred_lighting_ps_bytes, ARRAYSIZE(g_deferred_lighting_ps_bytes)},
      .depth_stencil_state = kDepthStencilReadNotEqual, .ds_format = kDepthFormat,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {settings.color_buffer_format}, .NumRenderTargets = 1}
      }
    }, sizeof(DeferredLightingDrawParams) / 4);

    color_format_ = settings.color_buffer_format;
  }
}


auto DeferredLightingPass::Record(
  wand::CommandList& cmd,
  RenderFrame const& frame,
  CommonSamplers const& samplers,
  PreparedCamera const& cam,
  Input const& input
) const -> Output {
  cmd.SetPipelineState(*pso_);
  cmd.SetPipelineParameter(wand::ParamField<DeferredLightingDrawParams>{}, {
    .gbuffer0_idx = cmd.ReferenceShaderResource(*input.gbuffer0_tex),
    .gbuffer1_idx = cmd.ReferenceShaderResource(*input.gbuffer1_tex),
    .gbuffer2_idx = cmd.ReferenceShaderResource(*input.gbuffer2_tex),
    .gbuffer3_idx = cmd.ReferenceShaderResource(*input.gbuffer3_tex),
    .depth_tex_idx = cmd.ReferenceShaderResource(*input.depth_sample_tex),
    .ssao_tex_idx = cmd.ReferenceShaderResource(*input.ssao_tex),
    .per_view_cb_idx = cmd.ReferenceConstantBuffer(*cam.view.cb),
    .cam_light_data_buf_idx = cmd.ReferenceConstantBuffer(*input.cam_light_data_buf_cbv),
    .pos_shadow_buf_idx = input.pos_shadow_buf_srv
                            ? cmd.ReferenceShaderResource(*input.pos_shadow_buf_srv)
                            : INVALID_RES_IDX,
    .visible_light_buf_idx = input.visible_light_buf_srv
                               ? cmd.ReferenceShaderResource(*input.visible_light_buf_srv)
                               : INVALID_RES_IDX,
    .light_buf_idx = input.light_buf_srv
                       ? cmd.ReferenceShaderResource(*input.light_buf_srv)
                       : INVALID_RES_IDX,
    .pos_shadow_atlas_idx = cmd.ReferenceShaderResource(*input.pos_shadow_atlas),
    .dir_shadow_arr_idx = cmd.ReferenceShaderResource(*input.dir_shadow_map),
    .per_frame_cb_idx = cmd.ReferenceConstantBuffer(*input.per_frame_cbv),
    .irradiance_map_idx = input.irradiance_map
                            ? cmd.ReferenceShaderResource(*input.irradiance_map)
                            : INVALID_RES_IDX,
    .prefiltered_env_map_idx = input.prefiltered_env_map
                                 ? cmd.ReferenceShaderResource(*input.prefiltered_env_map)
                                 : INVALID_RES_IDX,
    .brdf_integration_map_idx = cmd.ReferenceShaderResource(*input.brdf_integration_map),
    .shadow_samp_idx = [&] {
#ifdef REVERSE_Z
      return samplers.cmp_pcf_ge.Get();
#else
      return samplers.cmp_pcf_le.Get();
#endif
    }(),
    .point_clamp_samp_idx = samplers.point_clamp.Get(),
    .bi_clamp_samp_idx = samplers.bi_clamp.Get(),
    .tri_clamp_samp_idx = samplers.tri_clamp.Get()
  });

  auto const color_hdr_rt = rt_pool_->Acquire({
    .width = static_cast<UINT>(cam.view.viewport.Width), .height = static_cast<UINT>(cam.view.viewport.Height),
    .color_format = color_format_, .depth_stencil_format = std::nullopt, .sample_count = 1,
    .debug_name = L"Camera HDR RenderTarget", .enable_unordered_access = true,
    .color_clear_value = input.background_color
  }, frame);

  cmd.SetRenderTargets(std::span{
    std::array{static_cast<wand::Texture const*>(color_hdr_rt->GetColorTex().get())}.data(), 1
  }, input.depth_write_tex);
  cmd.ClearRenderTarget(*color_hdr_rt->GetColorTex(), input.background_color, {});

  cmd.DrawInstanced(3, 1, 0, 0);

  return Output{
    .out = color_hdr_rt->GetColorTex().get()
  };
}
}
