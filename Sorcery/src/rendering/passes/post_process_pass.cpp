#include "post_process_pass.hpp"

#include <span>

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/render_view.hpp"
#include "sorcery/rendering/render_target.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/post_process_ps.h"
#include "rendering/shaders/generated/Debug/post_process_vs.h"
#else
#include "rendering/shaders/generated/Release/post_process_ps.h"
#include "rendering/shaders/generated/Release/post_process_vs.h"
#endif

namespace sorcery::rendering {
PostProcessPass::PostProcessPass(wand::GraphicsDevice& device) :
  pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_post_process_vs_bytes, ARRAYSIZE(g_post_process_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_post_process_ps_bytes, ARRAYSIZE(g_post_process_ps_bytes)},
      .depth_stencil_state = kDepthStencilDisabled,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {kSdrTargetFormat}, .NumRenderTargets = 1}
      },
    }, sizeof(PostProcessDrawParams) / 4)
  } {}


auto PostProcessPass::Record(
  wand::CommandList& cmd,
  RenderView const& view,
  CommonSamplers const& samplers,
  RenderSettings const& settings,
  Input const& input
) const -> void {
  cmd.SetViewports(std::span{&view.viewport, 1});
  cmd.SetScissorRects(std::span{&view.scissor, 1});

  cmd.SetPipelineState(*pso_);
  cmd.SetPipelineParameter(wand::ParamField<PostProcessDrawParams>{}, {
    .in_tex_idx = cmd.ReferenceShaderResource(*input.in_tex),
    .inv_gamma = 1.0f / settings.gamma,
    .bi_clamp_samp_idx = samplers.bi_clamp.Get()
  });

  cmd.SetRenderTargets(std::span{&input.out_tex, 1}, nullptr);
  cmd.DrawInstanced(3, 1, 0, 0);
}
}
