#include "rendering/scene_renderer.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <ranges>
#include <stdexcept>
#include <type_traits>

#include "random.hpp"
#include "render_material.hpp"
#include "render_mesh.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/projection_utils.hpp"
#include "rendering/ShadowCascadeBoundary.hpp"
#include "rendering/view_context.hpp"
#include "rendering/resolvers/mesh_resolver.hpp"
#include "rendering/shaders/shader_interop.h"
#include "rendering/shaders/shadow_filtering_modes.h"
#include "sorcery/host/app.hpp"
#include "sorcery/host/assets/asset_manager.hpp"
#include "sorcery/host/rendering/render_world.hpp"
#include "sorcery/host/rendering/texture_resolver.hpp"
#include "sorcery/scene/Entity.hpp"
#include "sorcery/scene/environment_component.hpp"
#include "sorcery/scene/TransformComponent.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/brdf_integration_ps.h"
#include "rendering/shaders/generated/Debug/brdf_integration_vs.h"
#include "rendering/shaders/generated/Debug/deferred_lighting_ps.h"
#include "rendering/shaders/generated/Debug/deferred_lighting_vs.h"
#include "rendering/shaders/generated/Debug/depth_only_as.h"
#include "rendering/shaders/generated/Debug/depth_only_ms.h"
#include "rendering/shaders/generated/Debug/depth_only_ps.h"
#include "rendering/shaders/generated/Debug/depth_resolve_cs.h"
#include "rendering/shaders/generated/Debug/envmap_prefilter_ms.h"
#include "rendering/shaders/generated/Debug/envmap_prefilter_ps.h"
#include "rendering/shaders/generated/Debug/gbuffer_velocity_as.h"
#include "rendering/shaders/generated/Debug/gbuffer_velocity_ms.h"
#include "rendering/shaders/generated/Debug/gbuffer_velocity_ps.h"
#include "rendering/shaders/generated/Debug/gizmos_line_vs.h"
#include "rendering/shaders/generated/Debug/gizmos_ps.h"
#include "rendering/shaders/generated/Debug/irradiance_ms.h"
#include "rendering/shaders/generated/Debug/irradiance_ps.h"
#include "rendering/shaders/generated/Debug/post_process_ps.h"
#include "rendering/shaders/generated/Debug/post_process_vs.h"
#include "rendering/shaders/generated/Debug/skybox_ms.h"
#include "rendering/shaders/generated/Debug/skybox_ps.h"
#else
#include "rendering/shaders/generated/Release//envmap_prefilter_ms.h"
#include "rendering/shaders/generated/Release//envmap_prefilter_ps.h"
#include "rendering/shaders/generated/Release/brdf_integration_ps.h"
#include "rendering/shaders/generated/Release/brdf_integration_vs.h"
#include "rendering/shaders/generated/Release/deferred_lighting_ps.h"
#include "rendering/shaders/generated/Release/deferred_lighting_vs.h"
#include "rendering/shaders/generated/Release/depth_only_as.h"
#include "rendering/shaders/generated/Release/depth_only_ms.h"
#include "rendering/shaders/generated/Release/depth_only_ps.h"
#include "rendering/shaders/generated/Release/depth_resolve_cs.h"
#include "rendering/shaders/generated/Release/gbuffer_velocity_as.h"
#include "rendering/shaders/generated/Release/gbuffer_velocity_ms.h"
#include "rendering/shaders/generated/Release/gbuffer_velocity_ps.h"
#include "rendering/shaders/generated/Release/gizmos_line_vs.h"
#include "rendering/shaders/generated/Release/gizmos_ps.h"
#include "rendering/shaders/generated/Release/irradiance_ms.h"
#include "rendering/shaders/generated/Release/irradiance_ps.h"
#include "rendering/shaders/generated/Release/post_process_ps.h"
#include "rendering/shaders/generated/Release/post_process_vs.h"
#include "rendering/shaders/generated/Release/skybox_ms.h"
#include "rendering/shaders/generated/Release/skybox_ps.h"
#endif


namespace sorcery::rendering {
namespace {
[[nodiscard]] auto CreateIblCubemap(wand::GraphicsDevice& device, DXGI_FORMAT const format, UINT const size,
                                    UINT16 const mip_levels) -> wand::SharedDeviceHandle<wand::Texture> {
  return device.CreateTexture(wand::TextureDesc{
      .dimension = wand::TextureDimension::kCube,
      .width = size,
      .height = size,
      .depth_or_array_size = 6,
      .mip_levels = mip_levels,
      .format = format,
      .sample_count = 1,
      .component_mapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
      .depth_stencil = false,
      .render_target = true,
      .shader_resource = true,
      .unordered_access = false,
    }, wand::CpuAccess::kNone,
    std::array{D3D12_CLEAR_VALUE{.Format = format, .Color = {0.0F, 0.0F, 0.0F, 1.0F}}}.data());
}


// Returns view matrices looking at each face of a cube from the specified origin.
// The order of faces is +X, -X, +Y, -Y, +Z, -Z.
[[nodiscard]] auto MakeCubeFaceViewMatrices(Vector3 const& origin) noexcept {
  return std::array{
    Matrix4::LookTo(origin, Vector3::Right(), Vector3::Up()), // +X
    Matrix4::LookTo(origin, Vector3::Left(), Vector3::Up()), // -X
    Matrix4::LookTo(origin, Vector3::Up(), Vector3::Backward()), // +Y
    Matrix4::LookTo(origin, Vector3::Down(), Vector3::Forward()), // -Y
    Matrix4::LookTo(origin, Vector3::Forward(), Vector3::Up()), // +Z
    Matrix4::LookTo(origin, Vector3::Backward(), Vector3::Up()), // -Z
  };
}


[[nodiscard]] auto CalculateShadowUpVector(Vector3 const& light_dir) noexcept -> Vector3 {
  auto constexpr threshold = 0.99f;
  auto const dot = Dot(light_dir, Vector3::Up());
  return dot > threshold ? Vector3::Backward() : dot < -threshold ? Vector3::Forward() : Vector3::Up();
}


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
auto ToShaderShadowFilteringMode(ShadowFilteringMode const mode) -> int {
  switch (mode) {
    case ShadowFilteringMode::kNone: return SHADOW_FILTERING_NONE;
    case ShadowFilteringMode::kHardwarePcf: return SHADOW_FILTERING_HARDWARE_PCF;
    case ShadowFilteringMode::kPcf3X3: return SHADOW_FILTERING_PCF_3x3;
    case ShadowFilteringMode::kPcfTent3X3: return SHADOW_FILTERING_PCF_TENT_3x3;
    case ShadowFilteringMode::kPcfTent5X5: return SHADOW_FILTERING_PCF_TENT_5x5;
  }

  assert(false && "Invalid shadow filtering mode.");
  return SHADOW_FILTERING_NONE;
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

  view = CreateStructuredBuffer<T>(device, new_capacity, true, false);
}
}


SceneRenderer::SceneRenderer(
  wand::GraphicsDevice& device,
  TemporaryRenderTargetPool& rt_pool,
  TextureResolver& tex_resolver,
  MeshResolver& mesh_resolver,
  MaterialResolver& mtl_resolver,
  InstanceResolver& instance_resolver,
  ViewStateRegistry& view_state_registry
) :
  device_{&device},
  rt_pool_{&rt_pool},
  tex_resolver_{&tex_resolver},
  mesh_resolver_{&mesh_resolver},
  skinning_extractor_{instance_resolver, mesh_resolver},
  mesh_extractor_{instance_resolver, mesh_resolver, mtl_resolver},
  camera_setup_{device, view_state_registry},
  skinning_pass_{device},
  ssao_pass_{*device_, *rt_pool_},
  ssr_pass_{*device_, *rt_pool_},
  taa_pass_{device, rt_pool} {
  dir_shadow_map_arr_ = std::make_unique<ShadowMapArray>(device_.Get(), kDepthFormat, 4096, MAX_CASCADE_COUNT);
  dir_shadow_map_arr_->GetTex()->SetDebugName(L"Directional Shadow Map Array");

  pos_shadow_atlas_ = std::make_unique<ShadowAtlas>(device_.Get(), kDepthFormat, 4096);
  pos_shadow_atlas_->GetTex()->SetDebugName(L"Positional Shadow Atlas");

  CreatePerViewConstantBuffers(1);
  CreatePerInstanceConstantBuffers(100);

  samp_cmp_pcf_ge_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, 0, 1, D3D12_COMPARISON_FUNC_GREATER_EQUAL, {},
    0, 0
  });

  samp_cmp_pcf_le_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, 0, 1, D3D12_COMPARISON_FUNC_LESS_EQUAL, {}, 0, 0
  });

  samp_af16_clamp_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_ANISOTROPIC, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP, 0, 16, D3D12_COMPARISON_FUNC_NEVER, {}, 0, std::numeric_limits<float>::max()
  });

  samp_tri_clamp_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP, 0, 1, D3D12_COMPARISON_FUNC_NEVER, {}, 0, std::numeric_limits<float>::max()
  });

  samp_bi_clamp_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP, 0, 1, D3D12_COMPARISON_FUNC_NEVER, {}, 0, std::numeric_limits<float>::max()
  });

  samp_point_clamp_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP, 0, 1, D3D12_COMPARISON_FUNC_NEVER, {}, 0, std::numeric_limits<float>::max()
  });

  samp_af16_wrap_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_ANISOTROPIC, D3D12_TEXTURE_ADDRESS_MODE_WRAP, D3D12_TEXTURE_ADDRESS_MODE_WRAP,
    D3D12_TEXTURE_ADDRESS_MODE_WRAP, 0, 16, D3D12_COMPARISON_FUNC_NEVER, {}, 0, std::numeric_limits<float>::max()
  });

  samp_point_wrap_ = device_->CreateSampler(D3D12_SAMPLER_DESC{
    D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_WRAP, D3D12_TEXTURE_ADDRESS_MODE_WRAP,
    D3D12_TEXTURE_ADDRESS_MODE_WRAP, 0, 1, D3D12_COMPARISON_FUNC_NEVER, {}, 0, std::numeric_limits<float>::max()
  });

  white_tex_ = device_->CreateTexture(wand::TextureDesc{
    .dimension = wand::TextureDimension::k2D, .width = 1, .height = 1, .depth_or_array_size = 1, .mip_levels = 1,
    .format = DXGI_FORMAT_R8G8B8A8_UNORM, .sample_count = 1,
    .component_mapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .depth_stencil = false, .render_target = false,
    .shader_resource = true, .unordered_access = false
  }, wand::CpuAccess::kNone, nullptr);

  brdf_integration_map_ = device_->CreateTexture(wand::TextureDesc{
    .dimension = wand::TextureDimension::k2D, .width = kBrdfIntegrationMapSize, .height = kBrdfIntegrationMapSize,
    .depth_or_array_size = 1, .mip_levels = 1,
    .format = kBrdfIntegrationMapFormat, .sample_count = 1,
    .component_mapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .depth_stencil = false, .render_target = true,
    .shader_resource = true, .unordered_access = false
  }, wand::CpuAccess::kNone, std::array{
    D3D12_CLEAR_VALUE{.Format = kBrdfIntegrationMapFormat, .Color = {0.F, 0.F, 0.F, 1.F}}
  }.data());

  auto constexpr depth_bias_multiplier =
#ifdef REVERSE_Z
      -1
#else
    1
