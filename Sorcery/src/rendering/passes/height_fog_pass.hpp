#pragma once

#include <wand/wand.hpp>


namespace sorcery::rendering {
class RenderFrame;
struct RenderSettings;
struct RenderView;


class HeightFogPass {
public:
  struct Input {
    wand::Texture const* depth_sample_tex;
    wand::Texture const* target_tex;
    wand::BufferView const* per_frame_cbv;
  };


  explicit
  HeightFogPass(wand::GraphicsDevice& device);

  auto PrepareFrame(
    RenderFrame& frame,
    RenderSettings const& settings
  ) -> void;

  // Blends the fog onto the target texture.
  auto Record(
    wand::CommandList& cmd,
    RenderView const& view,
    Input const& input
  ) const -> void;

private:
  wand::GraphicsDevice* device_;
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  DXGI_FORMAT pso_format_{DXGI_FORMAT_UNKNOWN};
};
}
