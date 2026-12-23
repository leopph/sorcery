#include "shadow_setup.hpp"

#include "render_view_factory.hpp"
#include "rendering/projection_utils.hpp"
#include "rendering/shadow_map_config.hpp"
#include "sorcery/Math.hpp"


namespace sorcery::rendering {
namespace {
[[nodiscard]] auto CalculateShadowUpVector(Vector3 const& light_dir) noexcept -> Vector3 {
  auto constexpr threshold = 0.99f;
  auto const dot = Dot(light_dir, Vector3::Up());
  return dot > threshold ? Vector3::Backward() : dot < -threshold ? Vector3::Forward() : Vector3::Up();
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
}


auto ShadowSetup::Prepare(
  std::span<CameraView const> const cam_views,
  std::span<PreparedCamera const> const cameras,
  std::span<LightData const> const lights,
  std::span<std::uint32_t const> const culled_lights,
  std::span<CameraLights const> const cam_lights,
  ShadowParams const& settings,
  ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc,
  std::vector<CameraShadows>& cam_shadows,
  std::vector<PreparedPositionalShadow>& pos_shadows
) -> void {
  cam_shadows.clear();
  pos_shadows.clear();

  cam_shadows.reserve(cameras.size());

  for (auto cam_idx = 0uz; cam_idx < cameras.size(); ++cam_idx) {
    auto const& extracted_cam = cam_views[cam_idx];
    auto& prepared_cam = cameras[cam_idx];
    auto const& this_cam_lights = cam_lights[cam_idx];

    auto const cascades = CalculateCameraShadowCascadeBoundaries(prepared_cam, settings);
    auto const cam_culled_light_indices = std::span{culled_lights}.subspan(this_cam_lights.first_light,
      this_cam_lights.light_count);
    auto const dir_shadows = PrepareDirectionalShadows(lights, cam_culled_light_indices, extracted_cam, cascades,
      prepared_cam.view.viewport.Width / prepared_cam.view.viewport.Height, settings.cascade_count,
      kDirShadowMapSize, cb_alloc);

    auto const first_pos_shadow = static_cast<std::uint32_t>(pos_shadows.size());
    auto const pos_shadow_count = PreparePositionalShadows(lights, cam_culled_light_indices, extracted_cam,
      prepared_cam.view, settings.distance, kPosShadowAtlasSize, cb_alloc, pos_shadows);

    cam_shadows.emplace_back(cascades, dir_shadows, first_pos_shadow, pos_shadow_count);
  }
}


auto ShadowSetup::CalculateCameraShadowCascadeBoundaries(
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

  for (auto i = shadow_params.cascade_count; i < MAX_CASCADE_COUNT; ++i) {
    boundaries[i].nearClip = std::numeric_limits<float>::infinity();
    boundaries[i].farClip = std::numeric_limits<float>::infinity();
  }

  return boundaries;
}


auto ShadowSetup::PrepareDirectionalShadows(
  std::span<LightData const> const lights,
  std::span<unsigned const> const cam_culled_light_indices,
  CameraView const& cam,
  ShadowCascadeBoundaries const& shadow_cascade_boundaries,
  float const rt_aspect,
  std::uint32_t const cascade_count,
  std::uint32_t const shadow_map_size,
  ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc
) -> std::optional<PreparedDirectionalShadows> {
  auto local_visible_light_idx = std::optional<std::uint32_t>{};
  auto views = std::array<RenderView, MAX_CASCADE_COUNT>{};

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

        views[cascade_idx] = CreateRenderView({
          .view_mtx = shadow_view_mtx,
          .proj_mtx = shadow_proj_mtx,
          .prev_view_proj_mtx = shadow_view_proj_mtx,
          .viewport = shadow_viewport,
          .scissor = shadow_scissor,
          .near_plane = shadow_near_clip,
          .far_plane = shadow_far_clip
        }, cb_alloc);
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
    .views = views
  };
}


auto ShadowSetup::PreparePositionalShadows(
  std::span<LightData const> const lights,
  std::span<std::uint32_t const> const cam_culled_light_indices,
  CameraView const& cam,
  RenderView const& cam_view,
  float const shadow_distance,
  std::uint32_t const atlas_size,
  ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc,
  std::vector<PreparedPositionalShadow>& shadows
) -> std::uint32_t {
  auto const first_shadow = static_cast<std::uint32_t>(shadows.size());
  auto const shadow_count = GeneratePositionalShadowCandidates(lights, cam_culled_light_indices, cam, cam_view,
    shadow_distance, shadows);

  AllocatePositionalShadows(lights, cam_culled_light_indices, atlas_size, cb_alloc, shadows);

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


auto ShadowSetup::GeneratePositionalShadowCandidates(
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
        shadows.emplace_back(static_cast<std::uint32_t>(i), 0, std::array<RenderView, 6>{});
        ++shadows_created;
      }
    }
  }

  return shadows_created;
}


auto ShadowSetup::AllocatePositionalShadows(
  std::span<LightData const> const lights,
  std::span<unsigned const> const cam_culled_light_indices,
  std::uint32_t const shadow_atlas_size,
  ConstantBufferAllocator<ShaderPerViewConstants>& cb_alloc,
  std::span<PreparedPositionalShadow> const shadows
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

    shadow.allocated_mask |= 1 << shadow_idx;
    shadow.views[shadow_idx] = CreateRenderView({
      .view_mtx = view_mtx,
      .proj_mtx = guarded_proj_mtx,
      .prev_view_proj_mtx = guarded_view_proj_mtx,
      .viewport = viewport,
      .scissor = scissor,
      .near_plane = near_plane,
      .far_plane = far_plane
    }, cb_alloc);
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
}
