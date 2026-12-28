#include "rendering/scene_renderer.hpp"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <ranges>
#include <type_traits>

#include "random.hpp"
#include "rendering/light_culling.hpp"
#include "rendering/pipeline_presets.hpp"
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
#include "rendering/shaders/generated/Debug/gizmos_line_vs.h"
#include "rendering/shaders/generated/Debug/gizmos_ps.h"
#else
#include "rendering/shaders/generated/Release/gizmos_line_vs.h"
#include "rendering/shaders/generated/Release/gizmos_ps.h"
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
  per_view_cb_allocator_{
    ConstantBufferAllocator<ShaderPerViewConstants>{device},
    ConstantBufferAllocator<ShaderPerViewConstants>{device}
  },
  common_samplers_{device},
  skinning_extractor_{instance_resolver, mesh_resolver},
  mesh_extractor_{instance_resolver, mesh_resolver, mtl_resolver},
  camera_setup_{device, view_state_registry},
  mesh_drawer_{device},
  skinning_pass_{device},
  ssao_pass_{device, rt_pool},
  ssr_pass_{device, rt_pool},
  taa_pass_{device, rt_pool},
  skybox_pass_{device},
  height_fog_pass_{device},
  ibl_bake_pass_{device},
  shadow_pass_{device, mesh_drawer_},
  gbuffer_pass_{device, rt_pool, mesh_drawer_},
  deferred_lighting_pass_{device, rt_pool},
  post_process_pass_{device} {
  white_tex_ = device_->CreateTexture(wand::TextureDesc{
    .dimension = wand::TextureDimension::k2D, .width = 1, .height = 1, .depth_or_array_size = 1, .mip_levels = 1,
    .format = DXGI_FORMAT_R8G8B8A8_UNORM, .sample_count = 1,
    .component_mapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .depth_stencil = false, .render_target = false,
    .shader_resource = true, .unordered_access = false
  }, wand::CpuAccess::kNone, nullptr);

  line_gizmo_pso_ = device_->CreatePipelineState(wand::PipelineDesc{
    .primitive_topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE,
    .vs = CD3DX12_SHADER_BYTECODE{&g_gizmos_line_vs_bytes, ARRAYSIZE(g_gizmos_line_vs_bytes)},
    .ps = CD3DX12_SHADER_BYTECODE{&g_gizmos_ps_bytes, ARRAYSIZE(g_gizmos_ps_bytes)},
    .depth_stencil_state = kDepthStencilDisabled,
    .rt_formats = CD3DX12_RT_FORMAT_ARRAY{D3D12_RT_FORMAT_ARRAY{.RTFormats = {kSdrTargetFormat}, .NumRenderTargets = 1}}
  }, sizeof(GizmoDrawParams) / 4);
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
  packet.bake_ibl = false;
  packet.fog = std::nullopt;

  if (auto const env_comp = render_world.GetEnvironmentComponent()) {
    packet.ambient_light = env_comp->GetAmbientLightVector();

    if (env_comp->IsFogEnabled()) {
      packet.fog = ShaderFog{
        .color = env_comp->GetFogColor(),
        .density = env_comp->GetFogDensity(),
        .base_height = env_comp->GetFogBaseHeight(),
        .height_falloff = env_comp->GetFogHeightFalloff()
      };
    }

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
            packet.bake_ibl = true;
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
  auto& view_cb_allocator = per_view_cb_allocator_[frame.GetIndex()];
  view_cb_allocator.Reset();

  // Prepare primary views
  camera_setup_.Prepare(packet.camera_views, frame, view_cb_allocator, prepared_frame_.cameras);

  // Cull lights for primary views
  CullLights(prepared_frame_.cameras, packet.light_data, prepared_frame_.camera_lights, prepared_frame_.culled_lights);

  // Prepare shadow views
  shadow_setup_.Prepare(packet.camera_views, prepared_frame_.cameras, packet.light_data, prepared_frame_.culled_lights,
    prepared_frame_.camera_lights, packet.render_settings.shadow, view_cb_allocator, prepared_frame_.camera_shadows,
    prepared_frame_.pos_shadows);

  // Run prepare on passes

  skinning_pass_.PrepareFrame(cmd, frame, packet.skinning_instances);
  deferred_lighting_pass_.PrepareFrame(cmd, frame, packet.render_settings, packet.light_data, prepared_frame_.cameras,
    prepared_frame_.camera_lights, prepared_frame_.camera_shadows, prepared_frame_.culled_lights,
    prepared_frame_.pos_shadows);

  if (packet.render_settings.ssao_enabled) {
    ssao_pass_.PrepareFrame(cmd, frame, packet.render_settings.ssao);
  }

  if (packet.render_settings.ssr_enabled) {
    ssr_pass_.PrepareFrame(cmd, frame, packet.render_settings);
  }

  if (packet.skybox_cubemap) {
    skybox_pass_.PrepareFrame(frame, packet.render_settings);
  }

  if (packet.fog) {
    height_fog_pass_.PrepareFrame(frame, packet.render_settings);
  }

  // Reset mesh drawer

  mesh_drawer_.BeginFrame(frame.GetIndex());

  // Work needed for initialization

  if (!gpu_init_upload_work_recorded_) {
    RecordGpuInitUploadWork(frame, cmd);
    gpu_init_upload_work_recorded_ = true;
  }

  cmd.End();
  frame.EnqueueCommandList(cmd);
}


auto SceneRenderer::RecordFrame(RenderFrame& frame) -> void {
  if (!gpu_init_work_recorded_) {
    RecordGpuInitWork(frame);
    gpu_init_work_recorded_ = true;
  }

  auto const frame_idx{frame.GetIndex()};

  auto& frame_packet{frame_packets_[frame_idx]};

  // Clears all render targets, dispatches skinning and draws irradiance and prefiltered env maps if needed.
  auto& prepass_cmd{frame.AcquireCommandList()};
  prepass_cmd.Begin(nullptr);

  std::ranges::for_each(frame_packet.unique_render_targets, [&prepass_cmd](std::shared_ptr<RenderTarget> const& rt) {
    prepass_cmd.ClearRenderTarget(*rt->GetColorTex(), rt->GetDesc().color_clear_value, {});
  });

  skinning_pass_.Record(prepass_cmd, frame, frame_packet.skinning_instances);

  if (frame_packet.bake_ibl) {
    ibl_bake_pass_.Record(prepass_cmd, common_samplers_, {
      .env_map = frame_packet.skybox_cubemap.get(),
      .irradiance_map = frame_packet.irradiance_map.get(),
      .prefiltered_env_map = frame_packet.prefiltered_env_map.get()
    });
  }

  prepass_cmd.End();
  frame.EnqueueCommandList(prepass_cmd);

  auto& per_frame_cb{per_frame_cbs_[frame_idx]};
  SetPerFrameConstants(per_frame_cb, frame_packet.ambient_light, frame_packet.skybox_intensity,
    frame_packet.render_settings.shadow, frame_packet.env_rotation, frame_packet.fog);

  for (auto const [cam_idx, prepared_cam] : std::views::enumerate(prepared_frame_.cameras)) {
    // Compute render target dimensions

    auto const transient_rt_width = static_cast<UINT>(prepared_cam.view.viewport.Width);
    auto const transient_rt_height = static_cast<UINT>(prepared_cam.view.viewport.Height);

    CD3DX12_VIEWPORT const transient_viewport{
      0.0f, 0.0f, static_cast<FLOAT>(transient_rt_width), static_cast<FLOAT>(transient_rt_height)
    };

    CD3DX12_RECT const transient_scissor{
      0, 0, static_cast<LONG>(transient_rt_width), static_cast<LONG>(transient_rt_height)
    };

    // Allocate render targets

    auto const depth_sample_rt = rt_pool_->Acquire({
      .width = transient_rt_width, .height = transient_rt_height, .color_format = std::nullopt,
      .depth_stencil_format = kDepthFormat, .sample_count = 1, .debug_name = L"Camera Depth Sample RenderTarget",
      .enable_unordered_access = false, .color_clear_value = {0.0f, 0.0f, 0.0f, 0.0f},
      .depth_clear_value = DEPTH_CLEAR_VALUE
    }, frame);

    // Command list for the camera
    auto& cam_cmd{frame.AcquireCommandList()};
    cam_cmd.Begin(nullptr);
    cam_cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // Shadow pass
    auto const& cam_shadows = prepared_frame_.camera_shadows[cam_idx];
    auto const [dir_shadow_map, pos_shadow_atlas] = shadow_pass_.Record(cam_cmd, common_samplers_,
      frame_packet.mesh_instances, cam_shadows, frame_packet.render_settings.shadow.cascade_count,
      prepared_frame_.pos_shadows);

    cam_cmd.SetViewports(std::span{static_cast<D3D12_VIEWPORT const*>(&transient_viewport), 1});
    cam_cmd.SetScissorRects(std::span{static_cast<D3D12_RECT const*>(&transient_scissor), 1});

    // GBuffer and velocity pass

    auto const [gbuffer0_tex, gbuffer1_tex, gbuffer2_tex, gbuffer3_tex, velocity_tex, depth_tex] = gbuffer_pass_.Record(
      cam_cmd, frame, common_samplers_, frame_packet.mesh_instances, prepared_cam);

    // Duplicate depth texture so that we can sample it and use it for depth test at the same time.
    // This is only a workaround, the ideal would be to transition the depth texture to a simultaneous
    // shader reource/depth read state, but the current architecture doesn't allow that.
    cam_cmd.CopyTexture(*depth_sample_rt->GetDepthStencilTex(), *depth_tex);

    auto ssao_tex = static_cast<wand::Texture const*>(white_tex_.get());

    // SSAO pass
    if (frame_packet.render_settings.ssao_enabled) {
      auto const ssao_output = ssao_pass_.Record(cam_cmd, prepared_cam.view, frame, frame_packet.render_settings.ssao,
        common_samplers_, {
          .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
          .gbuffer1_tex = gbuffer1_tex
        });

      ssao_tex = ssao_output.ssao_tex;
    }

    // Deferred lighting pass
    auto const [hdr_color_tex] = deferred_lighting_pass_.Record(cam_cmd, frame, common_samplers_, prepared_cam, cam_idx,
      {
        .gbuffer0_tex = gbuffer0_tex,
        .gbuffer1_tex = gbuffer1_tex,
        .gbuffer2_tex = gbuffer2_tex,
        .gbuffer3_tex = gbuffer3_tex,
        .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
        .depth_write_tex = depth_tex,
        .ssao_tex = ssao_tex,
        .dir_shadow_map = dir_shadow_map,
        .pos_shadow_atlas = pos_shadow_atlas,
        .per_frame_cbv = per_frame_cb.GetBufferView().get(),
        .irradiance_map = frame_packet.irradiance_map.get(),
        .prefiltered_env_map = frame_packet.prefiltered_env_map.get(),
        .brdf_integration_map = &ibl_bake_pass_.GetBrdfIntegrationMap(),
        .background_color = frame_packet.background_color
      });

    // SSR pass
    if (frame_packet.render_settings.ssr_enabled) {
      ssr_pass_.Record(cam_cmd, prepared_cam.view, frame, frame_packet.render_settings, common_samplers_, {
        .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
        .depth_write_tex = depth_tex,
        .color_hdr_tex = hdr_color_tex,
        .gbuffer1_tex = gbuffer1_tex,
        .gbuffer2_tex = gbuffer2_tex
      });
    }

    // Skybox pass
    if (frame_packet.skybox_cubemap) {
      skybox_pass_.Record(cam_cmd, prepared_cam.view, common_samplers_, {
        .env_map = frame_packet.skybox_cubemap.get(),
        .depth_write_tex = depth_tex,
        .target_tex = hdr_color_tex,
        .per_frame_cbv = per_frame_cb.GetBufferView().get()
      });
    }

    // Height fog pass
    if (frame_packet.fog) {
      height_fog_pass_.Record(cam_cmd, prepared_cam.view, {
        .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
        .target_tex = hdr_color_tex,
        .per_frame_cbv = per_frame_cb.GetBufferView().get()
      });
    }

    // TAA

    auto const [post_process_input_tex] = taa_pass_.Record(cam_cmd, frame, common_samplers_, {
      .color_hdr_tex = hdr_color_tex,
      .depth_sample_tex = depth_sample_rt->GetDepthStencilTex().get(),
      .velocity_tex = velocity_tex,
      .cam = &prepared_cam
    });

    // Post-processing pass

    post_process_pass_.Record(cam_cmd, prepared_cam.view, common_samplers_, frame_packet.render_settings, {
      .in_tex = post_process_input_tex,
      .out_tex = prepared_cam.rt->GetColorTex().get()
    });

    // Gizmo pass

    if (frame_packet.gizmo_data.line_count > 0) {
      cam_cmd.SetPipelineState(*line_gizmo_pso_);
      cam_cmd.SetShaderResource(WAND_PARAM(GizmoDrawParams, vertex_buf_idx),
        *line_gizmo_vertex_data_buffers_[frame_idx].GetBufferView());
      cam_cmd.SetShaderResource(WAND_PARAM(GizmoDrawParams, color_buf_idx),
        *gizmo_color_buffers_[frame_idx].GetBufferView());
      cam_cmd.SetConstantBuffer(WAND_PARAM(GizmoDrawParams, per_view_cb_idx), *prepared_cam.view.cb);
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


auto SceneRenderer::GetRenderSettings() const noexcept -> RenderSettings const& {
  return render_settings_;
}


auto SceneRenderer::SetRenderSettings(RenderSettings const& settings) noexcept -> void {
  render_settings_ = settings;

  render_settings_.gamma = std::clamp(settings.gamma, 0.01f, 5.0f);

  auto& shadow = render_settings_.shadow;
  shadow.distance = std::max(shadow.distance, 0.0f);
  shadow.cascade_count = std::clamp(shadow.cascade_count, 1u, MAX_CASCADE_COUNT);

  // Setting the splits one by one would clamp each of them against its old neighbors.
  auto min_split = 0.0f;
  for (auto& split : shadow.normalized_cascade_splits) {
    split = std::clamp(split, min_split, 1.0f);
    min_split = split;
  }

  auto& ssao = render_settings_.ssao;
  ssao.radius = std::max(ssao.radius, std::numeric_limits<float>::min());
  ssao.bias = std::max(ssao.bias, 0.0f);
  ssao.power = std::max(ssao.power, std::numeric_limits<float>::min());
  ssao.sample_count = std::max(ssao.sample_count, 1u);

  auto& ssr = render_settings_.ssr;
  ssr.max_roughness = std::clamp(ssr.max_roughness, 0.0f, 1.0f);
  ssr.thickness_vs = std::max(ssr.thickness_vs, 0.0f);
  ssr.stride = std::max(ssr.stride, 1.0f);
  ssr.max_trace_dist_vs = std::max(ssr.max_trace_dist_vs, 1.0f);
  ssr.ray_start_bias_vs = std::max(ssr.ray_start_bias_vs, 0.0f);
}


auto SceneRenderer::IsUsingPreciseColorFormat() const noexcept -> bool {
  return render_settings_.IsUsingPreciseColorFormat();
}


auto SceneRenderer::SetUsePreciseColorFormat(bool const precise) noexcept -> void {
  render_settings_.SetUsePreciseColorFormat(precise);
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
  return render_settings_.gamma;
}


auto SceneRenderer::SetGamma(f32 const gamma) noexcept -> void {
  render_settings_.gamma = gamma;
}


auto SceneRenderer::SetPerFrameConstants(MappedConstantBuffer<ShaderPerFrameConstants>& cb,
                                         Vector3 const& ambient_light, float const skybox_intensity,
                                         ShadowParams const& shadow_params, Quaternion const& env_rotation,
                                         std::optional<ShaderFog> const& fog) -> void {
  cb.GetData() = ShaderPerFrameConstants{
    .ambient_light_color = ambient_light, .skybox_intensity = skybox_intensity,
    .dir_shadow_cascade_count = shadow_params.cascade_count,
    .visualize_dir_shadow_cascades = shadow_params.visualize_cascades,
    .shadow_filtering_mode = ToShaderShadowFilteringMode(shadow_params.filtering_mode),
    .skybox_inv_rotation = Matrix4{env_rotation.Conjugate()},
    // Zero density disables fog. The falloff must be nonzero because the shaders divide by it.
    .fog = fog.value_or(ShaderFog{.height_falloff = 1.0f})
  };
}


auto SceneRenderer::ReleaseUnusedEnvironmentLighting(RenderFrame const& frame) -> void {
  std::erase_if(env_lighting_cache_, [&frame](auto const& entry) {
    return frame.GetNumber() - entry.second.last_used_frame > kEnvironmentLightingMaxUnusedFrames;
  });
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
  auto& cmd = frame.AcquireCommandList();
  cmd.Begin(nullptr);
  ibl_bake_pass_.RecordBrdfIntegration(cmd);
  cmd.End();
  frame.EnqueueCommandList(cmd);
}
}
