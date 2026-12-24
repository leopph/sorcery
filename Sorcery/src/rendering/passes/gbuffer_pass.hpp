#pragma once

#include <span>

#include <wand/wand.hpp>

#include "rendering/prepared_frame.hpp"
#include "rendering/scene_snapshot.hpp"


namespace sorcery::rendering {
class MeshDrawer;
struct CommonSamplers;
class TemporaryRenderTargetPool;
class RenderFrame;


class GbufferPass {
public:
  struct Output {
    wand::Texture const* gbuffer0;
    wand::Texture const* gbuffer1;
    wand::Texture const* gbuffer2;
    wand::Texture const* gbuffer3;
    wand::Texture const* velocity;
    wand::Texture const* depth;
  };


  GbufferPass(wand::GraphicsDevice& device, TemporaryRenderTargetPool& rt_pool, MeshDrawer& mesh_drawer);

  [[nodiscard]]
  auto Record(
    wand::CommandList& cmd,
    RenderFrame const& frame,
    CommonSamplers const& samplers,
    std::span<MeshInstance const> instances,
    PreparedCamera const& cam
  ) const -> Output;

private:
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  TemporaryRenderTargetPool* rt_pool_;
  MeshDrawer* mesh_drawer_;
};
}
