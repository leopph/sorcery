#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "wand/wand.hpp"

#include "rendering/constant_buffer.hpp"
#include "rendering/render_view.hpp"
#include "rendering/scene_snapshot.hpp"
#include "shaders/shader_interop.h"
#include "sorcery/rendering/config.hpp"


namespace sorcery::rendering {
class MeshDrawer {
public:
  explicit
  MeshDrawer(wand::GraphicsDevice& device);

  auto BeginFrame() -> void;

  auto DrawMeshes(
    std::span<MeshInstance const> instances,
    RenderView const& view,
    wand::BufferView const& per_view_cb,
    std::uint32_t frame_idx,
    wand::CommandList& cmd
  ) -> void;

private:
  struct Cursor {
    std::size_t cur_cb_idx;
    std::size_t cur_elem_idx;
  };


  [[nodiscard]]
  auto AcquireCb(std::uint32_t frame_idx) -> Cursor;

  wand::GraphicsDevice* device_;
  std::array<std::vector<MappedConstantBufferArray<ShaderPerInstanceConstants>>, kFramesInFlight> cbs_;
  Cursor cursor_{.cur_cb_idx = 0, .cur_elem_idx = 0};

  static auto constexpr kCbArraySize = 256u;
};
}
