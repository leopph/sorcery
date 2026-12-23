#pragma once

#include <span>
#include <vector>

#include "wand/wand.hpp"

#include "rendering/prepared_frame.hpp"
#include "rendering/scene_snapshot.hpp"

struct ShaderPerViewConstants;


namespace sorcery::rendering {
class RenderFrame;
class ViewStateRegistry;
template<typename T>
class ConstantBufferAllocator;


class CameraSetup {
public:
  explicit
  CameraSetup(wand::GraphicsDevice& device, ViewStateRegistry& view_state_registry);

  auto Prepare(
    std::span<CameraView const> views,
    RenderFrame& frame,
    ConstantBufferAllocator<ShaderPerViewConstants>& cb_allocator,
    std::vector<PreparedCamera>& out
  ) -> void;

private:
  wand::GraphicsDevice* device_;
  ViewStateRegistry* view_state_registry_;
};
}