#endif
    ;

  shadow_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .ps = CD3DX12_SHADER_BYTECODE{&g_depth_only_ps_bytes, ARRAYSIZE(g_depth_only_ps_bytes)},
    .as = CD3DX12_SHADER_BYTECODE{&g_depth_only_as_bytes, ARRAYSIZE(g_depth_only_as_bytes)},
    .ms = CD3DX12_SHADER_BYTECODE{&g_depth_only_ms_bytes, ARRAYSIZE(g_depth_only_ms_bytes)},
    .depth_stencil_state = kDepthStencilWrite, .ds_format = kDepthFormat,
    .rasterizer_state = CD3DX12_RASTERIZER_DESC{
      D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_BACK, FALSE, depth_bias_multiplier * 1, 0.F, depth_bias_multiplier * 2.5F,
      TRUE, FALSE, FALSE, 0, D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF
    }
  }, sizeof(DepthOnlyDrawParams) / 4);

  depth_resolve_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .cs = CD3DX12_SHADER_BYTECODE{&g_depth_resolve_cs_bytes, ARRAYSIZE(g_depth_resolve_cs_bytes)}
  }, sizeof(DepthResolveDrawParams) / 4);

  line_gizmo_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .primitive_topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE,
    .vs = CD3DX12_SHADER_BYTECODE{&g_gizmos_line_vs_bytes, ARRAYSIZE(g_gizmos_line_vs_bytes)},
    .ps = CD3DX12_SHADER_BYTECODE{&g_gizmos_ps_bytes, ARRAYSIZE(g_gizmos_ps_bytes)},
    .depth_stencil_state = kDepthStencilDisabled,
    .rt_formats = CD3DX12_RT_FORMAT_ARRAY{D3D12_RT_FORMAT_ARRAY{.RTFormats = {kSdrTargetFormat}, .NumRenderTargets = 1}}
  }, sizeof(GizmoDrawParams) / 4);

  gbuffer_velocity_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .ps = CD3DX12_SHADER_BYTECODE{&g_gbuffer_velocity_ps_bytes, ARRAYSIZE(g_gbuffer_velocity_ps_bytes)},
    .as = CD3DX12_SHADER_BYTECODE{&g_gbuffer_velocity_as_bytes, ARRAYSIZE(g_gbuffer_velocity_as_bytes)},
    .ms = CD3DX12_SHADER_BYTECODE{&g_gbuffer_velocity_ms_bytes, ARRAYSIZE(g_gbuffer_velocity_ms_bytes)},
    .depth_stencil_state = kDepthStencilWrite, .ds_format = kDepthFormat,
    .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
      D3D12_RT_FORMAT_ARRAY{
        .RTFormats = {kGbuffer0Format, kGbuffer1Format, kGbuffer2Format, kGbuffer3Format, kVelocityFormat},
        .NumRenderTargets = 5
      }
    }
  }, sizeof(GBufferDrawParams) / 4);

  post_process_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .vs = CD3DX12_SHADER_BYTECODE{&g_post_process_vs_bytes, ARRAYSIZE(g_post_process_vs_bytes)},
    .ps = CD3DX12_SHADER_BYTECODE{&g_post_process_ps_bytes, ARRAYSIZE(g_post_process_ps_bytes)},
    .depth_stencil_state = kDepthStencilDisabled,
    .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
      D3D12_RT_FORMAT_ARRAY{.RTFormats = {kSdrTargetFormat}, .NumRenderTargets = 1}
    },
  }, sizeof(PostProcessDrawParams) / 4);


  irradiance_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .ps = CD3DX12_SHADER_BYTECODE{&g_irradiance_ps_bytes, ARRAYSIZE(g_irradiance_ps_bytes)},
    .ms = CD3DX12_SHADER_BYTECODE{&g_irradiance_ms_bytes, ARRAYSIZE(g_irradiance_ms_bytes)},
    .depth_stencil_state = kDepthStencilDisabled, .rasterizer_state = CD3DX12_RASTERIZER_DESC{
      D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_FRONT, FALSE, D3D12_DEFAULT_DEPTH_BIAS, D3D12_DEFAULT_DEPTH_BIAS_CLAMP,
      D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS, TRUE, TRUE, FALSE, 0, {}
    },
    .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
      D3D12_RT_FORMAT_ARRAY{.RTFormats = {kIrradianceMapFormat}, .NumRenderTargets = 1}
    },
  }, sizeof(IrradianceDrawParams) / 4);

  envmap_prefilter_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .ps = CD3DX12_SHADER_BYTECODE{&g_envmap_prefilter_ps_bytes, ARRAYSIZE(g_envmap_prefilter_ps_bytes)},
    .ms = CD3DX12_SHADER_BYTECODE{&g_envmap_prefilter_ms_bytes, ARRAYSIZE(g_envmap_prefilter_ms_bytes)},
    .depth_stencil_state = kDepthStencilDisabled, .rasterizer_state = CD3DX12_RASTERIZER_DESC{
      D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_FRONT, FALSE, D3D12_DEFAULT_DEPTH_BIAS, D3D12_DEFAULT_DEPTH_BIAS_CLAMP,
      D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS, TRUE, TRUE, FALSE, 0, {}
    },
    .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
      D3D12_RT_FORMAT_ARRAY{.RTFormats = {kPrefilteredEnvMapFormat}, .NumRenderTargets = 1}
    },
  }, sizeof(EnvmapPrefilterDrawParams) / 4);

  brdf_integration_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .vs = CD3DX12_SHADER_BYTECODE{&g_brdf_integration_vs_bytes, ARRAYSIZE(g_brdf_integration_vs_bytes)},
    .ps = CD3DX12_SHADER_BYTECODE{&g_brdf_integration_ps_bytes, ARRAYSIZE(g_brdf_integration_ps_bytes)},
    .depth_stencil_state = kDepthStencilDisabled, .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
      D3D12_RT_FORMAT_ARRAY{.RTFormats = {kBrdfIntegrationMapFormat}, .NumRenderTargets = 1}
    },
  }, 0);
}


SceneRenderer::~SceneRenderer() = default;


auto SceneRenderer::ExtractFrame(RenderFrame& frame, RenderWorld const& render_world,
                                 std::span<View const> const views) -> void {
  auto& cmd = frame.AcquireCommandList();
  cmd.Begin(nullptr);

  auto& packet = frame_packets_[frame.GetIndex()];

  packet.light_data.clear();

  // Extract lights

  auto const lights = render_world.GetLightComponents();
  packet.light_data.reserve(lights.size());

  for (auto const light : lights) {
    packet.light_data.emplace_back(light->GetColor(), light->GetIntensity(), light->GetDirection(),
      light->GetEntity()->GetTransform().GetWorldPosition(), light->GetType(), light->GetRange(),
      light->GetInnerAngle(),
      light->GetOuterAngle(), light->IsCastingShadow(), light->GetShadowNearPlane(), light->GetShadowNormalBias(),
      light->GetShadowDepthBias(), light->GetShadowExtension(),
      light->GetEntity()->GetTransform().CalculateLocalToWorldMatrixWithoutScale());
  }

  // Add the default cube mesh to the packet. Used for a couple of passes conditionally.

  auto const cube_mesh = App::Instance().GetAssetManager().GetCubeMesh().Get();
  packet.cube_mesh = &mesh_resolver_->Resolve(*cube_mesh, frame.GetUploadArena(), frame.GetDeferredReleaseQueue(), cmd);

  mesh_extractor_.Extract(render_world, frame, cmd, packet.mesh_instances);
  skinning_extractor_.Extract(render_world, frame, cmd, packet.skinning_instances);
  camera_extractor_.Extract(views, packet.camera_views, packet.unique_render_targets);

  // Add gizmo draw data

  packet.gizmo_data.line_count = line_gizmo_vertex_data_.size();

  if (gizmo_color_buffers_[frame.GetIndex()].GetElementCount() < gizmo_colors_.size()) {
    gizmo_color_buffers_[frame.GetIndex()].Reallocate(gizmo_colors_.size());
  }

  std::ranges::copy(gizmo_colors_, std::ranges::begin(gizmo_color_buffers_[frame.GetIndex()].GetData()));
  gizmo_colors_.clear();

  if (line_gizmo_vertex_data_buffers_[frame.GetIndex()].GetElementCount() < line_gizmo_vertex_data_.size()) {
    line_gizmo_vertex_data_buffers_[frame.GetIndex()].Reallocate(line_gizmo_vertex_data_.size());
  }

  std::ranges::copy(line_gizmo_vertex_data_,
    std::ranges::begin(line_gizmo_vertex_data_buffers_[frame.GetIndex()].GetData()));
  line_gizmo_vertex_data_.clear();

  // Copy settings

  packet.render_settings = render_settings_;

  packet.background_color = {0, 0, 0, 1};
  packet.skybox_cubemap = nullptr;
  packet.irradiance_map = nullptr;
  packet.prefiltered_env_map = nullptr;
  packet.draw_irradiance_map = false;
  packet.draw_prefiltered_env_map = false;

  if (auto const env_comp = render_world.GetEnvironmentComponent()) {
    packet.ambient_light = env_comp->GetAmbientLightVector();

    if (env_comp->GetSkyMode() == SkyMode::kColor) {
      auto const sky_color{env_comp->GetSkyColor()};
      packet.background_color = {sky_color[0], sky_color[1], sky_color[2], 1.0F};
    }

    if (env_comp->GetSkyMode() == SkyMode::kSkybox) {
      packet.skybox_intensity = env_comp->GetSkyboxIntensity();
      packet.env_rotation = env_comp->GetEntity()->GetTransform().GetWorldRotation();

      if (auto const cubemap{env_comp->GetSkybox().Observe()}) {
        packet.skybox_cubemap = tex_resolver_->Resolve(*cubemap, frame.GetUploadArena(),
          frame.GetDeferredReleaseQueue(), cmd);

        if (packet.skybox_cubemap) {
          auto& lighting = env_lighting_cache_[MakeObserver<wand::Texture const>(packet.skybox_cubemap.get())];

          if (!lighting.irradiance_map) {
            lighting.source = packet.skybox_cubemap;
            lighting.irradiance_map = CreateIblCubemap(*device_, kIrradianceMapFormat, kIrradianceMapSize, 1);
            lighting.prefiltered_env_map = CreateIblCubemap(*device_, kPrefilteredEnvMapFormat,
              kPrefilteredEnvMapSize, 0);
            packet.draw_irradiance_map = true;
            packet.draw_prefiltered_env_map = true;
          }

          lighting.last_used_frame = frame.GetNumber();
          packet.irradiance_map = lighting.irradiance_map;
          packet.prefiltered_env_map = lighting.prefiltered_env_map;
        }
      }
    }
  }

  ReleaseUnusedEnvironmentLighting(frame);

  cmd.End();
  frame.EnqueueCommandList(cmd);
}


