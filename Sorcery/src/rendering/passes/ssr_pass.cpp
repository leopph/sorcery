#include "ssr_pass.hpp"

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/render_view.hpp"
#include "rendering/temporary_render_target_pool.hpp"
#include "sorcery/host/rendering/render_frame.hpp"


#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/ssr_compose_ps.h"
#include "rendering/shaders/generated/Debug/ssr_ps.h"
#include "rendering/shaders/generated/Debug/ssr_vs.h"
#else
#include "rendering/shaders/generated/Release/ssr_compose_ps.h"
#include "rendering/shaders/generated/Release/ssr_ps.h"
#include "rendering/shaders/generated/Release/ssr_vs.h"
#endif


namespace sorcery::rendering {
SsrPass::SsrPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool) :
  device_{&device},
  rt_pool_{&rt_pool} {}


auto SsrPass::PrepareFrame(
  wand::CommandList& cmd,
  RenderFrame& frame,
  RenderSettings const& settings
) -> void {
  if (!ssr_compose_pso_ || pso_color_format_ != settings.color_buffer_format) {
    if (ssr_compose_pso_) {
      frame.GetDeferredReleaseQueue().Release(ssr_compose_pso_);
    }

    ssr_compose_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_ssr_vs_bytes, ARRAYSIZE(g_ssr_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_ssr_compose_ps_bytes, ARRAYSIZE(g_ssr_compose_ps_bytes)},
      .depth_stencil_state = kDepthStencilDisabled,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {settings.color_buffer_format}, .NumRenderTargets = 1}
      }
    }, sizeof(SsrComposeDrawParams) / 4);
  }

  if (!ssr_pso_ || pso_color_format_ != settings.color_buffer_format) {
    if (ssr_pso_) {
      frame.GetDeferredReleaseQueue().Release(ssr_pso_);
    }

    ssr_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_ssr_vs_bytes, ARRAYSIZE(g_ssr_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_ssr_ps_bytes, ARRAYSIZE(g_ssr_ps_bytes)},
      .depth_stencil_state = kDepthStencilReadNotEqual, .ds_format = kDepthFormat,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {settings.color_buffer_format}, .NumRenderTargets = 1}
      }
    }, sizeof(SsrDrawParams) / 4);
  }

  pso_color_format_ = settings.color_buffer_format;
}


auto SsrPass::Record(
  wand::CommandList& cmd,
  RenderView const& view,
  RenderFrame const& frame,
  RenderSettings const& settings,
  CommonSamplers const& samplers,
  Input const& input
) const -> void {
  cmd.SetPipelineState(*ssr_pso_);
  cmd.SetPipelineParameter(wand::ParamField<SsrDrawParams>{}, {
    .depth_tex_idx = cmd.ReferenceShaderResource(*input.depth_sample_tex),
    .lit_scene_tex_idx = cmd.ReferenceShaderResource(*input.color_hdr_tex),
    .gbuffer1_tex_idx = cmd.ReferenceShaderResource(*input.gbuffer1_tex),
    .gbuffer2_tex_idx = cmd.ReferenceShaderResource(*input.gbuffer2_tex),
    .point_clamp_samp_idx = samplers.point_clamp.Get(),
    .per_view_cb_idx = cmd.ReferenceConstantBuffer(*view.cb),
    .max_roughness = settings.ssr.max_roughness,
    .thickness_vs = settings.ssr.thickness_vs,
    .stride = settings.ssr.stride,
    .max_trace_dist_vs = settings.ssr.max_trace_dist_vs,
    .ray_start_bias_vs = settings.ssr.ray_start_bias_vs
  });

  auto const ssr_rt_desc = RenderTarget::Desc{
    .width = static_cast<UINT>(view.viewport.Width), .height = static_cast<UINT>(view.viewport.Height),
    .color_format = settings.color_buffer_format, .depth_stencil_format = std::nullopt, .sample_count = 1,
    .debug_name = L"SSR RT", .enable_unordered_access = false, .color_clear_value = std::array{0.0f, 0.0f, 0.0f, 1.0f}
  };

  auto const ssr_rt = rt_pool_->Acquire(ssr_rt_desc, frame);

  cmd.SetRenderTargets(std::span{
    std::array{static_cast<wand::Texture const*>(ssr_rt->GetColorTex().get())}.data(), 1
  }, input.depth_write_tex);
  cmd.ClearRenderTarget(*ssr_rt->GetColorTex(), ssr_rt_desc.color_clear_value, {});

  cmd.DrawInstanced(3, 1, 0, 0);

  cmd.SetPipelineState(*ssr_compose_pso_);
  cmd.SetPipelineParameter(wand::ParamField<SsrComposeDrawParams>{}, {
    .lit_scene_tex_idx = cmd.ReferenceShaderResource(*input.color_hdr_tex),
    .ssr_tex_idx = cmd.ReferenceShaderResource(*ssr_rt->GetColorTex()),
    .point_clamp_samp_idx = samplers.point_clamp.Get()
  });

  auto const ssr_compose_rt_desc = RenderTarget::Desc{
    .width = static_cast<UINT>(view.viewport.Width), .height = static_cast<UINT>(view.viewport.Height),
    .color_format = settings.color_buffer_format, .depth_stencil_format = std::nullopt, .sample_count = 1,
    .debug_name = L"SSR Compose RT", .enable_unordered_access = false,
    .color_clear_value = std::array{0.0f, 0.0f, 0.0f, 1.0f}
  };

  auto const ssr_compose_rt = rt_pool_->Acquire(ssr_compose_rt_desc, frame);
  cmd.SetRenderTargets(std::span{
    std::array{static_cast<wand::Texture const*>(ssr_compose_rt->GetColorTex().get())}.data(), 1
  }, nullptr);
  cmd.ClearRenderTarget(*ssr_compose_rt->GetColorTex(), ssr_compose_rt_desc.color_clear_value, {});

  cmd.DrawInstanced(3, 1, 0, 0);

  cmd.CopyTexture(*input.color_hdr_tex, *ssr_compose_rt->GetColorTex());
}
}
