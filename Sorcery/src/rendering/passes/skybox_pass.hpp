#pragma once

#include "wand/wand.hpp"


namespace sorcery::rendering {
class RenderFrame;
struct RenderSettings;
struct ViewContext;
struct CommonSamplers;


class SkyboxPass {
public:
  struct Input {
    wand::Texture const* env_map;
    wand::Texture const* depth_write_tex;
    wand::Texture const* target_tex;
  };


  explicit
  SkyboxPass(wand::GraphicsDevice& device);

  auto PrepareFrame(
    RenderFrame& frame,
    RenderSettings const& settings
  ) -> void;

  auto Record(
    wand::CommandList& cmd,
    ViewContext const& view_ctx,
    CommonSamplers const& samplers,
    Input const& input
  ) const -> void;

private:
  wand::GraphicsDevice* device_;
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  DXGI_FORMAT pso_format_{DXGI_FORMAT_UNKNOWN};
};
}
