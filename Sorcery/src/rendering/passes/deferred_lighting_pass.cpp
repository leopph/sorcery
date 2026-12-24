#include "deferred_lighting_pass.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/shadow_map_config.hpp"
#include "rendering/structured_buffer.hpp"
#include "rendering/temporary_render_target_pool.hpp"
#include "sorcery/host/rendering/render_frame.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/deferred_lighting_ps.h"
#include "rendering/shaders/generated/Debug/deferred_lighting_vs.h"
#else
#include "rendering/shaders/generated/Release/deferred_lighting_ps.h"
#include "rendering/shaders/generated/Release/deferred_lighting_vs.h"
#endif


namespace sorcery::rendering {
namespace {
[[nodiscard]]
auto ToShaderLightType(LightComponent::Type const type) -> int {
  switch (type) {
    case LightComponent::Type::Directional: return LIGHT_DIRECTIONAL;
    case LightComponent::Type::Spot: return LIGHT_SPOT;
    case LightComponent::Type::Point: return LIGHT_POINT;
  }

  assert(false && "Invalid light type.");
  return LIGHT_POINT;
}


[[nodiscard]]
auto GrowCapacity(
  std::size_t const current,
  std::size_t const required
) -> std::size_t {
  auto capacity = std::max(current, 8uz);

  while (capacity < required) {
    if (capacity > std::numeric_limits<std::size_t>::max() / 2) {
      return required;
    }

    capacity *= 2;
  }

  return capacity;
}


template<typename T>
auto EnsureStructuredBufferCapacity(
  wand::GraphicsDevice& device,
  DeferredReleaseQueue& release_queue,
  wand::SharedDeviceHandle<wand::BufferView>& view,
  std::size_t const required_count
) -> void {
  if (required_count == 0) {
    return;
  }

  auto const current_capacity = view ? view->GetRegion().size / sizeof(T) : 0;

  if (current_capacity >= required_count) {
    return;
  }

  auto const new_capacity = GrowCapacity(current_capacity, required_count);

  if (new_capacity > std::numeric_limits<UINT64>::max() / sizeof(T)) {
    throw std::length_error{"Structured buffer size overflow."};
  }

  if (view) {
    release_queue.Release(view);
  }

  view = CreateStructuredBuffer<T>(device, new_capacity, true, false);
}
}


DeferredLightingPass::DeferredLightingPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool) :
  device_{&device},
  rt_pool_{&rt_pool},
  cam_lighting_data_allocators_{
    ConstantBufferAllocator<ShaderCameraLightingData>{device},
    ConstantBufferAllocator<ShaderCameraLightingData>{device}
  } {}


