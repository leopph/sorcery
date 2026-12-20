#include "skinning_extractor.hpp"

#include "rendering/render_mesh.hpp"
#include "rendering/skinned_render_mesh_instance.hpp"
#include "rendering/resolvers/instance_resolver.hpp"
#include "rendering/resolvers/mesh_resolver.hpp"
#include "sorcery/host/rendering/render_frame.hpp"
#include "sorcery/host/rendering/render_world.hpp"
#include "sorcery/scene/Entity.hpp"
#include "sorcery/scene/SkinnedMeshComponent.hpp"
#include "sorcery/scene/TransformComponent.hpp"


namespace sorcery::rendering {
SkinningExtractor::SkinningExtractor(InstanceResolver& instance_resolver, MeshResolver& mesh_resolver) :
  instance_resolver_{&instance_resolver},
  mesh_resolver_{&mesh_resolver} {}


auto SkinningExtractor::Extract(
  RenderWorld const& render_world,
  RenderFrame& frame,
  wand::CommandList& cmd,
  std::vector<SkinningInstance>& out
) const -> void {
  out.clear();

  for (auto const comp : render_world.GetSkinnedMeshComponents()) {
    auto const mesh = comp->GetMesh().Observe();

    if (!mesh || !mesh->IsSkinned()) {
      continue;
    }

    auto& render_inst = instance_resolver_->Resolve(*comp, frame.GetDeferredReleaseQueue());
    auto& render_mesh = mesh_resolver_->Resolve(*mesh, frame.GetUploadArena(), frame.GetDeferredReleaseQueue(), cmd);

    auto& bone_transforms = render_inst.BoneTransforms();
    bone_transforms.clear();

    auto const mesh_bone_count = render_mesh.GetInverseBindMatrices().size();
    auto const bone_transform_comps = comp->GetBoneTransforms();

    for (auto i = 0uz; i < mesh_bone_count; ++i) {
      if (i >= bone_transform_comps.size()) {
        bone_transforms.emplace_back(std::nullopt);
        continue;
      }

      auto const bone_transform = bone_transform_comps[i].Get();
      bone_transforms.emplace_back(bone_transform
                                     ? std::make_optional(bone_transform->GetLocalToWorldMatrix())
                                     : std::nullopt);
    }

    // Mark the buffers with a timestamp for this frame.
    render_inst.SetLastSkinnedFrameNumber(frame.GetIndex(), frame.GetNumber());

    out.emplace_back(&render_inst, &render_mesh, comp->GetEntity()->GetTransform().GetLocalToWorldMatrix().Inverse());
  }
}
}