auto SceneRenderer::PrepareFrame(RenderFrame& frame) -> void {
  auto& cmd = frame.AcquireCommandList();
  cmd.Begin(nullptr);

  auto& packet = frame_packets_[frame.GetIndex()];

  camera_setup_.Prepare(packet.camera_views, frame, prepared_data_.cameras);
  skinning_pass_.PrepareFrame(cmd, frame, packet.skinning_instances);

  if (packet.render_settings.ssao_enabled) {
    ssao_pass_.PrepareFrame(cmd, frame, packet.render_settings.ssao);
  }

  if (packet.render_settings.ssr_enabled) {
    ssr_pass_.PrepareFrame(cmd, frame, packet.render_settings);
  }

  // Upload lights

  shader_lights_.clear();

  for (auto const& light : packet.light_data) {
    shader_lights_.emplace_back(light.color, light.intensity, light.direction, ToShaderLightType(light.type),
      light.position, light.range, std::cos(ToRadians(light.inner_angle / 2)),
      std::cos(ToRadians(light.outer_angle / 2)));
  }

  if (!shader_lights_.empty()) {
    auto& light_buf = light_bufs_[frame.GetIndex()];
    EnsureStructuredBufferCapacity<ShaderLight>(*device_, light_buf, shader_lights_.size());
    frame.GetUploadArena().UploadBuffer(cmd, light_buf, 0, as_bytes(std::span{shader_lights_}));
  }

  // Prepare per camera data

  auto& camera_lighting_data_buf = camera_lighting_data_bufs_[frame.GetIndex()];

  if (!packet.camera_views.empty()) {
    EnsureCameraLightingBufferCapacity(*device_, frame.GetDeferredReleaseQueue(), camera_lighting_data_buf,
      packet.camera_views.size());
  }

  prepared_data_.culled_light_indices.clear();
  prepared_data_.views.clear();
  prepared_data_.pos_shadows.clear();
  shader_visible_lights_.clear();
  shader_pos_shadows_.clear();

  for (auto cam_idx = 0uz; cam_idx < prepared_data_.cameras.size(); ++cam_idx) {
    auto const& extracted_cam = packet.camera_views[cam_idx];
    auto& prepared_cam = prepared_data_.cameras[cam_idx];

    auto const first_culled_light = static_cast<std::uint32_t>(prepared_data_.culled_light_indices.size());
    auto const culled_light_count = static_cast<std::uint32_t>(CullLights(prepared_cam.view.frustum_ws,
      packet.light_data,
      prepared_data_.culled_light_indices));
    auto const cam_culled_light_indices = std::span{prepared_data_.culled_light_indices}.subspan(first_culled_light,
      culled_light_count);

    auto const cascades = CalculateCameraShadowCascadeBoundaries(prepared_cam, packet.render_settings.shadow);
    prepared_cam.dir_shadows = PrepareDirectionalShadows(packet.light_data, cam_culled_light_indices, extracted_cam,
      cascades, prepared_cam.view.viewport.Width / prepared_cam.view.viewport.Height,
      packet.render_settings.shadow.cascade_count, dir_shadow_map_arr_->GetTexSize(), prepared_data_.views);

    prepared_cam.first_pos_shadow = static_cast<std::uint32_t>(prepared_data_.pos_shadows.size());
    prepared_cam.pos_shadow_count = PreparePositionalShadows(packet.light_data, cam_culled_light_indices, extracted_cam,
      prepared_cam.view, packet.render_settings.shadow.distance, pos_shadow_atlas_->GetSize(), prepared_data_.views,
      prepared_data_.pos_shadows);

    auto const first_visible_light = static_cast<std::uint32_t>(shader_visible_lights_.size());

    for (auto j = 0u; j < culled_light_count; ++j) {
      shader_visible_lights_.emplace_back(prepared_data_.culled_light_indices[first_culled_light + j], INVALID_IDX);
    }

    auto const visible_light_count = static_cast<std::uint32_t>(shader_visible_lights_.size() - first_visible_light);

    for (auto j = 0u; j < prepared_cam.pos_shadow_count; ++j) {
      auto const pos_shadow_idx = prepared_cam.first_pos_shadow + j;
      auto const& shadow = prepared_data_.pos_shadows[pos_shadow_idx];

      auto const visible_light_idx = first_visible_light + shadow.local_culled_light_idx;
      shader_visible_lights_[visible_light_idx].positional_shadow_idx = pos_shadow_idx;

      auto const light_idx = shader_visible_lights_[visible_light_idx].light_idx;
      auto const& light = packet.light_data[light_idx];

      ShaderPositionalLightShadow shader_shadow{};
      shader_shadow.allocated_mask = shadow.allocated_mask;
      shader_shadow.depth_bias = light.shadow_depth_bias;
      shader_shadow.normal_bias = light.shadow_normal_bias;

      for (auto shadow_idx = 0u; shadow_idx < 6; ++shadow_idx) {
        if ((shadow.allocated_mask & (1 << shadow_idx)) != 0) {
          auto const& view = prepared_data_.views[shadow.view_indices[shadow_idx]];

          Vector2 const atlas_offset{
            view.viewport.TopLeftX / static_cast<float>(pos_shadow_atlas_->GetSize()),
            view.viewport.TopLeftY / static_cast<float>(pos_shadow_atlas_->GetSize()),
          };

          Vector2 const atlas_scale{
            view.viewport.Width / static_cast<float>(pos_shadow_atlas_->GetSize()),
            view.viewport.Height / static_cast<float>(pos_shadow_atlas_->GetSize()),
          };

          shader_shadow.view_proj_matrices[shadow_idx] = view.view_proj_mtx;
          shader_shadow.atlas_offsets[shadow_idx] = atlas_offset;
          shader_shadow.atlas_scales[shadow_idx] = atlas_scale;
        }
      }

      shader_pos_shadows_.emplace_back(shader_shadow);
    }

    ShaderCameraLightingData lighting_data{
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

    if (prepared_cam.dir_shadows) {
      auto const shadow_light_idx = prepared_data_.culled_light_indices[
        first_culled_light + prepared_cam.dir_shadows->local_culled_light_idx];
      auto const& light = packet.light_data[shadow_light_idx];

      lighting_data.dir_shadow.light_idx = shadow_light_idx;
      lighting_data.dir_shadow.depth_bias = light.shadow_depth_bias;
      lighting_data.dir_shadow.normal_bias = light.shadow_normal_bias;

      for (auto j = 0u; j < MAX_CASCADE_COUNT; ++j) {
        lighting_data.dir_shadow.split_distances[j] = cascades[j].farClip;
      }

      for (auto j = 0u; j < prepared_cam.dir_shadows->view_count; ++j) {
        lighting_data.dir_shadow.view_proj_matrices[j] = prepared_data_.views[prepared_cam.dir_shadows->first_view + j].
          view_proj_mtx;
      }
    }

    frame.GetUploadArena().UploadBuffer(cmd, camera_lighting_data_buf.cbvs[cam_idx], 0,
      as_bytes(std::span{&lighting_data, 1}));
  }

  // Upload visible lights

  if (!shader_visible_lights_.empty()) {
    auto& vis_light_buf = vis_light_bufs_[frame.GetIndex()];
    EnsureStructuredBufferCapacity<ShaderVisibleLight>(*device_, vis_light_buf, shader_visible_lights_.size());
    frame.GetUploadArena().UploadBuffer(cmd, vis_light_buf, 0, as_bytes(std::span{shader_visible_lights_}));
  }

  // Upload positional shadows

  if (!shader_pos_shadows_.empty()) {
    auto& pos_shadow_buf = pos_shadow_bufs_[frame.GetIndex()];
    EnsureStructuredBufferCapacity<ShaderPositionalLightShadow>(*device_, pos_shadow_buf, shader_pos_shadows_.size());
    frame.GetUploadArena().UploadBuffer(cmd, pos_shadow_buf, 0, as_bytes(std::span{shader_pos_shadows_}));
  }

  // Work needed for initialization

  if (!gpu_init_upload_work_recorded_) {
    RecordGpuInitUploadWork(frame, cmd);
    gpu_init_upload_work_recorded_ = true;
  }

  if (packet.render_settings.color_buffer_format != pso_color_format_) {
    RecreateColorTargetPipelines(frame.GetDeferredReleaseQueue(), packet.render_settings.color_buffer_format);
  }

  cmd.End();
  frame.EnqueueCommandList(cmd);
}


auto SceneRenderer::RecordFrame(RenderFrame& frame) -> void {
  if (!gpu_init_work_recorded_) {
    RecordGpuInitWork(frame);
    gpu_init_work_recorded_ = true;
  }

  next_per_instance_cb_idx_ = 0;
  next_per_view_cb_idx_ = 0;

  auto const frame_idx{frame.GetIndex()};

  auto& frame_packet{frame_packets_[frame_idx]};

  // Clears all render targets, dispatches skinning and draws irradiance and prefiltered env maps if needed.
  auto& prepass_cmd{frame.AcquireCommandList()};
  prepass_cmd.Begin(nullptr);

  std::ranges::for_each(frame_packet.unique_render_targets, [&prepass_cmd](std::shared_ptr<RenderTarget> const& rt) {
    prepass_cmd.ClearRenderTarget(*rt->GetColorTex(), rt->GetDesc().color_clear_value, {});
  });

  skinning_pass_.Record(prepass_cmd, frame, frame_packet.skinning_instances);

  if (frame_packet.draw_irradiance_map) {
    auto const& irradiance_map_desc{frame_packet.irradiance_map->GetDesc()};

    CD3DX12_VIEWPORT const irradiance_viewport{
      0.0F, 0.0F, static_cast<FLOAT>(irradiance_map_desc.width), static_cast<FLOAT>(irradiance_map_desc.height)
    };

    D3D12_RECT const irradiance_scissor{
      0, 0, static_cast<LONG>(irradiance_map_desc.width), static_cast<LONG>(irradiance_map_desc.height)
    };

    prepass_cmd.SetPipelineState(*irradiance_pso_);
    prepass_cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    prepass_cmd.SetRenderTargets(std::array{frame_packet.irradiance_map.get()}, nullptr);
    prepass_cmd.SetViewports(std::span{static_cast<D3D12_VIEWPORT const*>(&irradiance_viewport), 1});
    prepass_cmd.SetScissorRects(std::span{&irradiance_scissor, 1});
    prepass_cmd.ClearRenderTarget(*frame_packet.irradiance_map, std::array{0.F, 0.F, 0.F, 1.F}, {});

    prepass_cmd.SetShaderResource(WAND_PARAM(IrradianceDrawParams, meshlet_buf_idx),
      *frame_packet.cube_mesh->GetMeshletBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(IrradianceDrawParams, vertex_idx_buf_idx),
      *frame_packet.cube_mesh->GetVertexIndexBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(IrradianceDrawParams, prim_idx_buf_idx),
      *frame_packet.cube_mesh->GetPrimitiveIndexBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(IrradianceDrawParams, pos_buf_idx),
      *frame_packet.cube_mesh->GetPositionBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(IrradianceDrawParams, environment_map_idx),
      *frame_packet.skybox_cubemap);
    prepass_cmd.SetPipelineParameter(WAND_PARAM(IrradianceDrawParams, bi_clamp_samp_idx),
      samp_bi_clamp_.Get());

    auto const view_matrices{MakeCubeFaceViewMatrices(Vector3::Zero())};
    auto const proj_mtx{TransformProjectionMatrixForRendering(Matrix4::PerspectiveFov(ToRadians(90), 1, .1F, 10.F))};

    for (auto i{0U}; i < 6U; i++) {
      prepass_cmd.SetPipelineParameter(WAND_PARAM(IrradianceDrawParams, rt_idx), i);
      auto const view_proj_mtx{view_matrices[i] * proj_mtx};
      prepass_cmd.SetPipelineParameter(WAND_PARAM(IrradianceDrawParams, view_proj_mtx), view_proj_mtx);

      DrawSubmesh(1, 0, 0, {}, {}, {}, prepass_cmd);
    }

    prepass_cmd.Seal(*frame_packet.irradiance_map);
  }

  if (frame_packet.draw_prefiltered_env_map) {
    prepass_cmd.SetPipelineState(*envmap_prefilter_pso_);
    prepass_cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    prepass_cmd.SetShaderResource(WAND_PARAM(EnvmapPrefilterDrawParams, meshlet_buf_idx),
      *frame_packet.cube_mesh->GetMeshletBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(EnvmapPrefilterDrawParams, vertex_idx_buf_idx),
      *frame_packet.cube_mesh->GetVertexIndexBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(EnvmapPrefilterDrawParams, prim_idx_buf_idx),
      *frame_packet.cube_mesh->GetPrimitiveIndexBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(EnvmapPrefilterDrawParams, pos_buf_idx),
      *frame_packet.cube_mesh->GetPositionBuffer());
    prepass_cmd.SetShaderResource(WAND_PARAM(EnvmapPrefilterDrawParams, env_map_idx),
      *frame_packet.skybox_cubemap);
    prepass_cmd.SetPipelineParameter(WAND_PARAM(EnvmapPrefilterDrawParams, tri_clamp_samp_idx),
      samp_tri_clamp_.Get());

    auto const& envmap_desc{frame_packet.prefiltered_env_map->GetDesc()};
    auto const mip_count{wand::GetActualMipLevels(envmap_desc)};

    for (UINT16 mip{0}; mip < mip_count; mip++) {
      auto const mip_scale{std::pow(0.5, mip)};
      auto const mip_width{static_cast<UINT>(envmap_desc.width * mip_scale)};
      auto const mip_height{static_cast<UINT>(envmap_desc.height * mip_scale)};

      CD3DX12_VIEWPORT const envmap_viewport{
        0.0F, 0.0F, static_cast<FLOAT>(mip_width), static_cast<FLOAT>(mip_height)
      };

      D3D12_RECT const envmap_scissor{
        0, 0, static_cast<LONG>(mip_width), static_cast<LONG>(mip_height)
      };

      prepass_cmd.SetViewports(std::span{static_cast<D3D12_VIEWPORT const*>(&envmap_viewport), 1});
      prepass_cmd.SetScissorRects(std::span{&envmap_scissor, 1});
      prepass_cmd.SetRenderTargets(std::array{frame_packet.prefiltered_env_map.get()}, nullptr, mip);
      prepass_cmd.ClearRenderTarget(*frame_packet.prefiltered_env_map, std::array{0.F, 0.F, 0.F, 1.F}, {}, mip);

      auto const roughness{static_cast<float>(mip) / static_cast<float>(mip_count - 1)};
      prepass_cmd.SetPipelineParameter(WAND_PARAM(EnvmapPrefilterDrawParams, roughness),
        roughness);

      auto const view_matrices{MakeCubeFaceViewMatrices(Vector3::Zero())};
      auto const proj_mtx{TransformProjectionMatrixForRendering(Matrix4::PerspectiveFov(ToRadians(90), 1, .1F, 10.F))};

      for (auto i{0U}; i < 6U; i++) {
        prepass_cmd.SetPipelineParameter(WAND_PARAM(EnvmapPrefilterDrawParams, rt_idx), i);
        auto const view_proj_mtx{view_matrices[i] * proj_mtx};
        prepass_cmd.SetPipelineParameter(WAND_PARAM(EnvmapPrefilterDrawParams, view_proj_mtx), view_proj_mtx);

        DrawSubmesh(1, 0, 0, {}, {}, {}, prepass_cmd);
      }
    }

    prepass_cmd.Seal(*frame_packet.prefiltered_env_map);
  }

  prepass_cmd.End();
  frame.EnqueueCommandList(prepass_cmd);

  auto& per_frame_cb{per_frame_cbs_[frame_idx]};
  SetPerFrameConstants(per_frame_cb, frame_packet.ambient_light, frame_packet.skybox_intensity,
    frame_packet.render_settings.shadow, frame_packet.env_rotation);

  for (auto const [cam_idx, prepared_cam] : std::views::enumerate(prepared_data_.cameras)) {
    // Compute render target dimensions

    auto const& target_rt_desc = prepared_cam.rt->GetDesc();
    auto const target_rt_width = target_rt_desc.width;
    auto const target_rt_height = target_rt_desc.height;

    auto const transient_rt_width = static_cast<UINT>(prepared_cam.view.viewport.Width);
    auto const transient_rt_height = static_cast<UINT>(prepared_cam.view.viewport.Height);

    CD3DX12_VIEWPORT const transient_viewport{
      0.0f, 0.0f, static_cast<FLOAT>(transient_rt_width), static_cast<FLOAT>(transient_rt_height)
    };

    CD3DX12_RECT const transient_scissor{
      0, 0, static_cast<LONG>(transient_rt_width), static_cast<LONG>(transient_rt_height)
    };

    // Allocate render targets

    RenderTarget::Desc const depth_rt_desc{
      target_rt_width, target_rt_height, std::nullopt, kDepthFormat, 1, L"Camera Depth RenderTarget", false,
      {0.0f, 0.0f, 0.0f, 0.0f}, DEPTH_CLEAR_VALUE
    };

    RenderTarget::Desc const depth_sample_rt_desc{
      target_rt_width, target_rt_height, std::nullopt, kDepthFormat, 1, L"Camera Depth Sample RenderTarget", false,
      {0.0f, 0.0f, 0.0f, 0.0f}, DEPTH_CLEAR_VALUE
    };

    RenderTarget::Desc const gbuffer0_rt_desc{
      transient_rt_width, transient_rt_height, kGbuffer0Format, std::nullopt, 1,
      L"Camera GBuffer0 RenderTarget", false, {0.0f, 0.0f, 0.0f, 0.0f}
    };

    RenderTarget::Desc const gbuffer1_rt_desc{
      transient_rt_width, transient_rt_height, kGbuffer1Format, std::nullopt, 1,
      L"Camera GBuffer1 RenderTarget", false, {0.0f, 0.0f, 0.0f, 0.0f}
    };

    RenderTarget::Desc const gbuffer2_rt_desc{
      transient_rt_width, transient_rt_height, kGbuffer2Format, std::nullopt, 1,
      L"Camera GBuffer2 RenderTarget", false, {0.0f, 0.0f, 0.0f, 0.0f}
    };

    RenderTarget::Desc const gbuffer3_rt_desc{
      transient_rt_width, transient_rt_height, kGbuffer3Format, std::nullopt, 1,
      L"Camera GBuffer3 RenderTarget", false, {0.0f, 0.0f, 0.0f, 0.0f}
    };

    RenderTarget::Desc const velocity_rt_desc{
      transient_rt_width, transient_rt_height, kVelocityFormat, std::nullopt, 1,
      L"Camera Velocity RenderTarget", true, {0.0f, 0.0f, 0.0f, 0.0f}
    };

    RenderTarget::Desc const color_hdr_rt_desc{
      transient_rt_width, transient_rt_height, frame_packet.render_settings.color_buffer_format, std::nullopt,
      1, L"Camera HDR RenderTarget", true, frame_packet.background_color
    };

    auto const depth_rt = rt_pool_->Acquire(depth_rt_desc, frame);
    auto const depth_sample_rt = rt_pool_->Acquire(depth_sample_rt_desc, frame);
    auto const gbuffer0_rt = rt_pool_->Acquire(gbuffer0_rt_desc, frame);
    auto const gbuffer1_rt = rt_pool_->Acquire(gbuffer1_rt_desc, frame);
    auto const gbuffer2_rt = rt_pool_->Acquire(gbuffer2_rt_desc, frame);
    auto const gbuffer3_rt = rt_pool_->Acquire(gbuffer3_rt_desc, frame);
    auto const velocity_rt = rt_pool_->Acquire(velocity_rt_desc, frame);
    auto const color_hdr_rt = rt_pool_->Acquire(color_hdr_rt_desc, frame);

    // Do not use after updating and view context creation.
    // Underlying vector may be reallocated and this reference can dangle.
    auto& cam_per_view_cb = AcquirePerViewConstantBuffer(frame_idx);
    SetPerViewConstants(cam_per_view_cb, prepared_cam.view, prepared_cam.prev_view_proj_mtx,
      static_cast<int>(transient_rt_width), static_cast<int>(transient_rt_height));

    ViewContext const view_ctx{
      .width = transient_rt_width,
      .height = transient_rt_height,
      .samp_point_clamp = samp_point_clamp_.Get(),
      .samp_point_wrap = samp_point_wrap_.Get(),
      .samp_bi_clamp = samp_bi_clamp_.Get(),
      .per_view_cb = MakeObserver(cam_per_view_cb.GetBufferView().get()),
      .per_frame_cb = MakeObserver(per_frame_cb.GetBufferView().get())
    };

    // Command list for the camera
    auto& cam_cmd{frame.AcquireCommandList()};
    cam_cmd.Begin(nullptr);
    cam_cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // Shadow pass
    if (prepared_cam.dir_shadows) {
      RecordDirectionalShadows(frame_packet, frame, *prepared_cam.dir_shadows, prepared_data_.views, cam_cmd);
    }

    auto const cam_pos_shadows = std::span{prepared_data_.pos_shadows}.subspan(prepared_cam.first_pos_shadow,
      prepared_cam.pos_shadow_count);
    RecordPositionalShadows(frame_packet, frame, cam_pos_shadows, prepared_data_.views, cam_cmd);

    cam_cmd.SetViewports(std::span{static_cast<D3D12_VIEWPORT const*>(&transient_viewport), 1});
    cam_cmd.SetScissorRects(std::span{static_cast<D3D12_RECT const*>(&transient_scissor), 1});

    // GBuffer and velocity pass

    cam_cmd.SetPipelineState(*gbuffer_velocity_pso_);

    std::array<wand::Texture const*, 5> const gbuffer_velocity_textures{
      gbuffer0_rt->GetColorTex().get(), gbuffer1_rt->GetColorTex().get(), gbuffer2_rt->GetColorTex().get(),
      gbuffer3_rt->GetColorTex().get(), velocity_rt->GetColorTex().get()
    };
    cam_cmd.SetRenderTargets(std::span{gbuffer_velocity_textures},
      depth_rt->GetDepthStencilTex().get());

    cam_cmd.ClearRenderTarget(*gbuffer0_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
    cam_cmd.ClearRenderTarget(*gbuffer1_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
    cam_cmd.ClearRenderTarget(*gbuffer2_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
    cam_cmd.ClearRenderTarget(*gbuffer3_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
    cam_cmd.ClearRenderTarget(*velocity_rt->GetColorTex(), std::array{0.0f, 0.0f, 0.0f, 0.0f}, {});
    cam_cmd.ClearDepthStencil(*depth_rt->GetDepthStencilTex(), D3D12_CLEAR_FLAG_DEPTH, DEPTH_CLEAR_VALUE, 0, {});

    cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, mtl_samp_idx), samp_af16_wrap_.Get());
    cam_cmd.SetConstantBuffer(WAND_PARAM(GBufferDrawParams, per_view_cb_idx), *view_ctx.per_view_cb);
    cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, jitter_x),
      prepared_cam.jitter_ndc[0]);
    cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, jitter_y),
      prepared_cam.jitter_ndc[1]);
    cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, prev_jitter_x),
      prepared_cam.prev_jitter_ndc[0]);
    cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, prev_jitter_y),
      prepared_cam.prev_jitter_ndc[1]);

    for (auto const& inst : frame_packet.mesh_instances) {
      auto& per_inst_cb = AcquirePerInstanceConstantBuffer(frame_idx);
      SetPerInstanceConstants(per_inst_cb, inst.local_to_world_mtx, prepared_cam.view.view_mtx,
        prepared_cam.view.proj_mtx, inst.prev_local_to_world_mtx, inst.max_abs_scaling, inst.disable_meshlet_culling);

      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, pos_buf_idx), *inst.streams.pos);
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, norm_buf_idx), *inst.streams.norm);
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, tan_buf_idx), *inst.streams.tan);
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, uv_buf_idx), *inst.mesh->GetUvBuffer());
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, vertex_idx_buf_idx), *inst.mesh->GetVertexIndexBuffer());
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, prim_idx_buf_idx), *inst.mesh->GetPrimitiveIndexBuffer());
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, meshlet_buf_idx), *inst.mesh->GetMeshletBuffer());
      cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, cull_data_buf_idx), *inst.mesh->GetCullDataBuffer());
      cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, idx32), inst.mesh->Has32BitIndices());

      if (inst.streams.prev_pos) {
        cam_cmd.SetShaderResource(WAND_PARAM(GBufferDrawParams, prev_frame_pos_buf_idx), *inst.streams.prev_pos);
      } else {
        cam_cmd.SetPipelineParameter(WAND_PARAM(GBufferDrawParams, prev_frame_pos_buf_idx), INVALID_RES_IDX);
      }

      cam_cmd.SetConstantBuffer(WAND_PARAM(GBufferDrawParams, per_inst_cb_idx), *per_inst_cb.GetBufferView());

      for (auto const& sm : inst.mesh->GetSubmeshes()) {
        if (sm.mtl_idx >= inst.materials.size() || !inst.materials[sm.mtl_idx]) {
          continue;
        }

        auto const& mtl = *inst.materials[sm.mtl_idx];
        cam_cmd.SetConstantBuffer(WAND_PARAM(GBufferDrawParams, mtl_idx), *mtl.GetBufferView());

        DrawSubmesh(sm, WAND_PARAM(GBufferDrawParams, meshlet_count), WAND_PARAM(GBufferDrawParams, meshlet_offset),
          WAND_PARAM(GBufferDrawParams, base_vertex), cam_cmd);
      }
    }

    // Duplicate depth texture so that we can sample it and use it for depth test at the same time.
    // This is only a workaround, the ideal would be to transition the depth texture to a simultaneous
    // shader reource/depth read state, but the current architecture doesn't allow that.
    cam_cmd.CopyTexture(*depth_sample_rt->GetDepthStencilTex(), *depth_rt->GetDepthStencilTex());

    auto ssao_tex = MakeObserver(white_tex_.get());

    // SSAO pass
    if (frame_packet.render_settings.ssao_enabled) {
      auto const ssao_output = ssao_pass_.Record(cam_cmd, frame, frame_packet.render_settings.ssao, view_ctx,
        SsaoPass::Input{
          .depth_sample_tex = MakeObserver(depth_sample_rt->GetDepthStencilTex().get()),
          .gbuffer1_tex = MakeObserver(gbuffer1_rt->GetColorTex().get()),
        });

      ssao_tex = ssao_output.ssao_tex;
    }

    // Deferred lighting pass

    cam_cmd.SetPipelineState(*deferred_lighting_pso_);
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, gbuffer0_idx),
      *gbuffer0_rt->GetColorTex());
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, gbuffer1_idx),
      *gbuffer1_rt->GetColorTex());
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, gbuffer2_idx),
      *gbuffer2_rt->GetColorTex());
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, gbuffer3_idx),
      *gbuffer3_rt->GetColorTex());
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, depth_tex_idx),
      *depth_sample_rt->GetDepthStencilTex());

    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, ssao_tex_idx), *ssao_tex);
    cam_cmd.SetConstantBuffer(WAND_PARAM(DeferredLightingDrawParams, per_view_cb_idx), *view_ctx.per_view_cb);
    cam_cmd.SetConstantBuffer(WAND_PARAM(DeferredLightingDrawParams, cam_light_data_buf_idx),
      *camera_lighting_data_bufs_[frame.GetIndex()].cbvs[cam_idx]);
    if (auto const& pos_shadow_buf = pos_shadow_bufs_[frame.GetIndex()]) {
      cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, pos_shadow_buf_idx),
        *pos_shadow_buf);
    } else {
      cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, pos_shadow_buf_idx),
        INVALID_RES_IDX);
    }

    if (auto const& vis_light_buf = vis_light_bufs_[frame.GetIndex()]) {
      cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, visible_light_buf_idx),
        *vis_light_buf);
    } else {
      cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, visible_light_buf_idx),
        INVALID_RES_IDX);
    }
    if (auto const& light_buf = light_bufs_[frame.GetIndex()]) {
      cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, light_buf_idx),
        *light_buf);
    } else {
      cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, light_buf_idx),
        INVALID_RES_IDX);
    }
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, pos_shadow_atlas_idx),
      *pos_shadow_atlas_->GetTex());
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, dir_shadow_arr_idx),
      *dir_shadow_map_arr_->GetTex());

    cam_cmd.SetConstantBuffer(WAND_PARAM(DeferredLightingDrawParams, per_frame_cb_idx),
      *per_frame_cb.GetBufferView());
    if (frame_packet.irradiance_map) {
      cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, irradiance_map_idx),
        *frame_packet.irradiance_map);
    } else {
      cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, irradiance_map_idx),
        INVALID_RES_IDX);
    }
    if (frame_packet.prefiltered_env_map) {
      cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, prefiltered_env_map_idx),
        *frame_packet.prefiltered_env_map);
    } else {
      cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, prefiltered_env_map_idx),
        INVALID_RES_IDX);
    }
    cam_cmd.SetShaderResource(WAND_PARAM(DeferredLightingDrawParams, brdf_integration_map_idx),
      *brdf_integration_map_);

    cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, shadow_samp_idx),
