#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "rendering/prepared_frame.hpp"
#include "rendering/render_settings.hpp"
#include "rendering/scene_snapshot.hpp"
#include "rendering/ShadowCascadeBoundary.hpp"

struct ShaderPerViewConstants;


namespace sorcery::rendering {
template<typename T>
class ConstantBufferAllocator;


class ShadowSetup {
public:
  auto Prepare(
    std::span<CameraView const> cam_views,
    std::span<PreparedCamera const> cameras,
    std::span<LightData const> lights,
    std::span<std::uint32_t const> culled_lights,
    std::span<CameraLights const> cam_lights,
    ShadowParams const& settings,
    ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc,
    std::vector<CameraShadows>& cam_shadows,
    std::vector<PreparedPositionalShadow>& pos_shadows
  ) -> void;

private:
  struct ShadowAllocCandidate {
    std::uint32_t prepared_shadow_idx;
    std::uint32_t shadow_idx;

    // 0 is greatest resolution, N is the lowest
    std::uint32_t requested_res_class;

    // Higher priority requests have a stronger claim
    // on their requested resolution tier.
    float priority;

    // How far the light is from the camera.
    float camera_distance;
  };


  [[nodiscard]] static
  auto CalculateCameraShadowCascadeBoundaries(
    PreparedCamera const& cam,
    ShadowParams const& shadow_params
  ) -> ShadowCascadeBoundaries;

  [[nodiscard]] static
  auto PrepareDirectionalShadows(
    std::span<LightData const> lights,
    std::span<unsigned const> cam_culled_light_indices,
    CameraView const& cam,
    ShadowCascadeBoundaries const& shadow_cascade_boundaries,
    float rt_aspect,
    std::uint32_t cascade_count,
    std::uint32_t shadow_map_size,
    ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc
  ) -> std::optional<PreparedDirectionalShadows>;

  // Returns the number of shadows placed in the output container.
  [[nodiscard]]
  auto PreparePositionalShadows(
    std::span<LightData const> lights,
    std::span<std::uint32_t const> cam_culled_light_indices,
    CameraView const& cam,
    RenderView const& cam_view,
    float shadow_distance,
    std::uint32_t atlas_size,
    ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc,
    std::vector<PreparedPositionalShadow>& shadows
  ) -> std::uint32_t;

  // Returns how many lights shadows were created for.
  [[nodiscard]]
  auto GeneratePositionalShadowCandidates(
    std::span<LightData const> lights,
    std::span<std::uint32_t const> cam_culled_light_indices,
    CameraView const& cam,
    RenderView const& cam_view,
    float shadow_distance,
    std::vector<PreparedPositionalShadow>& shadows
  ) -> std::uint32_t;

  auto AllocatePositionalShadows(
    std::span<LightData const> lights,
    std::span<unsigned const> cam_culled_light_indices,
    std::uint32_t shadow_atlas_size,
    ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc,
    std::span<PreparedPositionalShadow> shadows
  ) -> void;


  std::vector<ShadowAllocCandidate> shadow_alloc_candidates_;
};
}
