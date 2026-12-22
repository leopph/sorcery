#include "taa_pass.hpp"

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/prepared_frame.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/temporary_render_target_pool.hpp"
#include "rendering/view_context.hpp"
#include "rendering/shaders/shader_interop.h"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/taa_resolve_ps.h"
#include "rendering/shaders/generated/Debug/taa_resolve_vs.h"
#else
#include "rendering/shaders/generated/Release/taa_resolve_ps.h"
#include "rendering/shaders/generated/Release/taa_resolve_vs.h"
#endif


namespace sorcery::rendering {
TaaPass::TaaPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool) :
  rt_pool_{&rt_pool},
  pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_taa_resolve_vs_bytes, ARRAYSIZE(g_taa_resolve_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_taa_resolve_ps_bytes, ARRAYSIZE(g_taa_resolve_ps_bytes)},
      .depth_stencil_state = kDepthStencilDisabled,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {kTaaHistoryFormat}, .NumRenderTargets = 1}
      }
    }, sizeof(TaaResolveDrawParams) / 4)
  } {}


auto TaaPass::Record(
  wand::CommandList& cmd,
  RenderFrame const& frame,
  ViewContext const& view_ctx,
  CommonSamplers const& samplers,
  Input const& input
) -> Output {
  auto has_history_tex = input.cam->taa_history_rt != nullptr;

  auto const history_tex = has_history_tex ? input.cam->taa_history_rt->GetColorTex().get() : input.color_hdr_tex;
  auto const& history_tex_desc = history_tex->GetDesc();

  auto const taa_rt = rt_pool_->Acquire(RenderTarget::Desc{
    .width = history_tex_desc.width,
    .height = history_tex_desc.height,
    .color_format = kTaaHistoryFormat,
    .depth_stencil_format = std::nullopt,
    .sample_count = 1,
    .debug_name = L"TAA Resolve RT",
    .enable_unordered_access = false,
    .color_clear_value = std::array{0.0f, 0.0f, 0.0f, 1.0f}
  }, frame);

  cmd.SetPipelineState(*pso_);
  cmd.SetRenderTargets(std::array{static_cast<wand::Texture const*>(taa_rt->GetColorTex().get())}, nullptr);

  cmd.SetShaderResource(WAND_PARAM(TaaResolveDrawParams, color_tex_idx), *input.color_hdr_tex);
  cmd.SetShaderResource(WAND_PARAM(TaaResolveDrawParams, accum_tex_idx), *history_tex);
  cmd.SetShaderResource(WAND_PARAM(TaaResolveDrawParams, depth_tex_idx), *input.depth_sample_tex);
  cmd.SetShaderResource(WAND_PARAM(TaaResolveDrawParams, velocity_tex_idx), *input.velocity_tex);
  cmd.SetPipelineParameter(WAND_PARAM(TaaResolveDrawParams, linear_samp_idx), samplers.bi_clamp.Get());
  cmd.SetPipelineParameter(WAND_PARAM(TaaResolveDrawParams, jitter_x), input.cam->jitter_ndc[0]);
  cmd.SetPipelineParameter(WAND_PARAM(TaaResolveDrawParams, jitter_y), input.cam->jitter_ndc[1]);
  cmd.SetPipelineParameter(WAND_PARAM(TaaResolveDrawParams, reset_history), input.cam->history_valid ? 0u : 1u);

  cmd.ClearRenderTarget(*taa_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 1.0f}, {});
  cmd.DrawInstanced(3, 1, 0, 0);

  if (has_history_tex) {
    cmd.CopyTexture(*history_tex, *taa_rt->GetColorTex());
  }

  return {.out = has_history_tex ? history_tex : taa_rt->GetColorTex().get()};
}
}
