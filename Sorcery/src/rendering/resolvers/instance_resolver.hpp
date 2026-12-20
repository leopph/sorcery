#pragma once

#include "wand/wand.hpp"

#include "sorcery/Math.hpp"


namespace sorcery {
class StaticMeshComponent;
class SkinnedMeshComponent;
class Mesh;


namespace rendering {
class RenderInstanceRegistry;
class SkinnedRenderMeshInstance;
class StaticRenderMeshInstance;
class DeferredReleaseQueue;


class InstanceResolver {
public:
  InstanceResolver(wand::GraphicsDevice& device, RenderInstanceRegistry& instance_registry);
  InstanceResolver(InstanceResolver const& other) = delete;
  InstanceResolver(InstanceResolver&& other) noexcept = delete;

  ~InstanceResolver() = default;

  auto operator=(InstanceResolver const& other) -> InstanceResolver& = delete;
  auto operator=(InstanceResolver&& other) noexcept -> InstanceResolver& = delete;

  [[nodiscard]]
  auto Resolve(
    SkinnedMeshComponent const& comp,
    DeferredReleaseQueue& release_queue
  ) const -> SkinnedRenderMeshInstance&;

  [[nodiscard]]
  auto Resolve(
    StaticMeshComponent const& comp,
    DeferredReleaseQueue& release_queue
  ) const -> StaticRenderMeshInstance&;

private:
  auto ResetSkinnedInstance(
    Mesh const& mesh,
    Matrix4 const& local_to_world_mtx,
    SkinnedRenderMeshInstance& inst,
    DeferredReleaseQueue& release_queue
  ) const -> void;

  static
  auto ResetStaticInstance(
    Mesh const& mesh,
    Matrix4 const& local_to_world_mtx,
    StaticRenderMeshInstance& inst
  ) -> void;

  wand::GraphicsDevice* device_;
  RenderInstanceRegistry* instance_registry_;
};
}
}