auto DeferredLightingPass::PrepareFrame(
  wand::CommandList& cmd,
  RenderFrame& frame,
  RenderSettings const& settings,
  std::span<LightData const> const lights,
  std::span<PreparedCamera const> const cameras,
  std::span<CameraLights const> const camera_lights,
  std::span<CameraShadows const> const camera_shadows,
  std::span<std::uint32_t const> const culled_lights,
  std::span<PreparedPositionalShadow const> const positional_shadows
) -> void {
  if (!pso_ || color_format_ != settings.color_buffer_format) {
    if (pso_) {
      frame.GetDeferredReleaseQueue().Release(pso_);
    }

    pso_ = device_->CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_deferred_lighting_vs_bytes, ARRAYSIZE(g_deferred_lighting_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_deferred_lighting_ps_bytes, ARRAYSIZE(g_deferred_lighting_ps_bytes)},
      .depth_stencil_state = kDepthStencilReadNotEqual, .ds_format = kDepthFormat,
      .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {settings.color_buffer_format}, .NumRenderTargets = 1}
      }
    }, sizeof(DeferredLightingDrawParams) / 4);

    color_format_ = settings.color_buffer_format;
  }

  shader_lights_.clear();
  shader_visible_lights_.clear();
  shader_pos_shadows_.clear();
  cam_lighting_data_cbvs_.clear();

  auto& cam_lighting_data_allocator = cam_lighting_data_allocators_[frame.GetIndex()];
  cam_lighting_data_allocator.Reset();

  for (auto const& light : lights) {
    shader_lights_.emplace_back(light.color, light.intensity, light.direction, ToShaderLightType(light.type),
      light.position, light.range, std::cos(ToRadians(light.inner_angle / 2)),
      std::cos(ToRadians(light.outer_angle / 2)));
  }

  if (!shader_lights_.empty()) {
    EnsureStructuredBufferCapacity<ShaderLight>(*device_, frame.GetDeferredReleaseQueue(), light_buf_srv_,
      shader_lights_.size());
    frame.GetUploadArena().UploadBuffer(cmd, light_buf_srv_, 0, as_bytes(std::span{shader_lights_}));
  }

  for (auto cam_idx = 0uz; cam_idx < cameras.size(); ++cam_idx) {
    auto const& this_cam_lights = camera_lights[cam_idx];
    auto const& this_cam_shadows = camera_shadows[cam_idx];

    auto const first_visible_light = static_cast<std::uint32_t>(shader_visible_lights_.size());

    for (auto j = 0u; j < this_cam_lights.light_count; ++j) {
      shader_visible_lights_.emplace_back(culled_lights[this_cam_lights.first_light + j], INVALID_IDX);
    }

    auto const visible_light_count = static_cast<std::uint32_t>(shader_visible_lights_.size() - first_visible_light);

    for (auto j = 0u; j < this_cam_shadows.pos_shadow_count; ++j) {
      auto const pos_shadow_idx = this_cam_shadows.first_pos_shadow + j;
      auto const& shadow = positional_shadows[pos_shadow_idx];

      auto const visible_light_idx = first_visible_light + shadow.local_culled_light_idx;
      shader_visible_lights_[visible_light_idx].positional_shadow_idx = pos_shadow_idx;

      auto const light_idx = shader_visible_lights_[visible_light_idx].light_idx;
      auto const& light = lights[light_idx];

      ShaderPositionalLightShadow shader_shadow{};
      shader_shadow.allocated_mask = shadow.allocated_mask;
      shader_shadow.depth_bias = light.shadow_depth_bias;
      shader_shadow.normal_bias = light.shadow_normal_bias;

      for (auto shadow_idx = 0u; shadow_idx < 6; ++shadow_idx) {
        if ((shadow.allocated_mask & (1 << shadow_idx)) != 0) {
          auto const& view = shadow.views[shadow_idx];

          Vector2 const atlas_offset{
            view.viewport.TopLeftX / static_cast<float>(kPosShadowAtlasSize),
            view.viewport.TopLeftY / static_cast<float>(kPosShadowAtlasSize),
          };

          Vector2 const atlas_scale{
            view.viewport.Width / static_cast<float>(kPosShadowAtlasSize),
            view.viewport.Height / static_cast<float>(kPosShadowAtlasSize),
          };

          shader_shadow.view_proj_matrices[shadow_idx] = view.view_proj_mtx;
          shader_shadow.atlas_offsets[shadow_idx] = atlas_offset;
          shader_shadow.atlas_scales[shadow_idx] = atlas_scale;
        }
      }

      shader_pos_shadows_.emplace_back(shader_shadow);
    }

    auto shader_lighting_data = ShaderCameraLightingData{
      .first_visible_light = first_visible_light,
      .visible_light_count = visible_light_count,
      .pad = {},
      .dir_shadow = {
        .split_distances = {},
        .view_proj_matrices = {},
        .depth_bias = {},
        .normal_bias = {},
        .light_idx = INVALID_IDX,
      }
    };

    if (this_cam_shadows.dir_shadows) {
      auto const shadow_light_idx = culled_lights[
        this_cam_lights.first_light + this_cam_shadows.dir_shadows->local_culled_light_idx];
      auto const& light = lights[shadow_light_idx];

      shader_lighting_data.dir_shadow.light_idx = shadow_light_idx;
      shader_lighting_data.dir_shadow.depth_bias = light.shadow_depth_bias;
      shader_lighting_data.dir_shadow.normal_bias = light.shadow_normal_bias;

      for (auto j = 0u; j < MAX_CASCADE_COUNT; ++j) {
        shader_lighting_data.dir_shadow.split_distances[j] = this_cam_shadows.cascades[j].farClip;
      }

      for (auto j = 0u; j < settings.shadow.cascade_count; ++j) {
        shader_lighting_data.dir_shadow.view_proj_matrices[j] = this_cam_shadows.dir_shadows->views[j].view_proj_mtx;
      }
    }

    auto const [mapped, cbv] = cam_lighting_data_allocator.Allocate();
    *mapped = shader_lighting_data;

    cam_lighting_data_cbvs_.emplace_back(cbv);
  }

  if (!shader_visible_lights_.empty()) {
    EnsureStructuredBufferCapacity<ShaderVisibleLight>(*device_, frame.GetDeferredReleaseQueue(),
      visible_light_buf_srv_, shader_visible_lights_.size());
    frame.GetUploadArena().UploadBuffer(cmd, visible_light_buf_srv_, 0, as_bytes(std::span{shader_visible_lights_}));
  }

  if (!shader_pos_shadows_.empty()) {
    EnsureStructuredBufferCapacity<ShaderPositionalLightShadow>(*device_, frame.GetDeferredReleaseQueue(),
      pos_shadow_buf_srv_, shader_pos_shadows_.size());
    frame.GetUploadArena().UploadBuffer(cmd, pos_shadow_buf_srv_, 0, as_bytes(std::span{shader_pos_shadows_}));
  }
}