#ifdef REVERSE_Z
      samp_cmp_pcf_ge_.Get()
#else
      samp_cmp_pcf_le_.Get()
#endif
    );
    cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, point_clamp_samp_idx),
      samp_point_clamp_.Get());
    cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, bi_clamp_samp_idx),
      samp_bi_clamp_.Get());
    cam_cmd.SetPipelineParameter(WAND_PARAM(DeferredLightingDrawParams, tri_clamp_samp_idx),
      samp_tri_clamp_.Get());


    cam_cmd.SetRenderTargets(std::span{
      std::array{static_cast<wand::Texture const*>(color_hdr_rt->GetColorTex().get())}.data(), 1
    }, depth_rt->GetDepthStencilTex().get());
    cam_cmd.ClearRenderTarget(*color_hdr_rt->GetColorTex(), frame_packet.background_color, {});

    cam_cmd.DrawInstanced(3, 1, 0, 0);

    // SSR pass
    if (frame_packet.render_settings.ssr_enabled) {
      ssr_pass_.Record(cam_cmd, frame, frame_packet.render_settings, view_ctx, {
        .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
        .depth_write_tex = depth_rt->GetDepthStencilTex().get(),
        .color_hdr_tex = color_hdr_rt->GetColorTex().get(),
        .gbuffer1_tex = gbuffer1_rt->GetColorTex().get(),
        .gbuffer2_tex = gbuffer2_rt->GetColorTex().get()
      });
    }

    // Skybox pass
    if (frame_packet.skybox_cubemap) {
      cam_cmd.SetPipelineState(*skybox_pso_);
      cam_cmd.SetRenderTargets(std::span{
        std::array{static_cast<wand::Texture const*>(color_hdr_rt->GetColorTex().get())}.data(), 1
      }, depth_rt->GetDepthStencilTex().get());

      cam_cmd.SetPipelineParameter(wand::ParamField<SkyboxDrawParams>{}, {
        .pos_buf_idx = cam_cmd.ReferenceShaderResource(*frame_packet.cube_mesh->GetPositionBuffer()),
        .vertex_idx_buf_idx = cam_cmd.ReferenceShaderResource(*frame_packet.cube_mesh->GetVertexIndexBuffer()),
        .prim_idx_buf_idx = cam_cmd.ReferenceShaderResource(*frame_packet.cube_mesh->GetPrimitiveIndexBuffer()),
        .meshlet_buf_idx = cam_cmd.ReferenceShaderResource(*frame_packet.cube_mesh->GetMeshletBuffer()),
        .per_frame_cb_idx = cam_cmd.ReferenceConstantBuffer(*view_ctx.per_frame_cb),
        .per_view_cb_idx = cam_cmd.ReferenceConstantBuffer(*view_ctx.per_view_cb),
        .cubemap_idx = cam_cmd.ReferenceShaderResource(*frame_packet.skybox_cubemap),
        .samp_idx = samp_af16_clamp_.Get()
      });

      DrawSubmesh(1, 0, 0, {}, {}, {}, cam_cmd);
    }

    // TAA

    auto const [post_process_input_tex] = taa_pass_.Record(cam_cmd, frame, view_ctx, {
      .color_hdr_tex = color_hdr_rt->GetColorTex().get(),
      .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
      .velocity_tex = velocity_rt->GetColorTex().get(),
      .cam = &prepared_cam
    });

    // Post-processing pass

    cam_cmd.SetViewports(std::span{&prepared_cam.view.viewport, 1});
    cam_cmd.SetScissorRects(std::span{&prepared_cam.view.scissor, 1});

    cam_cmd.SetPipelineState(*post_process_pso_);
    cam_cmd.SetShaderResource(WAND_PARAM(PostProcessDrawParams, in_tex_idx), *post_process_input_tex);
    cam_cmd.SetPipelineParameter(WAND_PARAM(PostProcessDrawParams, inv_gamma),
      frame_packet.render_settings.inv_gamma);
    cam_cmd.SetPipelineParameter(WAND_PARAM(PostProcessDrawParams, bi_clamp_samp_idx), samp_bi_clamp_.Get());
    cam_cmd.SetRenderTargets(std::span{
      std::array{static_cast<wand::Texture const*>(prepared_cam.rt->GetColorTex().get())}.data(), 1
    }, nullptr);
    cam_cmd.DrawInstanced(3, 1, 0, 0);

    // Gizmo pass

    if (frame_packet.gizmo_data.line_count > 0) {
      cam_cmd.SetPipelineState(*line_gizmo_pso_);
      cam_cmd.SetShaderResource(WAND_PARAM(GizmoDrawParams, vertex_buf_idx),
        *line_gizmo_vertex_data_buffers_[frame_idx].GetBufferView());
      cam_cmd.SetShaderResource(WAND_PARAM(GizmoDrawParams, color_buf_idx),
        *gizmo_color_buffers_[frame_idx].GetBufferView());
      cam_cmd.SetConstantBuffer(WAND_PARAM(GizmoDrawParams, per_view_cb_idx), *view_ctx.per_view_cb);
      cam_cmd.SetRenderTargets(std::span{
        std::array{static_cast<wand::Texture const*>(prepared_cam.rt->GetColorTex().get())}.data(), 1
      }, nullptr);
      cam_cmd.SetScissorRects(std::span{&prepared_cam.view.scissor, 1});
      cam_cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
      cam_cmd.DrawInstanced(2, static_cast<UINT>(frame_packet.gizmo_data.line_count), 0, 0);
    }

    cam_cmd.End();
    frame.EnqueueCommandList(cam_cmd);
  }
}


