#include "mesh_resolver.hpp"

#include <algorithm>
#include <cassert>
#include <span>
#include <vector>

#include "rendering/render_mesh.hpp"
#include "rendering/registries/render_resource_registry.hpp"
#include "sorcery/assets/Mesh.hpp"
#include "sorcery/host/rendering/upload_arena.hpp"


namespace sorcery::rendering {
MeshResolver::MeshResolver(wand::GraphicsDevice& device, RenderResourceRegistry& resource_registry) :
  device_{&device},
  resource_registry_{&resource_registry} {}


auto MeshResolver::Resolve(
  Mesh& mesh,
  UploadArena& upload_arena,
  DeferredReleaseQueue& release_queue,
  wand::CommandList& cmd
) const -> RenderMesh& {
  auto const [render_mesh, mesh_is_new] = resource_registry_->CreateOrGetMesh(mesh.GetId(),
    release_queue);

  if (mesh_is_new || mesh.GetRevision() != render_mesh->GetRevision()) {
    Upload(mesh, *render_mesh, upload_arena, release_queue, cmd);
  }

  return *render_mesh;
}


auto MeshResolver::Upload(
  Mesh& mesh,
  RenderMesh& render_mesh,
  UploadArena& upload_arena,
  DeferredReleaseQueue& release_queue,
  wand::CommandList& cmd
) const -> void {
  auto const mesh_data = mesh.GetData();
  assert(mesh_data);

  auto submeshes = mesh.GetSubmeshes();

  auto render_submeshes = std::vector<RenderSubmesh>{};
  render_submeshes.reserve(submeshes.size());
  std::ranges::transform(submeshes, std::back_inserter(render_submeshes), [](Submesh const& sm) {
    return RenderSubmesh{
      .first_meshlet = sm.GetFirstMeshlet(),
      .meshlet_count = sm.GetMeshletCount(),
      .base_vertex = sm.GetBaseVertex(),
      .mtl_idx = sm.GetMaterialIndex()
    };
  });

  auto bones = mesh.GetBones();

  auto inv_bind_matrices = std::vector<Matrix4>{};
  inv_bind_matrices.reserve(bones.size());
  std::ranges::transform(bones, std::back_inserter(inv_bind_matrices), &MeshBone::inverse_bind_mtx);

  render_mesh.Init(*device_, release_queue, RenderMeshDesc{
    .vertex_count = mesh_data->positions.size(),
    .meshlet_count = mesh_data->meshlets.size(),
    .vtx_idx_byte_count = mesh_data->vertex_indices.size(),
    .prim_idx_count = mesh_data->triangle_indices.size(),
    .cull_data_count = mesh_data->cull_data.size(),
    .submeshes = render_submeshes,
    .inverse_bind_matrices = inv_bind_matrices,
    .allocate_skinning_buffers = !mesh_data->bone_weights.empty(),
    .idx32 = mesh.Has32BitVertexIndices()
  });

  auto const to_vec4 = [](std::span<Vector3 const> const vectors, float const component4,
                          std::vector<Vector4>& out) -> std::vector<Vector4>& {
    out.reserve(vectors.size());
    out.clear();

    std::ranges::transform(vectors, std::back_inserter(out), [component4](Vector3 const vec3) {
      return Vector4{vec3, component4};
    });

    return out;
  };

  auto vec4_buf = std::vector<Vector4>{};

  upload_arena.UploadBuffer(cmd, render_mesh.GetPositionBuffer(), 0,
    as_bytes(std::span{(to_vec4(mesh_data->positions, 1, vec4_buf))}));
  cmd.Seal(*render_mesh.GetPositionBuffer()->GetBuffer());

  upload_arena.UploadBuffer(cmd, render_mesh.GetNormalBuffer(), 0,
    as_bytes(std::span{(to_vec4(mesh_data->normals, 0, vec4_buf))}));
  cmd.Seal(*render_mesh.GetNormalBuffer()->GetBuffer());

  upload_arena.UploadBuffer(cmd, render_mesh.GetTangentBuffer(), 0,
    as_bytes(std::span{(to_vec4(mesh_data->tangents, 0, vec4_buf))}));
  cmd.Seal(*render_mesh.GetTangentBuffer()->GetBuffer());

  upload_arena.UploadBuffer(cmd, render_mesh.GetUvBuffer(), 0,
    as_bytes(std::span{mesh_data->uvs}));
  cmd.Seal(*render_mesh.GetUvBuffer()->GetBuffer());

  if (!mesh_data->bone_weights.empty()) {
    upload_arena.UploadBuffer(cmd, render_mesh.GetBoneWeightBuffer(), 0,
      as_bytes(std::span{mesh_data->bone_weights}));
    cmd.Seal(*render_mesh.GetBoneWeightBuffer()->GetBuffer());
  }

  if (!mesh_data->bone_indices.empty()) {
    upload_arena.UploadBuffer(cmd, render_mesh.GetBoneIndexBuffer(), 0,
      as_bytes(std::span{mesh_data->bone_indices}));
    cmd.Seal(*render_mesh.GetBoneIndexBuffer()->GetBuffer());
  }

  upload_arena.UploadBuffer(cmd, render_mesh.GetMeshletBuffer(), 0,
    as_bytes(std::span{mesh_data->meshlets}));
  cmd.Seal(*render_mesh.GetMeshletBuffer()->GetBuffer());

  upload_arena.UploadBuffer(cmd, render_mesh.GetVertexIndexBuffer(), 0,
    as_bytes(std::span{mesh_data->vertex_indices}));
  cmd.Seal(*render_mesh.GetVertexIndexBuffer()->GetBuffer());

  upload_arena.UploadBuffer(cmd, render_mesh.GetPrimitiveIndexBuffer(), 0,
    as_bytes(std::span{mesh_data->triangle_indices}));
  cmd.Seal(*render_mesh.GetPrimitiveIndexBuffer()->GetBuffer());

  upload_arena.UploadBuffer(cmd, render_mesh.GetCullDataBuffer(), 0,
    as_bytes(std::span{mesh_data->cull_data}));
  cmd.Seal(*render_mesh.GetCullDataBuffer()->GetBuffer());

  render_mesh.SetRevision(mesh.GetRevision());

  if (mesh.GetCpuDataPolicy() == CpuResidencyPolicy::kReleaseAfterUpload) {
    detail::ClearMeshCpuData(mesh);
  }
}
}
