#pragma once

#include <wand/wand.hpp>


namespace sorcery::rendering {
struct RenderView;
struct CommonSamplers;
struct RenderSettings;


class PostProcessPass {
public:
  struct Input {
    wand::Texture const* in_tex;
    wand::Texture const* out_tex;
  };


  explicit
  PostProcessPass(wand::GraphicsDevice& device);

  auto Record(
    wand::CommandList& cmd,
    RenderView const& view,
    CommonSamplers const& samplers,
    RenderSettings const& settings,
    Input const& input
  ) const -> void;

private:
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
};
}