auto SceneRenderer::DrawLineAtNextRender(Vector3 const& from, Vector3 const& to, Color const& color) -> void {
  gizmo_colors_.emplace_back(color);
  line_gizmo_vertex_data_.emplace_back(from, static_cast<std::uint32_t>(gizmo_colors_.size() - 1), to, 0.0f);
}


auto SceneRenderer::IsUsingPreciseColorFormat() const noexcept -> bool {
  return render_settings_.color_buffer_format == kPreciseColorBufferFormat;
}


auto SceneRenderer::SetUsePreciseColorFormat(bool const precise) noexcept -> void {
  render_settings_.color_buffer_format = precise ? kPreciseColorBufferFormat : kStandardColorBufferFormat;
}


auto SceneRenderer::GetShadowDistance() const noexcept -> float {
  return render_settings_.shadow.distance;
}


auto SceneRenderer::SetShadowDistance(float const distance) noexcept -> void {
  render_settings_.shadow.distance = std::max(0.0f, distance);
}


auto SceneRenderer::GetShadowCascadeCount() const noexcept -> unsigned {
  return render_settings_.shadow.cascade_count;
}


auto SceneRenderer::SetShadowCascadeCount(unsigned const cascade_count) noexcept -> void {
  render_settings_.shadow.cascade_count = std::clamp(cascade_count, 1u, MAX_CASCADE_COUNT);
  auto const split_count = render_settings_.shadow.cascade_count - 1;

  for (auto i = 1u; i < split_count; i++) {
    render_settings_.shadow.normalized_cascade_splits[i] = std::max(
      render_settings_.shadow.normalized_cascade_splits[i - 1], render_settings_.shadow.normalized_cascade_splits[i]);
  }
}


auto SceneRenderer::GetNormalizedShadowCascadeSplits() const noexcept -> std::span<float const> {
  return {
    std::begin(render_settings_.shadow.normalized_cascade_splits),
    static_cast<std::size_t>(render_settings_.shadow.cascade_count - 1)
  };
}


auto SceneRenderer::SetNormalizedShadowCascadeSplit(int const idx, float const split) noexcept -> void {
  auto const split_count = render_settings_.shadow.cascade_count - 1;

  if (idx < 0 || static_cast<unsigned>(idx) >= split_count) {
    return;
  }

  auto const clamp_min = idx == 0 ? 0.0f : render_settings_.shadow.normalized_cascade_splits[idx - 1];
  auto const clamp_max = static_cast<unsigned>(idx) == split_count - 1
                           ? 1.0f
                           : render_settings_.shadow.normalized_cascade_splits[idx + 1];

  render_settings_.shadow.normalized_cascade_splits[idx] = std::clamp(split, clamp_min, clamp_max);
}


auto SceneRenderer::IsVisualizingShadowCascades() const noexcept -> bool {
  return render_settings_.shadow.visualize_cascades;
}


auto SceneRenderer::VisualizeShadowCascades(bool const visualize) noexcept -> void {
  render_settings_.shadow.visualize_cascades = visualize;
}


auto SceneRenderer::GetShadowFilteringMode() const noexcept -> ShadowFilteringMode {
  return render_settings_.shadow.filtering_mode;
}


auto SceneRenderer::SetShadowFilteringMode(ShadowFilteringMode const filtering_mode) noexcept -> void {
  render_settings_.shadow.filtering_mode = filtering_mode;
}


auto SceneRenderer::IsSsaoEnabled() const noexcept -> bool {
  return render_settings_.ssao_enabled;
}


auto SceneRenderer::SetSsaoEnabled(bool const enabled) noexcept -> void {
  render_settings_.ssao_enabled = enabled;
}


auto SceneRenderer::GetSsaoParams() const noexcept -> SsaoParams const& {
  return render_settings_.ssao;
}


auto SceneRenderer::SetSsaoParams(SsaoParams const& ssao_params) noexcept -> void {
  render_settings_.ssao = ssao_params;
  render_settings_.ssao.sample_count = std::max(render_settings_.ssao.sample_count, 1u);
}


auto SceneRenderer::IsSsrEnabled() const noexcept -> bool {
  return render_settings_.ssr_enabled;
}


auto SceneRenderer::SetSsrEnabled(bool const enabled) noexcept -> void {
  render_settings_.ssr_enabled = enabled;
}


auto SceneRenderer::GetSsrParams() const noexcept -> SsrParams const& {
  return render_settings_.ssr;
}


auto SceneRenderer::SetSsrParams(SsrParams const& ssr_params) -> void {
  render_settings_.ssr = ssr_params;
}


auto SceneRenderer::GetGamma() const noexcept -> f32 {
  return 1.f / render_settings_.inv_gamma;
}


auto SceneRenderer::SetGamma(f32 const gamma) noexcept -> void {
  render_settings_.inv_gamma = 1.f / gamma;
}


auto SceneRenderer::CalculateCameraShadowCascadeBoundaries(
  PreparedCamera const& cam,
  ShadowParams const& shadow_params
) -> ShadowCascadeBoundaries {
  auto const cam_near = cam.view.near_plane;
  auto const shadow_distance = std::min(cam.view.far_plane, shadow_params.distance);
  auto const shadowed_frustum_depth = shadow_distance - cam_near;

  ShadowCascadeBoundaries boundaries;

  boundaries[0].nearClip = cam_near;

  for (auto i = 0u; i < shadow_params.cascade_count - 1; i++) {
    boundaries[i + 1].nearClip = cam_near + shadow_params.normalized_cascade_splits[i] * shadowed_frustum_depth;
    boundaries[i].farClip = boundaries[i + 1].nearClip * 1.005f;
  }

  boundaries[shadow_params.cascade_count - 1].farClip = shadow_distance;

  for (int i = shadow_params.cascade_count; i < MAX_CASCADE_COUNT; i++) {
    boundaries[i].nearClip = std::numeric_limits<float>::infinity();
    boundaries[i].farClip = std::numeric_limits<float>::infinity();
  }

  return boundaries;
}


auto SceneRenderer::CullLights(Frustum const& frustum_ws, std::span<LightData const> const lights,
                               std::vector<unsigned>& culled_light_indices) -> uint64_t {
  std::uint64_t light_count = 0;

  for (unsigned light_idx = 0; light_idx < static_cast<unsigned>(lights.size()); light_idx++) {
    switch (auto const light{lights[light_idx]}; light.type) {
      case LightComponent::Type::Directional: {
        culled_light_indices.emplace_back(light_idx);
        ++light_count;
        break;
      }

      case LightComponent::Type::Spot: {
        auto const light_vertices_ws{
          [light] {
            auto vertices{CalculateSpotLightLocalVertices(light.range, light.outer_angle)};

            for (auto const model_mtx_no_scale{light.local_to_world_mtx_no_scale}; auto& vertex : vertices) {
              vertex = Vector3{Vector4{vertex, 1} * model_mtx_no_scale};
            }

            return vertices;
          }()
        };

        if (frustum_ws.Intersects(AABB::FromVertices(light_vertices_ws))) {
          culled_light_indices.emplace_back(light_idx);
          ++light_count;
        }

        break;
      }

      case LightComponent::Type::Point: {
        if (BoundingSphere const bounds_ws{Vector3{light.position}, light.range}; frustum_ws.Intersects(bounds_ws)) {
          culled_light_indices.emplace_back(light_idx);
          ++light_count;
        }
        break;
      }
    }
  }

  return light_count;
}


