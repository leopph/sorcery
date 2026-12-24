#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include <wand/wand.hpp>

#include "rendering/constant_buffer_allocator.hpp"
#include "rendering/prepared_frame.hpp"
#include "rendering/scene_snapshot.hpp"
#include "sorcery/rendering/config.hpp"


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
    RenderSettings const& settings,
    std::span<LightData const> lights,
    std::span<PreparedCamera const> cameras,
    std::span<CameraLights const> camera_lights,
    std::span<CameraShadows const> camera_shadows,
    std::span<std::uint32_t const> culled_lights,
    std::span<PreparedPositionalShadow const> positional_shadows
  ) -> void;

  [[nodiscard]]
  auto Record(
    wand::CommandList& cmd,
    RenderFrame const& frame,
    CommonSamplers const& samplers,
    PreparedCamera const& cam,
    std::size_t cam_idx,
    Input const& input
  ) const -> Output;

private:
  wand::GraphicsDevice* device_;
  TemporaryRenderTargetPool* rt_pool_;

  std::vector<ShaderLight> shader_lights_;
  std::vector<ShaderVisibleLight> shader_visible_lights_;
  std::vector<ShaderPositionalLightShadow> shader_pos_shadows_;

  std::array<ConstantBufferAllocator<ShaderCameraLightingData>, kFramesInFlight> cam_lighting_data_allocators_;

  std::vector<wand::BufferView const*> cam_lighting_data_cbvs_;

  wand::SharedDeviceHandle<wand::BufferView> light_buf_srv_;
  wand::SharedDeviceHandle<wand::BufferView> visible_light_buf_srv_;
  wand::SharedDeviceHandle<wand::BufferView> pos_shadow_buf_srv_;

  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  DXGI_FORMAT color_format_{DXGI_FORMAT_UNKNOWN};
};
}
