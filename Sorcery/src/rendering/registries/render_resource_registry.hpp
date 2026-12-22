#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

#include "wand/wand.hpp"

#include "rendering/render_material.hpp"
#include "rendering/render_mesh.hpp"
#include "rendering/render_texture.hpp"
#include "sorcery/object_id.hpp"
#include "sorcery/observer_ptr.hpp"


namespace sorcery {
class ObjectRegistry;


namespace rendering {
class DeferredReleaseQueue;


class RenderResourceRegistry {
public:
  template<typename T>
  struct QueryResult {
    ObserverPtr<T> resource;
    bool is_new;
  };


  RenderResourceRegistry(wand::GraphicsDevice& device, ObjectRegistry const& obj_registry);

  [[nodiscard]]
  auto CreateOrGetMaterial(ObjectId const& id, DeferredReleaseQueue& release_queue) -> QueryResult<RenderMaterial>;

  [[nodiscard]]
  auto CreateOrGetMesh(ObjectId const& id, DeferredReleaseQueue& release_queue) -> QueryResult<RenderMesh>;

  [[nodiscard]]
  auto CreateOrGetTexture(ObjectId const& id, DeferredReleaseQueue& release_queue) -> QueryResult<RenderTexture>;

  auto CollectGarbage(DeferredReleaseQueue& queue, std::size_t budget) -> void;

private:
  using RenderResource = std::variant<
    std::monostate,
    std::unique_ptr<RenderMaterial>,
    std::unique_ptr<RenderMesh>,
    std::unique_ptr<RenderTexture>
  >;


  struct Association {
    RenderResource resource;
    std::uint32_t generation{};
  };


  template<typename T>
  [[nodiscard]]
  auto CreateResource() const -> std::unique_ptr<T>;


  template<typename T>
  [[nodiscard]]
  auto CreateOrGetResource(ObjectId const& id, DeferredReleaseQueue& release_queue) -> QueryResult<T>;

  static auto ReleaseResource(RenderResource& res, DeferredReleaseQueue& release_queue) -> void;

  ObserverPtr<wand::GraphicsDevice> device_;
  ObserverPtr<ObjectRegistry const> obj_registry_;
  std::vector<Association> associations_;
  std::size_t gc_cursor_{};
};
}
}
