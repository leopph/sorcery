#pragma once

#include <vector>

#include "wand/wand.hpp"

#include "rendering/scene_snapshot.hpp"


namespace sorcery::rendering {
class InstanceResolver;
class RenderWorld;
class MeshResolver;
class RenderFrame;


class SkinningExtractor {
public:
  SkinningExtractor(InstanceResolver& instance_resolver, MeshResolver& mesh_resolver);
  SkinningExtractor(SkinningExtractor const& other) = delete;
  SkinningExtractor(SkinningExtractor&& other) noexcept = delete;

  ~SkinningExtractor() = default;

  auto operator=(SkinningExtractor const& other) -> SkinningExtractor& = delete;
  auto operator=(SkinningExtractor&& other) noexcept -> SkinningExtractor& = delete;

  auto Extract(
    RenderWorld const& render_world,
    RenderFrame& frame,
    wand::CommandList& cmd,
    std::vector<SkinningInstance>& out
  ) const -> void;

private:
  InstanceResolver* instance_resolver_;
  MeshResolver* mesh_resolver_;
};
}
