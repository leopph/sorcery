#pragma once

#include <span>
#include <vector>

#include "wand/wand.hpp"

#include "rendering/scene_snapshot.hpp"
#include "sorcery/Math.hpp"


namespace sorcery::rendering {
class RenderFrame;


class SkinningPass {
public:
  explicit
  SkinningPass(wand::GraphicsDevice& device);
  SkinningPass(SkinningPass const& other) = delete;
  SkinningPass(SkinningPass&& other) noexcept = delete;

  ~SkinningPass() = default;

  auto operator=(SkinningPass const& other) -> SkinningPass& = delete;
  auto operator=(SkinningPass&& other) noexcept -> SkinningPass& = delete;

  auto PrepareFrame(
    wand::CommandList& cmd,
    RenderFrame& frame,
    std::span<SkinningInstance const> instances
  ) -> void;

  auto Record(
    wand::CommandList& cmd,
    RenderFrame const& frame,
    std::span<SkinningInstance const> instances
  ) const -> void;

private:
  wand::SharedDeviceHandle<wand::PipelineState> pso_;
  std::vector<Matrix4> bone_matrices_;
};
}
