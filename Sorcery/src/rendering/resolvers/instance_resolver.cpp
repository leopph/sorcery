#include "instance_resolver.hpp"

#include <cassert>

#include "rendering/registries/render_instance_registry.hpp"
#include "sorcery/scene/Entity.hpp"
#include "sorcery/scene/SkinnedMeshComponent.hpp"
#include "sorcery/scene/StaticMeshComponent.hpp"


namespace sorcery::rendering {
InstanceResolver::InstanceResolver(wand::GraphicsDevice& device, RenderInstanceRegistry& instance_registry) :
  device_{&device},
  instance_registry_{&instance_registry} {}


auto InstanceResolver::Resolve(
  SkinnedMeshComponent const& comp,
  DeferredReleaseQueue& release_queue
) const -> SkinnedRenderMeshInstance& {
  auto const [render_inst, is_new] = instance_registry_->CreateOrGetSkinnedInstance(comp.GetId(), release_queue);
  auto& inst_state = render_inst->GetState();

  auto const mesh = comp.GetMesh().Observe();
  assert(mesh && "Resolved instance must have a mesh!");

  if (is_new || inst_state.src_mesh_id != mesh->GetId() || inst_state.src_mesh_rev != mesh->GetRevision()) {
    ResetSkinnedInstance(*mesh, comp.GetEntity()->GetTransform().GetLocalToWorldMatrix(), *render_inst, release_queue);
  }

  return *render_inst;
}


auto InstanceResolver::Resolve(
  StaticMeshComponent const& comp,
  DeferredReleaseQueue& release_queue
) const -> StaticRenderMeshInstance& {
  auto const [render_inst, inst_is_new] = instance_registry_->CreateOrGetStaticInstance(comp.GetId(), release_queue);
  auto& inst_state = render_inst->GetState();

  auto const mesh = comp.GetMesh().Observe();
  assert(mesh && "Resolved instance must have a mesh!");

  if (inst_is_new || inst_state.src_mesh_id != mesh->GetId() || inst_state.src_mesh_rev != mesh->GetRevision()) {
    ResetStaticInstance(*mesh, comp.GetEntity()->GetTransform().GetLocalToWorldMatrix(), *render_inst);
  }

  return *render_inst;
}


auto InstanceResolver::ResetSkinnedInstance(
  Mesh const& mesh,
  Matrix4 const& local_to_world_mtx,
  SkinnedRenderMeshInstance& inst,
  DeferredReleaseQueue& release_queue
) const -> void {
  if (mesh.GetVertexCount() > inst.GetVertexCapacity() || mesh.GetBones().size() > inst.GetBoneCapacity()) {
    inst.Init(*device_, release_queue, mesh.GetVertexCount(), mesh.GetBones().size());
  }

  inst.InvalidateSkinningHistory();

  auto& state = inst.GetState();
  state.src_mesh_id = mesh.GetId();
  state.src_mesh_rev = mesh.GetRevision();
  state.prev_frame_transform = local_to_world_mtx;
}


auto InstanceResolver::ResetStaticInstance(
  Mesh const& mesh,
  Matrix4 const& local_to_world_mtx,
  StaticRenderMeshInstance& inst
) -> void {
  auto& state = inst.GetState();
  state.src_mesh_id = mesh.GetId();
  state.src_mesh_rev = mesh.GetRevision();
  // Treat mesh as changed, reset history
  state.prev_frame_transform = local_to_world_mtx;
}
}
