#pragma once

#include <memory>

#include "wand/wand.hpp"


namespace sorcery::rendering {
class RenderFrame;
struct ViewContext;
class TemporaryRenderTargetPool;
struct PreparedCamera;
struct CommonSamplers;


class TaaPass {
public:
  struct Input {
    wand::Texture* color_hdr_tex;
    wand::Texture* depth_sample_tex;
    wand::Texture* velocity_tex;
    PreparedCamera const* cam;
  };


  struct Output {
    wand::Texture* out;
  };


  TaaPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool);


  [[nodiscard]]
  auto Record(
    wand::CommandList& cmd,
    RenderFrame const& frame,
    ViewContext const& view_ctx,
    CommonSamplers const& samplers,
    Input const& input
  ) -> Output;

private:
  TemporaryRenderTargetPool* rt_pool_;
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
};
}
