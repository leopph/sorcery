#pragma once

#include <array>

#include <wand/wand.hpp>

#include "rendering/prepared_frame.hpp"


namespace sorcery::rendering {
class RenderFrame;
struct CommonSamplers;
class TemporaryRenderTargetPool;
struct RenderSettings;


class DeferredLightingPass {
public:
  struct Input {
    wand::Texture const* gbuffer0_tex;
    wand::Texture const* gbuffer1_tex;
    wand::Texture const* gbuffer2_tex;
    wand::Texture const* gbuffer3_tex;
    wand::Texture const* depth_sample_tex;
    wand::Texture const* depth_write_tex;
    wand::Texture const* ssao_tex;
    wand::BufferView const* cam_light_data_buf_cbv;
    wand::BufferView const* pos_shadow_buf_srv;
    wand::BufferView const* visible_light_buf_srv;
    wand::BufferView const* light_buf_srv;
    wand::Texture const* dir_shadow_map;
    wand::Texture const* pos_shadow_atlas;
    wand::BufferView const* per_frame_cbv;
    wand::Texture const* irradiance_map;
    wand::Texture const* prefiltered_env_map;
    wand::Texture const* brdf_integration_map;
    std::array<float, 4> background_color;
  };


  struct Output {
    wand::Texture const* out;
  };


  DeferredLightingPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool);

  auto PrepareFrame(
    wand::CommandList& cmd,
    RenderFrame& frame,
    RenderSettings const& settings
  ) -> void;

  [[nodiscard]]
  auto Record(
    wand::CommandList& cmd,
    RenderFrame const& frame,
    CommonSamplers const& samplers,
    PreparedCamera const& cam,
    Input const& input
  ) const -> Output;

private:
  wand::GraphicsDevice* device_;
  TemporaryRenderTargetPool* rt_pool_;
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  DXGI_FORMAT color_format_{DXGI_FORMAT_UNKNOWN};
};
}
