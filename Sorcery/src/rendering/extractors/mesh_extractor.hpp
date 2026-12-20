#pragma once

#include <vector>

#include "wand/wand.hpp"

#include "rendering/scene_snapshot.hpp"


namespace sorcery {
class MeshComponentBase;


namespace rendering {
class InstanceResolver;
class RenderWorld;
class MeshResolver;
class MaterialResolver;
class RenderFrame;
struct RenderMeshInstanceState;


class MeshExtractor {
public:
  MeshExtractor(InstanceResolver& instance_resolver, MeshResolver& mesh_resolver, MaterialResolver& material_resolver);
  MeshExtractor(MeshExtractor const& other) = delete;
  MeshExtractor(MeshExtractor&& other) noexcept = delete;

  ~MeshExtractor() = default;

  auto operator=(MeshExtractor const& other) -> MeshExtractor& = delete;
  auto operator=(MeshExtractor&& other) noexcept -> MeshExtractor& = delete;

  auto Extract(
    RenderWorld const& render_world,
    RenderFrame& frame,
    wand::CommandList& cmd,
    std::vector<MeshInstance>& out
  ) const -> void;

private:
  auto UpdateMaterials(
    MeshComponentBase const& comp,
    RenderMeshInstanceState& inst_state,
    RenderFrame& frame,
    wand::CommandList& cmd
  ) const -> void;

  InstanceResolver* instance_resolver_;
  MeshResolver* mesh_resolver_;
  MaterialResolver* material_resolver_;
};
}
}