auto DeferredLightingPass::Record(
  wand::CommandList& cmd,
  RenderFrame const& frame,
  CommonSamplers const& samplers,
  PreparedCamera const& cam,
  std::size_t const cam_idx,
  Input const& input
) const -> Output {
  assert(cam_idx < cam_lighting_data_cbvs_.size() && "Camera index out of range");

  cmd.SetPipelineState(*pso_);
  cmd.SetPipelineParameter(wand::ParamField<DeferredLightingDrawParams>{}, {
    .gbuffer0_idx = cmd.ReferenceShaderResource(*input.gbuffer0_tex),
    .gbuffer1_idx = cmd.ReferenceShaderResource(*input.gbuffer1_tex),
    .gbuffer2_idx = cmd.ReferenceShaderResource(*input.gbuffer2_tex),
    .gbuffer3_idx = cmd.ReferenceShaderResource(*input.gbuffer3_tex),
    .depth_tex_idx = cmd.ReferenceShaderResource(*input.depth_sample_tex),
    .ssao_tex_idx = cmd.ReferenceShaderResource(*input.ssao_tex),
    .per_view_cb_idx = cmd.ReferenceConstantBuffer(*cam.view.cb),
    .cam_light_data_buf_idx = cmd.ReferenceConstantBuffer(*cam_lighting_data_cbvs_[cam_idx]),
    .pos_shadow_buf_idx = pos_shadow_buf_srv_
                            ? cmd.ReferenceShaderResource(*pos_shadow_buf_srv_)
                            : INVALID_RES_IDX,
    .visible_light_buf_idx = visible_light_buf_srv_
                               ? cmd.ReferenceShaderResource(*visible_light_buf_srv_)
                               : INVALID_RES_IDX,
    .light_buf_idx = light_buf_srv_
                       ? cmd.ReferenceShaderResource(*light_buf_srv_)
                       : INVALID_RES_IDX,
    .pos_shadow_atlas_idx = cmd.ReferenceShaderResource(*input.pos_shadow_atlas),
    .dir_shadow_arr_idx = cmd.ReferenceShaderResource(*input.dir_shadow_map),
    .per_frame_cb_idx = cmd.ReferenceConstantBuffer(*input.per_frame_cbv),
    .irradiance_map_idx = input.irradiance_map
                            ? cmd.ReferenceShaderResource(*input.irradiance_map)
                            : INVALID_RES_IDX,
    .prefiltered_env_map_idx = input.prefiltered_env_map
                                 ? cmd.ReferenceShaderResource(*input.prefiltered_env_map)
                                 : INVALID_RES_IDX,
    .brdf_integration_map_idx = cmd.ReferenceShaderResource(*input.brdf_integration_map),
    .shadow_samp_idx = [&] {
#ifdef REVERSE_Z
      return samplers.cmp_pcf_ge.Get();
#else
      return samplers.cmp_pcf_le.Get();
#endif
    }(),
    .point_clamp_samp_idx = samplers.point_clamp.Get(),
    .bi_clamp_samp_idx = samplers.bi_clamp.Get(),
    .tri_clamp_samp_idx = samplers.tri_clamp.Get()
  });

  auto const color_hdr_rt = rt_pool_->Acquire({
    .width = static_cast<UINT>(cam.view.viewport.Width), .height = static_cast<UINT>(cam.view.viewport.Height),
    .color_format = color_format_, .depth_stencil_format = std::nullopt, .sample_count = 1,
    .debug_name = L"Camera HDR RenderTarget", .enable_unordered_access = true,
    .color_clear_value = input.background_color
  }, frame);

  cmd.SetRenderTargets(std::span{
    std::array{static_cast<wand::Texture const*>(color_hdr_rt->GetColorTex().get())}.data(), 1
  }, input.depth_write_tex);
  cmd.ClearRenderTarget(*color_hdr_rt->GetColorTex(), input.background_color, {});

  cmd.DrawInstanced(3, 1, 0, 0);

  return Output{
    .out = color_hdr_rt->GetColorTex().get()
  };
}
}
