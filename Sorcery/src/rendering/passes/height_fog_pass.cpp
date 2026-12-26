#include "height_fog_pass.hpp"

#include "rendering/pipeline_presets.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/render_view.hpp"
#include "sorcery/host/rendering/render_frame.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/height_fog_ps.h"
#include "rendering/shaders/generated/Debug/height_fog_vs.h"
#else
#include "rendering/shaders/generated/Release/height_fog_ps.h"
#include "rendering/shaders/generated/Release/height_fog_vs.h"
#endif


namespace sorcery::rendering {
namespace {
// result = fog color + scene color * fog alpha, where alpha is the transmittance
[[nodiscard]]
auto MakeFogBlendDesc() -> CD3DX12_BLEND_DESC {
  auto ret = CD3DX12_BLEND_DESC{D3D12_DEFAULT};
  ret.RenderTarget[0] = D3D12_RENDER_TARGET_BLEND_DESC{
    .BlendEnable = TRUE,
    .LogicOpEnable = FALSE,
    .SrcBlend = D3D12_BLEND_ONE,
    .DestBlend = D3D12_BLEND_SRC_ALPHA,
    .BlendOp = D3D12_BLEND_OP_ADD,
    .SrcBlendAlpha = D3D12_BLEND_ZERO,
    .DestBlendAlpha = D3D12_BLEND_ONE,
    .BlendOpAlpha = D3D12_BLEND_OP_ADD,
    .LogicOp = D3D12_LOGIC_OP_NOOP,
    .RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL
  };
  return ret;
}
}


HeightFogPass::HeightFogPass(wand::GraphicsDevice& device) :
  device_{&device} {}


auto HeightFogPass::PrepareFrame(RenderFrame& frame, RenderSettings const& settings) -> void {
  if (!pso_ || pso_format_ != settings.color_buffer_format) {
    if (pso_) {
      frame.GetDeferredReleaseQueue().Release(pso_);
    }

    pso_ = device_->CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_height_fog_vs_bytes, ARRAYSIZE(g_height_fog_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_height_fog_ps_bytes, ARRAYSIZE(g_height_fog_ps_bytes)},
      .blend_state = MakeFogBlendDesc(),
      .depth_stencil_state = kDepthStencilDisabled,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {settings.color_buffer_format}, .NumRenderTargets = 1}
      }
    }, sizeof(HeightFogDrawParams) / 4);

    pso_format_ = settings.color_buffer_format;
  }
}


auto HeightFogPass::Record(
  wand::CommandList& cmd,
  RenderView const& view,
  Input const& input
) const -> void {
  cmd.SetPipelineState(*pso_);
  cmd.SetRenderTargets(std::span{&input.target_tex, 1}, nullptr);

  cmd.SetPipelineParameter(wand::ParamField<HeightFogDrawParams>{}, {
    .per_frame_cb_idx = cmd.ReferenceConstantBuffer(*input.per_frame_cbv),
    .per_view_cb_idx = cmd.ReferenceConstantBuffer(*view.cb),
    .depth_tex_idx = cmd.ReferenceShaderResource(*input.depth_sample_tex)
  });

  cmd.DrawInstanced(3, 1, 0, 0);
}
}
