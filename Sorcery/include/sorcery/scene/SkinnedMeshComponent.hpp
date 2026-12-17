#pragma once

#include <span>
#include <vector>

#include <sorcery/scene/MeshComponentBase.hpp>


namespace sorcery {
class TransformComponent;


class SkinnedMeshComponent final : public MeshComponentBase {
  RTTR_ENABLE(MeshComponentBase)
  RTTR_REGISTRATION_FRIEND

public:
  SORCERYAPI
  auto OnDrawGizmosSelected() -> void override;

  [[nodiscard]] SORCERYAPI
  auto Clone() -> std::unique_ptr<SceneObject> override;

  SORCERYAPI
  auto OnAfterEnteringWorld(World& world) -> void override;
  SORCERYAPI
  auto OnBeforeExitingWorld(World& world) -> void override;

  [[nodiscard]] SORCERYAPI
  auto GetBoneTransforms() const -> std::span<ObjectPtr<TransformComponent> const>;
  SORCERYAPI
  auto SetBoneTransforms(std::span<ObjectPtr<TransformComponent> const> transforms) -> void;

private:
  auto GetBoneTransformsRefl() const -> std::vector<ObjectPtr<TransformComponent>> const&;
  auto SetBoneTransformsRefl(std::vector<ObjectPtr<TransformComponent>> const& transforms) -> void;

  std::vector<ObjectPtr<TransformComponent>> bone_transforms_;
};
}
