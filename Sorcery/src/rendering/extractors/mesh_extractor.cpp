#include "mesh_extractor.hpp"

#include "rendering/render_mesh.hpp"
#include "rendering/skinned_render_mesh_instance.hpp"
#include "rendering/static_render_mesh_instance.hpp"
#include "rendering/resolvers/instance_resolver.hpp"
#include "rendering/resolvers/material_resolver.hpp"
#include "rendering/resolvers/mesh_resolver.hpp"
#include "sorcery/host/rendering/render_frame.hpp"
#include "sorcery/host/rendering/render_world.hpp"
#include "sorcery/scene/Entity.hpp"
#include "sorcery/scene/SkinnedMeshComponent.hpp"
#include "sorcery/scene/StaticMeshComponent.hpp"


namespace sorcery::rendering {
MeshExtractor::MeshExtractor(InstanceResolver& instance_resolver, MeshResolver& mesh_resolver,
                             MaterialResolver& material_resolver) :
  instance_resolver_{&instance_resolver},
  mesh_resolver_{&mesh_resolver},
  material_resolver_{&material_resolver} {}


auto MeshExtractor::Extract(
  RenderWorld const& render_world,
  RenderFrame& frame,
  wand::CommandList& cmd,
  std::vector<MeshInstance>& out
) const -> void {
  out.clear();

  // Extract static mesh components

  for (auto const comp : render_world.GetStaticMeshComponents()) {
    auto const mesh = comp->GetMesh().Observe();

    // Components without a mesh are skipped.
    if (!mesh) {
      continue;
    }

    auto& render_inst = instance_resolver_->Resolve(*comp, frame.GetDeferredReleaseQueue());
    auto& inst_state = render_inst.GetState();
    auto& render_mesh = mesh_resolver_->Resolve(*mesh, frame.GetUploadArena(), frame.GetDeferredReleaseQueue(), cmd);

    // Update the instance state

    UpdateMaterials(*comp, inst_state, frame, cmd);

    auto const& transform = comp->GetEntity()->GetTransform();
    auto const local_to_world_mtx = transform.GetLocalToWorldMatrix();
    auto const scaling = transform.GetWorldScale();
    auto const max_abs_scale = std::max({std::abs(scaling[0]), std::abs(scaling[1]), std::abs(scaling[2])});

    auto const streams = VertexStreams{
      .pos = render_mesh.GetPositionBuffer().get(),
      .norm = render_mesh.GetNormalBuffer().get(),
      .tan = render_mesh.GetTangentBuffer().get(),
      .prev_pos = nullptr
    };

    // Add the intance to the packet
    out.emplace_back(&render_mesh, streams, inst_state.materials, local_to_world_mtx,
      inst_state.prev_frame_transform, max_abs_scale, false, mesh->GetBounds().Transform(local_to_world_mtx));

    // Update the previous frame transform.
    inst_state.prev_frame_transform = local_to_world_mtx;
  }

  // Extract skinned mesh components

  for (auto const comp : render_world.GetSkinnedMeshComponents()) {
    auto const mesh = comp->GetMesh().Observe();

    if (!mesh) {
      continue;
    }

    auto& render_inst = instance_resolver_->Resolve(*comp, frame.GetDeferredReleaseQueue());
    auto& inst_state = render_inst.GetState();
    auto& render_mesh = mesh_resolver_->Resolve(*mesh, frame.GetUploadArena(), frame.GetDeferredReleaseQueue(), cmd);

    // Update the instance state

    UpdateMaterials(*comp, inst_state, frame, cmd);

    auto const& transform = comp->GetEntity()->GetTransform();
    auto const local_to_world_mtx = transform.GetLocalToWorldMatrix();
    auto const scaling = transform.GetWorldScale();
    auto const max_abs_scale = std::max({std::abs(scaling[0]), std::abs(scaling[1]), std::abs(scaling[2])});

    if (!mesh->IsSkinned()) {
      // If the mesh is not skinned, we can treat it as if was static.

      auto const streams = VertexStreams{
        .pos = render_mesh.GetPositionBuffer().get(),
        .norm = render_mesh.GetNormalBuffer().get(),
        .tan = render_mesh.GetTangentBuffer().get(),
        .prev_pos = nullptr
      };

      // Add the intance to the packet with static streams
      out.emplace_back(&render_mesh, streams, inst_state.materials, local_to_world_mtx, inst_state.prev_frame_transform,
        max_abs_scale, false, mesh->GetBounds().Transform(local_to_world_mtx));
      // Update the previous frame transform.
      inst_state.prev_frame_transform = local_to_world_mtx;
      continue;
    }

    // For skinned meshes, we also extract skinning data as well as compose a different set of vertex streams that includes the skinned buffers and the previous frame positions.

    auto const last_skinning_frame = render_inst.GetLastSkinnedFrameNumber(frame.GetPreviousIndex());
    auto prev_skinned_pos_buf = last_skinning_frame && *last_skinning_frame + 1 == frame.GetNumber()
                                  ? render_inst.GetSkinnedPositionBuffer(frame.GetPreviousIndex()).get()
                                  : static_cast<wand::BufferView const*>(nullptr);

    auto const streams = VertexStreams{
      .pos = render_inst.GetSkinnedPositionBuffer(frame.GetIndex()).get(),
      .norm = render_inst.GetSkinnedNormalBuffer(frame.GetIndex()).get(),
      .tan = render_inst.GetSkinnedTangentBuffer(frame.GetIndex()).get(),
      .prev_pos = prev_skinned_pos_buf
    };

    // Add the intance to the packet with skinned streams
    out.emplace_back(&render_mesh, streams, inst_state.materials, local_to_world_mtx, inst_state.prev_frame_transform,
      max_abs_scale, true, AABB{} /* TODO add proper bounds for skinned meshes */);

    // Update the previous frame transform.
    inst_state.prev_frame_transform = local_to_world_mtx;
  }
}


auto MeshExtractor::UpdateMaterials(
  MeshComponentBase const& comp,
  RenderMeshInstanceState& inst_state,
  RenderFrame& frame,
  wand::CommandList& cmd
) const -> void {
  inst_state.materials.clear();

  for (auto const& mtl_ref : comp.GetMaterials()) {
    auto const mtl = mtl_ref.Observe();

    // We still need a placeholder null if the material slot is empty.

    if (!mtl) {
      inst_state.materials.emplace_back(nullptr);
      continue;
    }

    auto& render_mtl = material_resolver_->Resolve(*mtl, frame.GetUploadArena(), frame.GetDeferredReleaseQueue(),
      frame.GetNumber(), cmd);
    inst_state.materials.emplace_back(&render_mtl);
  }
}
}
