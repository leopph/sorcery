#pragma once

#include <vector>

#include "rendering/scene_snapshot.hpp"
#include "sorcery/host/rendering/view.hpp"


namespace sorcery::rendering {
class RenderWorld;
class RenderFrame;
class RenderTarget;


class CameraExtractor {
public:
  CameraExtractor() = default;
  CameraExtractor(CameraExtractor const& other) = delete;
  CameraExtractor(CameraExtractor&& other) noexcept = delete;

  ~CameraExtractor() = default;

  auto operator=(CameraExtractor const& other) -> CameraExtractor& = delete;
  auto operator=(CameraExtractor&& other) noexcept -> CameraExtractor& = delete;

  auto Extract(
    std::span<View const> views,
    std::vector<CameraView>& out_camera_views,
    std::vector<std::shared_ptr<RenderTarget>>& out_unique_render_targets
  ) const -> void;
};
}
