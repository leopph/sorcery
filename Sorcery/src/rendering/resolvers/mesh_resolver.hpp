#pragma once

#include "wand/wand.hpp"


namespace sorcery {
class Mesh;


namespace rendering {
class RenderResourceRegistry;
class RenderMesh;
class DeferredReleaseQueue;
class UploadArena;


class MeshResolver {
public:
  MeshResolver(wand::GraphicsDevice& device, RenderResourceRegistry& resource_registry);
  MeshResolver(MeshResolver const& other) = delete;
  MeshResolver(MeshResolver&& other) noexcept = delete;

  ~MeshResolver() = default;

  auto operator=(MeshResolver const& other) -> MeshResolver& = delete;
  auto operator=(MeshResolver&& other) noexcept -> MeshResolver& = delete;

  [[nodiscard]]
  auto Resolve(
    Mesh& mesh,
    UploadArena& upload_arena,
    DeferredReleaseQueue& release_queue,
    wand::CommandList& cmd
  ) const -> RenderMesh&;

private:
  auto Upload(
    Mesh& mesh,
    RenderMesh& render_mesh,
    UploadArena& upload_arena,
    DeferredReleaseQueue& release_queue,
    wand::CommandList& cmd
  ) const -> void;

  wand::GraphicsDevice* device_;
  RenderResourceRegistry* resource_registry_;
};
}
}
