#pragma once

#include <wand/wand.hpp>


namespace sorcery::rendering {
class RenderFrame;
struct RenderSettings;
struct CommonSamplers;
struct RenderView;


class SkyboxPass {
public:
  struct Input {
    wand::Texture const* env_map;
    wand::Texture const* depth_write_tex;
    wand::Texture const* target_tex;
    wand::BufferView const* per_frame_cbv;
  };


  explicit
  SkyboxPass(wand::GraphicsDevice& device);

  auto PrepareFrame(
    RenderFrame& frame,
    RenderSettings const& settings
  ) -> void;

  auto Record(
    wand::CommandList& cmd,
    RenderView const& view,
    CommonSamplers const& samplers,
    Input const& input
  ) const -> void;

private:
  wand::GraphicsDevice* device_;
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  DXGI_FORMAT pso_format_{DXGI_FORMAT_UNKNOWN};
};
}
