#pragma once

#include "rendering/render_view.hpp"
#include "wand/wand.hpp"

#include "rendering/view_context.hpp"


namespace sorcery::rendering {
class RenderFrame;
class TemporaryRenderTargetPool;
struct RenderSettings;
struct CommonSamplers;


class SsrPass {
public:
  struct Input {
    wand::Texture const* depth_sample_tex;
    wand::Texture const* depth_write_tex;
    wand::Texture const* color_hdr_tex;
    wand::Texture const* gbuffer1_tex;
    wand::Texture const* gbuffer2_tex;
  };


  SsrPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool);

  auto PrepareFrame(
    wand::CommandList& cmd,
    RenderFrame& frame,
    RenderSettings const& settings
  ) -> void;

  auto Record(
    wand::CommandList& cmd,
    RenderView const& view,
    RenderFrame const& frame,
    RenderSettings const& settings,
    ViewContext const& view_ctx,
    CommonSamplers const& samplers,
    Input const& input
  ) const -> void;

private:
  wand::GraphicsDevice* device_;
  TemporaryRenderTargetPool* rt_pool_;
  wand::SharedDeviceHandle<wand::PipelineState> ssr_compose_pso_;
  wand::SharedDeviceHandle<wand::PipelineState> ssr_pso_;
  DXGI_FORMAT pso_color_format_{DXGI_FORMAT_UNKNOWN};
};
}