auto SceneRenderer::PrepareDirectionalShadows(
  std::span<LightData const> const lights,
  std::span<unsigned const> const cam_culled_light_indices,
  CameraView const& cam,
  ShadowCascadeBoundaries const& shadow_cascade_boundaries,
  float const rt_aspect,
  std::uint32_t const cascade_count,
  std::uint32_t const shadow_map_size,
  std::vector<RenderView>& views
) -> std::optional<PreparedDirectionalShadows> {
  std::optional<std::uint32_t> local_visible_light_idx;
  auto const first_view = static_cast<std::uint32_t>(views.size());

  for (auto i = 0u; i < static_cast<std::uint32_t>(cam_culled_light_indices.size()); ++i) {
    auto const light_idx = cam_culled_light_indices[i];

    if (auto const light = lights[light_idx];
      light.type == LightComponent::Type::Directional && light.casts_shadow) {
      enum FrustumVertex : std::uint8_t {
        kFrustumVertexNearTopRight    = 0,
        kFrustumVertexNearTopLeft     = 1,
        kFrustumVertexNearBottomLeft  = 2,
        kFrustumVertexNearBottomRight = 3,
        kFrustumVertexFarTopRight     = 4,
        kFrustumVertexFarTopLeft      = 5,
        kFrustumVertexFarBottomLeft   = 6,
        kFrustumVertexFarBottomRight  = 7,
      };

      auto const cam_near = cam.near_plane;
      auto const cam_far = cam.far_plane;

      // Order of vertices is CCW from top right, near first
      auto const frustum_verts_ws = [&cam, rt_aspect, cam_near, cam_far] {
        std::array<Vector3, 8> ret;

        auto const near_world_forward = cam.position + cam.forward * cam_near;
        auto const far_world_forward = cam.position + cam.forward * cam_far;

        switch (cam.type) {
          case Camera::Type::Perspective: {
            auto const tan_half_fov = std::tan(ToRadians(cam.fov_vert_deg / 2.0f));
            auto const near_extent_y = cam_near * tan_half_fov;
            auto const near_extent_x = near_extent_y * rt_aspect;
            auto const far_extent_y = cam_far * tan_half_fov;
            auto const far_extent_x = far_extent_y * rt_aspect;

            ret[kFrustumVertexNearTopRight] = near_world_forward + cam.right * near_extent_x + cam.up *
                                              near_extent_y;
            ret[kFrustumVertexNearTopLeft] = near_world_forward - cam.right * near_extent_x + cam.up *
                                             near_extent_y;
            ret[kFrustumVertexNearBottomLeft] = near_world_forward - cam.right * near_extent_x - cam.up *
                                                near_extent_y;
            ret[kFrustumVertexNearBottomRight] =
              near_world_forward + cam.right * near_extent_x - cam.up * near_extent_y;
            ret[kFrustumVertexFarTopRight] = far_world_forward + cam.right * far_extent_x + cam.up *
                                             far_extent_y;
            ret[kFrustumVertexFarTopLeft] = far_world_forward - cam.right * far_extent_x + cam.up *
                                            far_extent_y;
            ret[kFrustumVertexFarBottomLeft] = far_world_forward - cam.right * far_extent_x - cam.up *
                                               far_extent_y;
            ret[kFrustumVertexFarBottomRight] = far_world_forward + cam.right * far_extent_x - cam.up *
                                                far_extent_y;
            break;
          }
          case Camera::Type::Orthographic: {
            auto const extent_x = cam.size_vert / 2.0f;
            auto const extent_y = extent_x / rt_aspect;

            ret[kFrustumVertexNearTopRight] = near_world_forward + cam.right * extent_x + cam.up * extent_y;
            ret[kFrustumVertexNearTopLeft] = near_world_forward - cam.right * extent_x + cam.up * extent_y;
            ret[kFrustumVertexNearBottomLeft] = near_world_forward - cam.right * extent_x - cam.up * extent_y;
            ret[kFrustumVertexNearBottomRight] =
              near_world_forward + cam.right * extent_x - cam.up * extent_y;
            ret[kFrustumVertexFarTopRight] = far_world_forward + cam.right * extent_x + cam.up * extent_y;
            ret[kFrustumVertexFarTopLeft] = far_world_forward - cam.right * extent_x + cam.up * extent_y;
            ret[kFrustumVertexFarBottomLeft] = far_world_forward - cam.right * extent_x - cam.up * extent_y;
            ret[kFrustumVertexFarBottomRight] = far_world_forward + cam.right * extent_x - cam.up * extent_y;
            break;
          }
        }

        return ret;
      }();

      auto const frustum_depth = cam_far - cam_near;

      for (auto cascade_idx = 0u; cascade_idx < cascade_count; cascade_idx++) {
        // cascade vertices in world space
        auto const cascade_verts_ws =
          [&frustum_verts_ws, &shadow_cascade_boundaries, cascade_idx, cam_near, frustum_depth] {
            auto const [cascade_near, cascade_far] = shadow_cascade_boundaries[cascade_idx];

            auto const cascade_near_norm = (cascade_near - cam_near) / frustum_depth;
            auto const cascade_far_norm = (cascade_far - cam_near) / frustum_depth;

            std::array<Vector3, 8> ret;

            for (auto j = 0; j < 4; j++) {
              auto const& from = frustum_verts_ws[j];
              auto const& to = frustum_verts_ws[j + 4];

              ret[j] = Lerp(from, to, cascade_near_norm);
              ret[j + 4] = Lerp(from, to, cascade_far_norm);
            }

            return ret;
          }();

        auto cascade_center_ws = Vector3::Zero();

        for (auto const& cascade_vert_ws : cascade_verts_ws) {
          cascade_center_ws += cascade_vert_ws;
        }

        cascade_center_ws /= 8.0f;

        auto sphere_radius = 0.0f;

        for (auto const& cascade_vert_ws : cascade_verts_ws) {
          sphere_radius = std::max(sphere_radius, Distance(cascade_center_ws, cascade_vert_ws));
        }

        auto const world_units_per_texel = sphere_radius * 2.0f / static_cast<float>(shadow_map_size);

        auto const up = CalculateShadowUpVector(light.direction);

        auto shadow_view_mtx = Matrix4::LookTo(Vector3::Zero(), light.direction, up);
        cascade_center_ws = Vector3{Vector4{cascade_center_ws, 1} * shadow_view_mtx};
        cascade_center_ws /= world_units_per_texel;
        cascade_center_ws[0] = std::floor(cascade_center_ws[0]);
        cascade_center_ws[1] = std::floor(cascade_center_ws[1]);
        cascade_center_ws *= world_units_per_texel;
        // shadowViewMtx is only rotation, transpose is its inverse
        cascade_center_ws = Vector3{Vector4{cascade_center_ws, 1} * shadow_view_mtx.Transpose()};

        auto const shadow_near_clip = -sphere_radius - light.shadow_extension;
        auto const shadow_far_clip = sphere_radius;

        shadow_view_mtx = Matrix4::LookTo(cascade_center_ws, light.direction, up);
        auto const shadow_proj_mtx = TransformProjectionMatrixForRendering(Matrix4::OrthographicOffCenter(
          -sphere_radius, sphere_radius, sphere_radius, -sphere_radius, shadow_near_clip, shadow_far_clip));

        auto const shadow_view_proj_mtx = shadow_view_mtx * shadow_proj_mtx;

        Frustum const shadow_frustum_ws{shadow_view_proj_mtx};

        D3D12_VIEWPORT const shadow_viewport{
          .TopLeftX = 0,
          .TopLeftY = 0,
          .Width = static_cast<float>(shadow_map_size),
          .Height = static_cast<float>(shadow_map_size),
          .MinDepth = 0,
          .MaxDepth = 1
        };

        D3D12_RECT const shadow_scissor{
          .left = 0,
          .top = 0,
          .right = static_cast<LONG>(shadow_map_size),
          .bottom = static_cast<LONG>(shadow_map_size)
        };

        views.emplace_back(shadow_view_mtx, shadow_proj_mtx, shadow_view_proj_mtx, shadow_frustum_ws, shadow_viewport,
          shadow_scissor, shadow_near_clip, shadow_far_clip);
      }

      local_visible_light_idx = i;
      break;
    }
  }

  if (!local_visible_light_idx) {
    return std::nullopt;
  }

  return PreparedDirectionalShadows{
    .local_culled_light_idx = *local_visible_light_idx,
    .first_view = first_view,
    .view_count = cascade_count
  };
}


auto SceneRenderer::PreparePositionalShadows(
  std::span<LightData const> const lights,
  std::span<std::uint32_t const> const cam_culled_light_indices,
  CameraView const& cam,
  RenderView const& cam_view,
  float const shadow_distance,
  std::uint32_t const atlas_size,
  std::vector<RenderView>& views,
  std::vector<PreparedPositionalShadow>& shadows
) -> std::uint32_t {
  auto const first_shadow = static_cast<std::uint32_t>(shadows.size());
  auto const shadow_count = GeneratePositionalShadowCandidates(lights, cam_culled_light_indices, cam, cam_view,
    shadow_distance, shadows);

  AllocatePositionalShadows(lights, cam_culled_light_indices, atlas_size, shadows, views);

  // Remove shadows that failed to get any allocation

  auto const first = shadows.begin() + first_shadow;
  auto const last = first + shadow_count;

  auto const [new_end, old_end] = std::ranges::remove_if(first, last, [](auto const& shadow) {
    return shadow.allocated_mask == 0;
  });

  auto const deleted_count = std::distance(new_end, old_end);
  shadows.erase(new_end, old_end);

  return shadow_count - static_cast<std::uint32_t>(deleted_count);
}


auto SceneRenderer::GeneratePositionalShadowCandidates(
  std::span<LightData const> const lights,
  std::span<std::uint32_t const> const cam_culled_light_indices,
  CameraView const& cam,
  RenderView const& cam_view,
  float const shadow_distance,
  std::vector<PreparedPositionalShadow>& shadows
) -> std::uint32_t {
  // return [0, 1] normalized screen coverage
  auto const computeScreenCoverage = [&cam, &cam_view](std::span<Vector3 const> const vertices_ws) -> float {
    if (auto const [min_ws, max_ws] = AABB::FromVertices(vertices_ws);
      min_ws[0] <= cam.position[0] && min_ws[1] <= cam.position[1] && min_ws[2] <= cam.position[2] &&
      max_ws[0] >= cam.position[0] && max_ws[1] >= cam.position[1] && max_ws[2] >= cam.position[2]) {
      return 1.0f;
    }

    Vector2 constexpr bottom_left{-1, -1};
    Vector2 constexpr top_right{1, 1};

    Vector2 min{std::numeric_limits<float>::max()};
    Vector2 max{std::numeric_limits<float>::lowest()};

    for (auto& vertex : vertices_ws) {
      Vector4 vertex4{vertex, 1};
      vertex4 *= cam_view.view_proj_mtx;
      auto const projected = Vector2{vertex4} / vertex4[3];
      min = Clamp(Min(min, projected), bottom_left, top_right);
      max = Clamp(Max(max, projected), bottom_left, top_right);
    }

    auto const width = max[0] - min[0];
    auto const height = max[1] - min[1];

    auto const area = width * height;
    return std::clamp(area / 4.0f, 0.0f, 1.0f);
  };

  auto const classifyScreenCoverage = [](float const coverage) -> std::optional<std::uint32_t> {
    if (coverage >= 1) {
      return std::make_optional(0u);
    }
    if (coverage >= 0.25f) {
      return std::make_optional(1u);
    }
    if (coverage >= 0.0625f) {
      return std::make_optional(2u);
    }
    if (coverage >= 0.015625f) {
      return std::make_optional(3u);
    }

    return std::nullopt;
  };

  shadow_alloc_candidates_.clear();
  std::uint32_t shadows_created{0};

  for (auto i = 0uz; i < cam_culled_light_indices.size(); ++i) {
    if (auto const& light = lights[cam_culled_light_indices[i]];
      light.casts_shadow && (light.type == LightComponent::Type::Spot || light.type == LightComponent::Type::Point)) {
      // Skip the light if its bounding sphere is farther than the shadow distance
      if (auto const cam_to_light_dir{Normalize(light.position - cam.position)};
        Distance(light.position - cam_to_light_dir * light.range, cam.position) > shadow_distance) {
        continue;
      }

      // Whether this light generated any shadow candidates
      auto has_candidates = false;

      if (light.type == LightComponent::Type::Spot) {
        auto light_vertices = CalculateSpotLightLocalVertices(light.range, light.outer_angle);

        for (auto const model_mtx_no_scale = light.local_to_world_mtx_no_scale; auto& vertex : light_vertices) {
          vertex = Vector3{Vector4{vertex, 1} * model_mtx_no_scale};
        }

        auto const screen_coverage = computeScreenCoverage(light_vertices);

        if (auto const res_class = classifyScreenCoverage(screen_coverage)) {
          auto const cam_dist = Distance(cam.position, light.position);
          shadow_alloc_candidates_.emplace_back(static_cast<std::uint32_t>(shadows.size()), 0, *res_class,
            screen_coverage, cam_dist);
          has_candidates = true;
        }
      } else if (light.type == LightComponent::Type::Point) {
        for (auto j = 0; j < 6; j++) {
          std::array static const face_bounds_rotations{
            Quaternion::FromAxisAngle(Vector3::Up(), ToRadians(90)), // +X
            Quaternion::FromAxisAngle(Vector3::Up(), ToRadians(-90)), // -X
            Quaternion::FromAxisAngle(Vector3::Right(), ToRadians(-90)), // +Y
            Quaternion::FromAxisAngle(Vector3::Right(), ToRadians(90)), // -Y
            Quaternion{}, // +Z
            Quaternion::FromAxisAngle(Vector3::Up(), ToRadians(180)) // -Z
          };

          std::array const shadow_frustum_vertices{
            face_bounds_rotations[j].Rotate(Vector3{light.range, light.range, light.range}) + light.position,
            face_bounds_rotations[j].Rotate(Vector3{-light.range, light.range, light.range}) + light.position,
            face_bounds_rotations[j].Rotate(Vector3{-light.range, -light.range, light.range}) + light.position,
            face_bounds_rotations[j].Rotate(Vector3{light.range, -light.range, light.range}) + light.position,
            light.position,
          };

          auto const screen_coverage = computeScreenCoverage(shadow_frustum_vertices);

          if (auto const res_class = classifyScreenCoverage(screen_coverage)) {
            auto const cam_dist = std::max(0.0f, Distance(cam.position, light.position) - light.range);
            shadow_alloc_candidates_.emplace_back(static_cast<std::uint32_t>(shadows.size()), j, *res_class,
              screen_coverage, cam_dist);
            has_candidates = true;
          }
        }
      }

      // If the light has any shadow allocation candidates, generate a structure for it
      if (has_candidates) {
        shadows.emplace_back(static_cast<std::uint32_t>(i), 0, std::array{0u, 0u, 0u, 0u, 0u, 0u});
        ++shadows_created;
      }
    }
  }

  return shadows_created;
}


