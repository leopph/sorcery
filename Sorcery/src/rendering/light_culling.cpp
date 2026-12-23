#include "light_culling.hpp"


namespace sorcery::rendering {
namespace {
// Places the indices of the surviving lights in the passed container.
// Returns the number of surviving lights.
[[nodiscard]]
auto FrustumCullLights(
  Frustum const& frustum_ws,
  std::span<LightData const> const lights,
  std::vector<unsigned>& culled_light_indices
) -> uint64_t {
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
}


auto CullLights(
  std::span<PreparedCamera const> const cameras,
  std::span<LightData const> const lights,
  std::vector<CameraLights>& out_cam_lights,
  std::vector<std::uint32_t>& out_culled_lights
) -> void {
  out_cam_lights.clear();
  out_culled_lights.clear();

  for (auto& prepared_cam : cameras) {
    auto const first_culled_light = static_cast<std::uint32_t>(out_culled_lights.size());
    auto const culled_light_count = static_cast<std::uint32_t>(FrustumCullLights(prepared_cam.view.frustum_ws, lights,
      out_culled_lights));
    out_cam_lights.emplace_back(first_culled_light, culled_light_count);
  }
}
}
