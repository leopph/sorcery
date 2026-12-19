#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

#include "rendering/skinned_render_mesh_instance.hpp"
#include "rendering/static_render_mesh_instance.hpp"
#include "sorcery/object_id.hpp"
#include "sorcery/observer_ptr.hpp"


namespace sorcery {
class ObjectRegistry;


namespace rendering {
class RenderInstanceRegistry {
public:
  template<typename T>
  struct QueryResult {
    ObserverPtr<T> resource;
    bool is_new;
  };


  explicit RenderInstanceRegistry(ObjectRegistry const& obj_registry);

  [[nodiscard]]
  auto CreateOrGetStaticInstance(
    ObjectId const& id,
    DeferredReleaseQueue& release_queue
  ) -> QueryResult<StaticRenderMeshInstance>;

  [[nodiscard]]
  auto CreateOrGetSkinnedInstance(
    ObjectId const& id,
    DeferredReleaseQueue& release_queue
  ) -> QueryResult<SkinnedRenderMeshInstance>;

  auto CollectGarbage(DeferredReleaseQueue& release_queue, std::size_t budget) -> void;

private:
  using RenderInstance = std::variant<
    std::monostate,
    std::unique_ptr<StaticRenderMeshInstance>,
    std::unique_ptr<SkinnedRenderMeshInstance>
  >;


  struct Association {
    RenderInstance instance;
    std::uint32_t generation{};
  };


  template<typename T>
  [[nodiscard]]
  auto CreateInstance() const -> std::unique_ptr<T>;

  template<typename T>
  [[nodiscard]]
  auto CreateOrGetInstance(ObjectId const& id, DeferredReleaseQueue& release_queue) -> QueryResult<T>;

  static auto ReleaseInstance(RenderInstance& inst, DeferredReleaseQueue& release_queue) -> void;

  ObserverPtr<ObjectRegistry const> object_registry_;
  std::vector<Association> associations_;
  std::size_t gc_cursor_{};
};
}
}
