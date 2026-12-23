#pragma once

#include <array>
#include <cstdint>
#include <span>

#include <wand/wand.hpp>

#include "rendering/constant_buffer_allocator.hpp"
#include "rendering/render_view.hpp"
#include "rendering/scene_snapshot.hpp"
#include "shaders/shader_interop.h"
#include "sorcery/rendering/config.hpp"


namespace sorcery::rendering {
class MeshDrawer {
public:
  explicit
  MeshDrawer(wand::GraphicsDevice& device);

  auto BeginFrame(std::uint32_t frame_idx) -> void;

  auto DrawMeshes(
    std::span<MeshInstance const> instances,
    RenderView const& view,
    wand::CommandList& cmd
  ) -> void;

private:
  std::array<ConstantBufferAllocator<ShaderPerInstanceConstants>, kFramesInFlight> cb_allocators_;
  std::uint32_t frame_idx_{0};
};
}