auto SceneRenderer::AllocatePositionalShadows(
  std::span<LightData const> const lights,
  std::span<unsigned const> const cam_culled_light_indices,
  std::uint32_t const shadow_atlas_size,
  std::span<PreparedPositionalShadow> const shadows,
  std::vector<RenderView>& views
) -> void {
  std::ranges::sort(shadow_alloc_candidates_, [](auto const& lhs, auto const& rhs) {
    if (lhs.priority > rhs.priority) {
      return true;
    }

    if (lhs.priority < rhs.priority) {
      return false;
    }

    return lhs.camera_distance < rhs.camera_distance;
  });

  // Allocation strategy
  // The atlas is presumed to be square.
  // The atlas is divided into 4 equal sized square quadrants.
  // These are subdivided into 1, 4, 16, and 64 equal sized square allocation slots respectively.
  // Most important shadows go into the biggest allocation slots, while less important
  // ones go into smaller slots.

  std::uint32_t constexpr static atlas_subdiv{2};
  auto constexpr static num_res_classes{atlas_subdiv * atlas_subdiv};
  std::array<std::uint32_t, num_res_classes> constexpr static quadrant_subdivs{1, 2, 4, 8};
  // ReSharper disable once CppTemplateArgumentsCanBeDeduced
  // Deliberately disabled to keep size and initializer in sync
  std::array<std::uint32_t, num_res_classes> constexpr static max_allocations_per_class{
    quadrant_subdivs[0] * quadrant_subdivs[0],
    quadrant_subdivs[1] * quadrant_subdivs[1],
    quadrant_subdivs[2] * quadrant_subdivs[2],
    quadrant_subdivs[3] * quadrant_subdivs[3],
  };
  std::array<std::uint32_t, num_res_classes> allocations_per_class{0, 0, 0, 0};

  auto const make_guarded_projection = [](Matrix4 const& proj_mtx, float const alloc_size) {
    // Create a 4 pixel band around each allocation to prevent seams at the edges of shadow maps.
    // We create a projection matrix that covers a slightly wider area than required, effectively
    // reducing the pixels covered by the shadowed area. The band then contains useful shadow data.
    // This allows PCF and other shadow filtering kernels to sample the edges safely.

    auto constexpr static guard_texels = 4.0f;
    assert(alloc_size > 2.0f * guard_texels);
    auto const projection_scale = (alloc_size - 2.0f * guard_texels) / alloc_size;
    return proj_mtx * Matrix4::Scale(Vector3{projection_scale, projection_scale, 1.0f});
  };

  auto const add_shadow_view = [&]
  (std::uint32_t const res_class, Matrix4 const& view_mtx, Matrix4 const& proj_mtx, float const near_plane,
   float const far_plane, std::uint32_t const shadow_idx, PreparedPositionalShadow& shadow) {
    Vector2 const quadrant_idx{
      res_class % atlas_subdiv,
      res_class / atlas_subdiv
    };

    auto const quadrant_subdiv = quadrant_subdivs[res_class];
    auto const quadrant_occupant_count = allocations_per_class[res_class];

    Vector2 const alloc_idx{
      quadrant_occupant_count % quadrant_subdiv,
      quadrant_occupant_count / quadrant_subdiv
    };

    auto constexpr quadrant_size_norm{1.0f / static_cast<float>(atlas_subdiv)};
    auto const quadrant_offset_norm = quadrant_size_norm * quadrant_idx;

    auto const quadrant_element_size_norm = 1.0f / static_cast<float>(quadrant_subdiv);
    auto const quadrant_element_offset_norm = quadrant_element_size_norm * alloc_idx;

    auto const alloc_size = quadrant_size_norm * quadrant_element_size_norm * static_cast<float>(shadow_atlas_size);
    auto const alloc_offset = (quadrant_offset_norm + quadrant_element_offset_norm * quadrant_size_norm) *
                              static_cast<float>(shadow_atlas_size);

    D3D12_VIEWPORT const viewport{
      .TopLeftX = alloc_offset[0],
      .TopLeftY = alloc_offset[1],
      .Width = alloc_size,
      .Height = alloc_size,
      .MinDepth = 0,
      .MaxDepth = 1
    };

    D3D12_RECT const scissor{
      .left = static_cast<LONG>(alloc_offset[0]),
      .top = static_cast<LONG>(alloc_offset[1]),
      .right = static_cast<LONG>(alloc_offset[0] + alloc_size),
      .bottom = static_cast<LONG>(alloc_offset[1] + alloc_size)
    };

    auto const guarded_proj_mtx = make_guarded_projection(proj_mtx, alloc_size);
    auto const guarded_view_proj_mtx = view_mtx * guarded_proj_mtx;

    auto const view_idx = static_cast<std::uint32_t>(views.size());
    views.emplace_back(view_mtx, guarded_proj_mtx, guarded_view_proj_mtx, Frustum{guarded_view_proj_mtx}, viewport,
      scissor, near_plane, far_plane);

    shadow.allocated_mask |= 1 << shadow_idx;
    shadow.view_indices[shadow_idx] = view_idx;
  };

  for (auto const& candidate : shadow_alloc_candidates_) {
    assert(candidate.requested_res_class < num_res_classes);

    auto& shadow = shadows[candidate.prepared_shadow_idx];
    auto res_class = candidate.requested_res_class;

    while (res_class < num_res_classes) {
      if (auto& allocs_in_class = allocations_per_class[res_class];
        allocs_in_class < max_allocations_per_class[res_class]) {
        auto const& light = lights[cam_culled_light_indices[shadow.local_culled_light_idx]];

        if (light.type == LightComponent::Type::Spot) {
          auto const shadow_view_mtx = Matrix4::LookTo(light.position, light.direction,
            CalculateShadowUpVector(light.direction));
          auto const shadow_proj_mtx = TransformProjectionMatrixForRendering(
            Matrix4::PerspectiveFov(ToRadians(light.outer_angle), 1.0f, light.shadow_near_plane, light.range));
          add_shadow_view(res_class, shadow_view_mtx, shadow_proj_mtx, light.shadow_near_plane, light.range,
            candidate.shadow_idx, shadow);
          ++allocs_in_class;
          break;
        }

        if (light.type == LightComponent::Type::Point) {
          auto const shadow_view_mtx = MakeCubeFaceViewMatrices(light.position)[candidate.shadow_idx];
          auto const shadow_proj_mtx = TransformProjectionMatrixForRendering(
            Matrix4::PerspectiveFov(ToRadians(90), 1.0f, light.shadow_near_plane, light.range));
          add_shadow_view(res_class, shadow_view_mtx, shadow_proj_mtx, light.shadow_near_plane, light.range,
            candidate.shadow_idx, shadow);
          ++allocs_in_class;
          break;
        }
      }

      ++res_class;
    }
  }
}


auto SceneRenderer::EnsureCameraLightingBufferCapacity(
  wand::GraphicsDevice& device,
  DeferredReleaseQueue& release_queue,
  CameraLightingDataBuffer& storage,
  std::size_t const required_count
) -> void {
  if (required_count <= storage.cbvs.size()) {
    return;
  }

  auto constexpr stride = RoundToNextMultiple(
    sizeof(ShaderCameraLightingData),
    D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);

  static_assert(stride <= D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16);

  auto const new_capacity = GrowCapacity(storage.cbvs.size(), required_count);

  if (new_capacity > std::numeric_limits<UINT64>::max() / stride) {
    throw std::length_error{"Camera lighting buffer size overflow."};
  }

  auto new_buffer = device.CreateBuffer(wand::BufferDesc{
    .size = static_cast<UINT64>(new_capacity) * stride,
    .usage = wand::BufferUsage::kConstantBuffer |
             wand::BufferUsage::kCopyDestination
  }, wand::CpuAccess::kNone);

  std::vector<wand::SharedDeviceHandle<wand::BufferView>> new_cbvs;
  new_cbvs.reserve(new_capacity);

  for (auto i = 0uz; i < new_capacity; ++i) {
    new_cbvs.emplace_back(device.CreateBufferView(wand::BufferViewDesc{
      .region = {
        .offset = i * stride,
        .size = stride,
        .stride = 0
      },
      .usage = wand::BufferViewUsage::kConstantBuffer
    }, new_buffer));
  }

  release_queue.Release(storage.buf);
  storage.buf = std::move(new_buffer);
  storage.cbvs = std::move(new_cbvs);
}


auto SceneRenderer::RecordDirectionalShadows(
  ExtractedFrame const& frame_packet,
  RenderFrame const& frame,
  PreparedDirectionalShadows const& shadows,
  std::span<RenderView const> const views,
  wand::CommandList& cmd
) -> void {
  cmd.SetPipelineState(*shadow_pso_);
  cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, samp_idx), samp_af16_wrap_.Get());
  cmd.SetRenderTargets({}, dir_shadow_map_arr_->GetTex().get());
  cmd.ClearDepthStencil(*dir_shadow_map_arr_->GetTex(), D3D12_CLEAR_FLAG_DEPTH, DEPTH_CLEAR_VALUE, 0, {});

  auto const shadow_views = views.subspan(shadows.first_view, shadows.view_count);
  for (auto i = 0u; i < static_cast<std::uint32_t>(shadow_views.size()); ++i) {
    RecordDepthOnlyPass(frame_packet, frame, shadow_views[i], i, cmd);
  }
}


auto SceneRenderer::RecordPositionalShadows(
  ExtractedFrame const& frame_packet,
  RenderFrame const& frame,
  std::span<PreparedPositionalShadow const> const shadows,
  std::span<RenderView const> const views,
  wand::CommandList& cmd
) -> void {
  cmd.SetPipelineState(*shadow_pso_);
  cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, samp_idx), samp_af16_wrap_.Get());
  cmd.SetRenderTargets({}, pos_shadow_atlas_->GetTex().get());
  cmd.ClearDepthStencil(*pos_shadow_atlas_->GetTex(), D3D12_CLEAR_FLAG_DEPTH, DEPTH_CLEAR_VALUE, 0, {});

  for (auto const& shadow : shadows) {
    for (auto shadow_idx = 0u; shadow_idx < 6; shadow_idx++) {
      if ((shadow.allocated_mask & (1 << shadow_idx)) != 0) {
        RecordDepthOnlyPass(frame_packet, frame, views[shadow.view_indices[shadow_idx]], 0, cmd);
      }
    }
  }
}


auto SceneRenderer::SetPerFrameConstants(MappedConstantBuffer<ShaderPerFrameConstants>& cb,
                                         Vector3 const& ambient_light, float const skybox_intensity,
                                         ShadowParams const& shadow_params, Quaternion const& env_rotation) -> void {
  cb.GetData() = ShaderPerFrameConstants{
    .ambient_light_color = ambient_light, .skybox_intensity = skybox_intensity,
    .dir_shadow_cascade_count = shadow_params.cascade_count,
    .visualize_dir_shadow_cascades = shadow_params.visualize_cascades,
    .shadow_filtering_mode = ToShaderShadowFilteringMode(shadow_params.filtering_mode),
    .skybox_inv_rotation = Matrix4{env_rotation.Conjugate()}
  };
}


