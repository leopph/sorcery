#pragma once

#include <cstdint>

#include <wand/wand.hpp>

#include "rendering/prepared_frame.hpp"
#include "rendering/render_view.hpp"
#include "rendering/scene_snapshot.hpp"
#include "rendering/shadow_atlas.hpp"
#include "rendering/shadow_map_array.hpp"


namespace sorcery::rendering {
class RenderFrame;
struct RenderSettings;
class MeshDrawer;
struct CommonSamplers;


class ShadowPass {
public:
  struct Output {
    wand::Texture const* dir_shadow_map_array;
    wand::Texture const* pos_shadow_atlas;
  };


  ShadowPass(wand::GraphicsDevice& device, MeshDrawer& mesh_drawer);

  [[nodiscard]]
  auto Record(
    wand::CommandList& cmd,
    CommonSamplers const& samplers,
    std::span<MeshInstance const> instances,
    CameraShadows const& cam_shadows,
    std::uint32_t cascade_count,
    std::span<PreparedPositionalShadow const> pos_shadows
  ) const -> Output;

private:
  auto RecordDirectionalShadows(
    wand::CommandList& cmd,
    CommonSamplers const& samplers,
    std::span<MeshInstance const> instances,
    PreparedDirectionalShadows const& shadows,
    std::uint32_t cascade_count
  ) const -> void;

  auto RecordPositionalShadows(
    wand::CommandList& cmd,
    CommonSamplers const& samplers,
    std::span<MeshInstance const> instances,
    std::span<PreparedPositionalShadow const> shadows
  ) const -> void;

  auto RecordShadowPass(
    std::span<MeshInstance const> instances,
    RenderView const& view,
    std::uint32_t rt_idx,
    wand::CommandList& cmd
  ) const -> void;

  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  MeshDrawer* mesh_drawer_;
  std::unique_ptr<ShadowMapArray> dir_shadow_map_arr_;
  std::unique_ptr<ShadowAtlas> pos_shadow_atlas_;
};
}
