#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "wand/wand.hpp"

#include "rendering/prepared_frame.hpp"
#include "rendering/scene_snapshot.hpp"
#include "sorcery/Math.hpp"


namespace sorcery::rendering {
class RenderFrame;
class ViewStateRegistry;


class CameraSetup {
public:
  explicit
  CameraSetup(wand::GraphicsDevice& device, ViewStateRegistry& view_state_registry);

  auto Prepare(
    std::span<CameraView const> views,
    RenderFrame& frame,
    std::vector<PreparedCamera>& out
  ) -> void;

private:
  wand::GraphicsDevice* device_;
  ViewStateRegistry* view_state_registry_;
};
}
