#include "skybox_pass.hpp"

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/view_context.hpp"
#include "sorcery/host/rendering/render_frame.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/skybox_ps.h"
#include "rendering/shaders/generated/Debug/skybox_vs.h"
#else
#include "rendering/shaders/generated/Release/skybox_ps.h"
#include "rendering/shaders/generated/Release/skybox_vs.h"
#endif


namespace sorcery::rendering {
SkyboxPass::SkyboxPass(wand::GraphicsDevice& device) :
  device_{&device} {}


auto SkyboxPass::PrepareFrame(RenderFrame& frame, RenderSettings const& settings) -> void {
  if (!pso_ || pso_format_ != settings.color_buffer_format) {
    if (pso_) {
      frame.GetDeferredReleaseQueue().Release(pso_);
    }

    pso_ = device_->CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_skybox_vs_bytes, ARRAYSIZE(g_skybox_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_skybox_ps_bytes, ARRAYSIZE(g_skybox_ps_bytes)},
      .depth_stencil_state = kDepthStencilWrite, .ds_format = kDepthFormat,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {settings.color_buffer_format}, .NumRenderTargets = 1}
      }
    }, sizeof(SkyboxDrawParams) / 4);

    pso_format_ = settings.color_buffer_format;
  }
}


auto SkyboxPass::Record(
  wand::CommandList& cmd,
  RenderView const& view,
  ViewContext const& view_ctx,
  CommonSamplers const& samplers,
  Input const& input
) const -> void {
  cmd.SetPipelineState(*pso_);
  cmd.SetRenderTargets(std::span{&input.target_tex, 1}, input.depth_write_tex);

  cmd.SetPipelineParameter(wand::ParamField<SkyboxDrawParams>{}, {
    .per_frame_cb_idx = cmd.ReferenceConstantBuffer(*view_ctx.per_frame_cb),
    .per_view_cb_idx = cmd.ReferenceConstantBuffer(*view.cb),
    .cubemap_idx = cmd.ReferenceShaderResource(*input.env_map),
    .samp_idx = samplers.af16_clamp.Get()
  });

  cmd.DrawInstanced(3, 1, 0, 0);
}
}