auto SceneRenderer::SetPerViewConstants(
  MappedConstantBuffer<ShaderPerViewConstants>& cb,
  RenderView const& view,
  Matrix4 const& prev_view_proj_mtx,
  int const rt_width,
  int const rt_height
) -> void {
  ShaderPerViewConstants data;
  data.viewMtx = view.view_mtx;
  data.invViewMtx = view.view_mtx.Inverse();
  data.projMtx = view.proj_mtx;
  data.invProjMtx = view.proj_mtx.Inverse();
  data.viewProjMtx = view.view_proj_mtx;
  data.invViewProjMtx = data.viewProjMtx.Inverse();
  data.prev_view_proj_mtx = prev_view_proj_mtx;

  for (auto i = 0; i < 6; i++) {
    data.frustum_planes_ws[i] = view.frustum_ws.GetPlanes()[i];
  }

  // View-space camera center: (0,0,0,1) for perspective, (0,0,-1,0) for ortho,
  // i.e. the direction back toward the viewer (the view looks down +Z).
  Vector4 const eye_vs{0, 0, -view.proj_mtx[3][3], view.proj_mtx[2][3]};
  data.eye_ws = eye_vs * data.invViewMtx;
  data.near_clip_plane = view.near_plane;
  data.far_clip_plane = view.far_plane;
  data.screenSize = Vector2{rt_width, rt_height};

  cb.GetData() = data;
}


auto SceneRenderer::SetPerInstanceConstants(
  MappedConstantBuffer<ShaderPerInstanceConstants>& cb,
  Matrix4 const& model_mtx,
  Matrix4 const& view_mtx,
  Matrix4 const& proj_mtx,
  Matrix4 const& prev_model_mtx,
  float const max_abs_scaling,
  bool const disable_meshlet_culling
) -> void {
  cb.GetData() = ShaderPerInstanceConstants{
    .modelMtx = model_mtx,
    .invTranspModelMtx = model_mtx.Inverse().Transpose(),
    .model_view_mtx = model_mtx * view_mtx,
    .model_view_proj_mtx = model_mtx * view_mtx * proj_mtx,
    .prev_model_mtx = prev_model_mtx,
    .max_abs_scaling = max_abs_scaling,
    .disable_meshlet_culling = disable_meshlet_culling
  };
}


auto SceneRenderer::RecreateColorTargetPipelines(DeferredReleaseQueue& release_queue,
                                                 DXGI_FORMAT const color_buffer_format) -> void {
  CD3DX12_RT_FORMAT_ARRAY const color_format{
    D3D12_RT_FORMAT_ARRAY{.RTFormats = {color_buffer_format}, .NumRenderTargets = 1}
  };

  release_queue.Release(deferred_lighting_pso_);
  deferred_lighting_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .vs = CD3DX12_SHADER_BYTECODE{&g_deferred_lighting_vs_bytes, ARRAYSIZE(g_deferred_lighting_vs_bytes)},
    .ps = CD3DX12_SHADER_BYTECODE{&g_deferred_lighting_ps_bytes, ARRAYSIZE(g_deferred_lighting_ps_bytes)},
    .depth_stencil_state = kDepthStencilReadNotEqual, .ds_format = kDepthFormat, .rt_formats = color_format
  }, sizeof(DeferredLightingDrawParams) / 4);


  release_queue.Release(skybox_pso_);
  skybox_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .ps = CD3DX12_SHADER_BYTECODE{&g_skybox_ps_bytes, ARRAYSIZE(g_skybox_ps_bytes)},
    .ms = CD3DX12_SHADER_BYTECODE{&g_skybox_ms_bytes, ARRAYSIZE(g_skybox_ms_bytes)},
    .depth_stencil_state = kDepthStencilWrite, .ds_format = kDepthFormat,
    .rasterizer_state = CD3DX12_RASTERIZER_DESC{
      D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_FRONT, FALSE, D3D12_DEFAULT_DEPTH_BIAS, D3D12_DEFAULT_DEPTH_BIAS_CLAMP,
      D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS, TRUE, TRUE, FALSE, 0, {}
    },
    .rt_formats = color_format
  }, sizeof(SkyboxDrawParams) / 4);

  pso_color_format_ = color_buffer_format;
}


auto SceneRenderer::ReleaseUnusedEnvironmentLighting(RenderFrame const& frame) -> void {
  std::erase_if(env_lighting_cache_, [&frame](auto const& entry) {
    return frame.GetNumber() - entry.second.last_used_frame > kEnvironmentLightingMaxUnusedFrames;
  });
}


auto SceneRenderer::CreatePerViewConstantBuffers(UINT const count) -> void {
  per_view_cbs_.reserve(per_view_cbs_.size() + count);

  for (UINT i{0}; i < count; i++) {
    per_view_cbs_.emplace_back(std::array{
        MappedConstantBuffer<ShaderPerViewConstants>{*device_},
        MappedConstantBuffer<ShaderPerViewConstants>{*device_}
      }
    );
  }
}


auto SceneRenderer::CreatePerInstanceConstantBuffers(UINT const count) -> void {
  per_inst_cbs_.reserve(per_inst_cbs_.size() + count);

  for (UINT i{0}; i < count; i++) {
    per_inst_cbs_.emplace_back(
      std::array{
        MappedConstantBuffer<ShaderPerInstanceConstants>{*device_},
        MappedConstantBuffer<ShaderPerInstanceConstants>{*device_}
      }
    );
  }
}


auto SceneRenderer::AcquirePerViewConstantBuffer(
  std::uint32_t const frame_idx) -> MappedConstantBuffer<ShaderPerViewConstants>& {
  if (next_per_view_cb_idx_ >= per_view_cbs_.size()) {
    CreatePerViewConstantBuffers(1);
  }

  return per_view_cbs_[next_per_view_cb_idx_++][frame_idx];
}


auto SceneRenderer::AcquirePerInstanceConstantBuffer(
  std::uint32_t const frame_idx) -> MappedConstantBuffer<ShaderPerInstanceConstants>& {
  if (next_per_instance_cb_idx_ >= per_inst_cbs_.size()) {
    CreatePerInstanceConstantBuffers(1);
  }

  return per_inst_cbs_[next_per_instance_cb_idx_++][frame_idx];
}


auto SceneRenderer::RecordGpuInitUploadWork(RenderFrame& frame, wand::CommandList& cmd) const -> void {
  // Upload White tex

  std::array<std::uint8_t, 4> constexpr white_tex_data{255, 255, 255, 255};

  frame.GetUploadArena().UploadTexture(cmd, white_tex_, 0, std::array{
    D3D12_SUBRESOURCE_DATA{white_tex_data.data(), sizeof(white_tex_data), sizeof(white_tex_data)}
  });

  cmd.Seal(*white_tex_);
}


auto SceneRenderer::RecordGpuInitWork(RenderFrame& frame) const -> void {
  // Draw BRDF integration map

  D3D12_VIEWPORT const brdf_integration_viewport{
    0.F, 0.F, static_cast<FLOAT>(kBrdfIntegrationMapSize), static_cast<FLOAT>(kBrdfIntegrationMapSize), 0.F, 1.F
  };

  D3D12_RECT const brdf_integration_scissor_rect{
    0, 0, kBrdfIntegrationMapSize, kBrdfIntegrationMapSize
  };

  auto& cmd{frame.AcquireCommandList()};
  cmd.Begin(brdf_integration_pso_.get());
  cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cmd.SetRenderTargets(std::array{static_cast<wand::Texture const*>(brdf_integration_map_.get())}, nullptr);
  cmd.SetViewports(std::span{&brdf_integration_viewport, 1});
  cmd.SetScissorRects(std::span{&brdf_integration_scissor_rect, 1});
  cmd.ClearRenderTarget(*brdf_integration_map_, std::array{0.F, 0.F, 0.F, 1.F}, {});
  cmd.DrawInstanced(3, 1, 0, 0);
  cmd.Seal(*brdf_integration_map_);
  cmd.End();

  frame.EnqueueCommandList(cmd);
}


auto SceneRenderer::RecordDepthOnlyPass(ExtractedFrame const& frame_packet, RenderFrame const& frame,
                                        RenderView const& view, std::uint32_t const rt_idx,
                                        wand::CommandList& cmd) -> void {
  cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, rt_idx), rt_idx);

  cmd.SetViewports(std::span{&view.viewport, 1});
  cmd.SetScissorRects(std::span{&view.scissor, 1});

  auto& per_view_cb{AcquirePerViewConstantBuffer(frame.GetIndex())};
  SetPerViewConstants(per_view_cb, view, {}, static_cast<int>(view.viewport.Width),
    static_cast<int>(view.viewport.Height));
  cmd.SetConstantBuffer(WAND_PARAM(DepthOnlyDrawParams, per_view_cb_idx), *per_view_cb.GetBufferView());

  for (auto const& inst : frame_packet.mesh_instances) {
    auto& per_inst_cb = AcquirePerInstanceConstantBuffer(frame.GetIndex());
    SetPerInstanceConstants(per_inst_cb, inst.local_to_world_mtx, view.view_mtx, view.proj_mtx, {},
      inst.max_abs_scaling, inst.disable_meshlet_culling);

    cmd.SetShaderResource(WAND_PARAM(DepthOnlyDrawParams, pos_buf_idx), *inst.streams.pos);
    cmd.SetShaderResource(WAND_PARAM(DepthOnlyDrawParams, uv_buf_idx), *inst.mesh->GetUvBuffer());
    cmd.SetShaderResource(WAND_PARAM(DepthOnlyDrawParams, vertex_idx_buf_idx), *inst.mesh->GetVertexIndexBuffer());
    cmd.SetShaderResource(WAND_PARAM(DepthOnlyDrawParams, prim_idx_buf_idx), *inst.mesh->GetPrimitiveIndexBuffer());
    cmd.SetShaderResource(WAND_PARAM(DepthOnlyDrawParams, meshlet_buf_idx), *inst.mesh->GetMeshletBuffer());
    cmd.SetShaderResource(WAND_PARAM(DepthOnlyDrawParams, cull_data_buf_idx), *inst.mesh->GetCullDataBuffer());
    cmd.SetPipelineParameter(WAND_PARAM(DepthOnlyDrawParams, idx32), inst.mesh->Has32BitIndices());

    cmd.SetConstantBuffer(WAND_PARAM(DepthOnlyDrawParams, per_inst_cb_idx), *per_inst_cb.GetBufferView());

    for (auto const& sm : inst.mesh->GetSubmeshes()) {
      if (sm.mtl_idx >= inst.materials.size() || !inst.materials[sm.mtl_idx]) {
        continue;
      }

      cmd.SetConstantBuffer(WAND_PARAM(DepthOnlyDrawParams, mtl_idx), *inst.materials[sm.mtl_idx]->GetBufferView());

      DrawSubmesh(sm, WAND_PARAM(DepthOnlyDrawParams, meshlet_count), WAND_PARAM(DepthOnlyDrawParams, meshlet_offset),
        WAND_PARAM(DepthOnlyDrawParams, base_vertex), cmd);
    }
  }
}


auto SceneRenderer::DrawSubmesh(RenderSubmesh const& submesh,
                                std::optional<wand::ParamField<UINT>> const meshlet_count_param_idx,
                                std::optional<wand::ParamField<UINT>> const meshlet_offset_param_idx,
                                std::optional<wand::ParamField<UINT>> const base_vertex_param_idx,
                                wand::CommandList& cmd) -> void {
  DrawSubmesh(submesh.meshlet_count, submesh.first_meshlet, submesh.base_vertex, meshlet_count_param_idx,
    meshlet_offset_param_idx, base_vertex_param_idx, cmd);
}


auto SceneRenderer::DrawSubmesh(UINT const submesh_meshlet_count, UINT const submesh_meshlet_offset,
                                UINT const submesh_base_vertex,
                                std::optional<wand::ParamField<UINT>> const meshlet_count_param_idx,
                                std::optional<wand::ParamField<UINT>> const meshlet_offset_param_idx,
                                std::optional<wand::ParamField<UINT>> const base_vertex_param_idx,
                                wand::CommandList& cmd) -> void {
  UINT constexpr max_dispatch_thread_group_count{65535};
  auto constexpr max_meshlet_count_per_dispatch{AS_THREAD_GROUP_SIZE * max_dispatch_thread_group_count};

  auto const submesh_meshlet_end{submesh_meshlet_offset + submesh_meshlet_count};

  for (auto meshlet_offset{submesh_meshlet_offset};
       meshlet_offset < submesh_meshlet_end;
       meshlet_offset += max_meshlet_count_per_dispatch) {
    auto const this_dispatch_meshlet_count{
      std::min(submesh_meshlet_end - meshlet_offset, max_meshlet_count_per_dispatch)
    };

    auto const this_dispatch_thread_group_count{DivRoundUp<UINT>(this_dispatch_meshlet_count, AS_THREAD_GROUP_SIZE)};

    if (meshlet_count_param_idx) {
      cmd.SetPipelineParameter(*meshlet_count_param_idx, this_dispatch_meshlet_count);
    }

    if (meshlet_offset_param_idx) {
      cmd.SetPipelineParameter(*meshlet_offset_param_idx, meshlet_offset);
    }

    if (base_vertex_param_idx) {
      cmd.SetPipelineParameter(*base_vertex_param_idx, submesh_base_vertex);
    }

    cmd.DispatchMesh(this_dispatch_thread_group_count, 1, 1);
  }
}
}
