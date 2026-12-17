#include "sorcery/scene/SkinnedMeshComponent.hpp"

#include "sorcery/world.hpp"
#include "sorcery/host/rendering/render_world.hpp"
#include "sorcery/scene/TransformComponent.hpp"


RTTR_REGISTRATION {
  rttr::registration::class_<sorcery::SkinnedMeshComponent>{"Skinned Mesh Component"}
    .REFLECT_REGISTER_COMPONENT_CTOR
    .property("bones", &sorcery::SkinnedMeshComponent::GetBoneTransformsRefl,
      &sorcery::SkinnedMeshComponent::SetBoneTransformsRefl);
}


namespace sorcery {
auto SkinnedMeshComponent::OnDrawGizmosSelected() -> void {
  MeshComponentBase::OnDrawGizmosSelected();
}


auto SkinnedMeshComponent::Clone() -> std::unique_ptr<SceneObject> {
  return std::make_unique<SkinnedMeshComponent>(*this);
}


auto SkinnedMeshComponent::OnAfterEnteringWorld(World& world) -> void {
  Component::OnAfterEnteringWorld(world);
  world.GetRenderWorld().Register(*this);
}


auto SkinnedMeshComponent::OnBeforeExitingWorld(World& world) -> void {
  world.GetRenderWorld().Unregister(*this);
  Component::OnBeforeExitingWorld(world);
}


auto SkinnedMeshComponent::GetBoneTransforms() const -> std::span<ObjectPtr<TransformComponent> const> {
  return bone_transforms_;
}


auto SkinnedMeshComponent::SetBoneTransforms(std::span<ObjectPtr<TransformComponent> const> transforms) -> void {
  bone_transforms_.assign_range(transforms);
}


auto SkinnedMeshComponent::GetBoneTransformsRefl() const -> std::vector<ObjectPtr<TransformComponent>> const& {
  return bone_transforms_;
}


auto SkinnedMeshComponent::SetBoneTransformsRefl(std::vector<ObjectPtr<TransformComponent>> const& transforms) -> void {
  bone_transforms_ = transforms;
}
}
