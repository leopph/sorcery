#include "render_instance_registry.hpp"

#include <algorithm>
#include <cassert>

#include "sorcery/util.hpp"
#include "sorcery/host/object_registry.hpp"


namespace sorcery::rendering {
// ReSharper disable CppDefinitionsOrder
template<>
auto RenderInstanceRegistry::CreateInstance<
  StaticRenderMeshInstance>() const -> std::unique_ptr<StaticRenderMeshInstance> {
  return std::make_unique<StaticRenderMeshInstance>();
}


template<>
auto RenderInstanceRegistry::CreateInstance<
  SkinnedRenderMeshInstance>() const -> std::unique_ptr<SkinnedRenderMeshInstance> {
  return std::make_unique<SkinnedRenderMeshInstance>();
}


template<typename T>
auto RenderInstanceRegistry::CreateOrGetInstance(
  ObjectId const& id,
  DeferredReleaseQueue& release_queue
) -> QueryResult<T> {
  assert(id.IsValid());

  if (associations_.size() <= id.idx) {
    associations_.resize(id.idx + 1);
  }

  auto& assoc = associations_[id.idx];

  if (std::holds_alternative<std::monostate>(assoc.instance) || assoc.generation != id.gen) {
    auto inst = CreateInstance<T>();
    auto const obs = MakeObserver(inst.get());
    assoc.generation = id.gen;
    ReleaseInstance(assoc.instance, release_queue);
    assoc.instance = std::move(inst);
    return {obs, true};
  }

  assert(std::holds_alternative<std::unique_ptr<T>>(assoc.instance));
  return {MakeObserver(std::get<std::unique_ptr<T>>(assoc.instance).get()), false};
}


// ReSharper restore CppDefinitionsOrder

RenderInstanceRegistry::RenderInstanceRegistry(ObjectRegistry const& obj_registry) :
  object_registry_{&obj_registry} {}


auto RenderInstanceRegistry::CreateOrGetStaticInstance(
  ObjectId const& id, DeferredReleaseQueue& release_queue
) -> QueryResult<StaticRenderMeshInstance> {
  return CreateOrGetInstance<StaticRenderMeshInstance>(id, release_queue);
}


auto RenderInstanceRegistry::CreateOrGetSkinnedInstance(
  ObjectId const& id, DeferredReleaseQueue& release_queue
) -> QueryResult<SkinnedRenderMeshInstance> {
  return CreateOrGetInstance<SkinnedRenderMeshInstance>(id, release_queue);
}


auto RenderInstanceRegistry::CollectGarbage(DeferredReleaseQueue& release_queue, std::size_t const budget) -> void {
  if (associations_.empty()) {
    return;
  }

  auto const check_count = std::min(budget, associations_.size());

  for (auto checked = 0uz; checked < check_count; ++checked) {
    auto const idx = gc_cursor_;

    if (++gc_cursor_ >= associations_.size()) {
      gc_cursor_ = 0;
    }

    auto& assoc = associations_[idx];

    if (std::holds_alternative<std::monostate>(assoc.instance)) {
      continue;
    }

    ObjectId const src_id{
      .idx = static_cast<std::uint32_t>(idx),
      .gen = assoc.generation
    };

    if (!object_registry_->Resolve(src_id)) {
      ReleaseInstance(assoc.instance, release_queue);
      assoc.instance = std::monostate{};
    }
  }
}


auto RenderInstanceRegistry::ReleaseInstance(RenderInstance& inst, DeferredReleaseQueue& release_queue) -> void {
  std::visit(Overloaded{
    []([[maybe_unused]] std::unique_ptr<StaticRenderMeshInstance> const& static_inst) {},
    [&](std::unique_ptr<SkinnedRenderMeshInstance> const& skinned_inst) { skinned_inst->ReleaseInto(release_queue); },
    []([[maybe_unused]] std::monostate const ms) {}
  }, inst);
}
}
