#include "render_mesh.hpp"

#include "sorcery/mesh_data.hpp"
#include "sorcery/util.hpp"
#include "sorcery/host/rendering/deferred_release_queue.hpp"


namespace sorcery::rendering {
auto RenderMesh::Init(wand::GraphicsDevice& device, DeferredReleaseQueue& queue, RenderMeshDesc const& desc) -> void {
  ReleaseInto(queue);

  using wand::BufferDesc;
  using wand::BufferViewDesc;
  using wand::BufferUsage;
  using wand::BufferViewUsage;

  vtx_count_ = desc.vertex_count;
  meshlet_count_ = desc.meshlet_count;
  submeshes_.assign_range(desc.submeshes);
  inv_bind_matrices_.assign_range(desc.inverse_bind_matrices);
  idx32_ = desc.idx32;

  pos_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.vertex_count * sizeof(Vector4),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination | BufferUsage::kCopySource
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.vertex_count * sizeof(Vector4),
        .stride = sizeof(Vector4)
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);

  norm_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.vertex_count * sizeof(Vector4),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination | BufferUsage::kCopySource
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.vertex_count * sizeof(Vector4),
        .stride = sizeof(Vector4)
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);

  tan_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.vertex_count * sizeof(Vector4),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination | BufferUsage::kCopySource
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.vertex_count * sizeof(Vector4),
        .stride = sizeof(Vector4)
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);

  uv_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.vertex_count * sizeof(Vector2),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.vertex_count * sizeof(Vector2),
        .stride = sizeof(Vector2)
      },
      .usage = BufferViewUsage::kShaderResource

    }, wand::CpuAccess::kNone);

  bone_weight_buf_ =
    desc.allocate_skinning_buffers
      ? CreateBufferWithView(device,
        BufferDesc{
          .size = desc.vertex_count * sizeof(Vector4),
          .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
        }, BufferViewDesc{
          .region = {
            .offset = 0,
            .size = desc.vertex_count * sizeof(Vector4),
            .stride = sizeof(Vector4)
          },
          .usage = BufferViewUsage::kShaderResource
        }, wand::CpuAccess::kNone)
      : nullptr;

  bone_idx_buf_ =
    desc.allocate_skinning_buffers
      ? CreateBufferWithView(device,
        BufferDesc{
          .size = desc.vertex_count * sizeof(Vector4U),
          .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
        }, BufferViewDesc{
          .region = {
            .offset = 0,
            .size = desc.vertex_count * sizeof(Vector4U),
            .stride = sizeof(Vector4U)
          },
          .usage = BufferViewUsage::kShaderResource
        }, wand::CpuAccess::kNone)
      : nullptr;

  meshlet_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.meshlet_count * sizeof(MeshletData),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.meshlet_count * sizeof(MeshletData),
        .stride = sizeof(MeshletData)
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);

  vertex_idx_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = RoundToNextMultiple(desc.vtx_idx_byte_count, 4ull),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = RoundToNextMultiple(desc.vtx_idx_byte_count, 4ull),
        .stride = 1
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);

  prim_idx_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.prim_idx_count * sizeof(MeshletTriangleData),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.prim_idx_count * sizeof(MeshletTriangleData),
        .stride = sizeof(MeshletTriangleData)
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);

  cull_data_buf_ = CreateBufferWithView(device,
    BufferDesc{
      .size = desc.cull_data_count * sizeof(MeshletCullData),
      .usage = BufferUsage::kShaderResource | BufferUsage::kCopyDestination
    }, BufferViewDesc{
      .region = {
        .offset = 0,
        .size = desc.cull_data_count * sizeof(MeshletCullData),
        .stride = sizeof(MeshletCullData)
      },
      .usage = BufferViewUsage::kShaderResource
    }, wand::CpuAccess::kNone);
}


auto RenderMesh::ReleaseInto(DeferredReleaseQueue& queue) const -> void {
  if (pos_buf_) {
    queue.Release(pos_buf_);
  }
  if (norm_buf_) {
    queue.Release(norm_buf_);
  }
  if (tan_buf_) {
    queue.Release(tan_buf_);
  }
  if (uv_buf_) {
    queue.Release(uv_buf_);
  }
  if (bone_weight_buf_) {
    queue.Release(bone_weight_buf_);
  }
  if (bone_idx_buf_) {
    queue.Release(bone_idx_buf_);
  }
  if (meshlet_buf_) {
    queue.Release(meshlet_buf_);
  }
  if (vertex_idx_buf_) {
    queue.Release(vertex_idx_buf_);
  }
  if (prim_idx_buf_) {
    queue.Release(prim_idx_buf_);
  }
  if (cull_data_buf_) {
    queue.Release(cull_data_buf_);
  }
}


auto RenderMesh::GetPositionBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return pos_buf_;
}


auto RenderMesh::GetNormalBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return norm_buf_;
}


auto RenderMesh::GetTangentBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return tan_buf_;
}


auto RenderMesh::GetUvBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return uv_buf_;
}


auto RenderMesh::GetBoneWeightBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return bone_weight_buf_;
}


auto RenderMesh::GetBoneIndexBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return bone_idx_buf_;
}


auto RenderMesh::GetMeshletBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return meshlet_buf_;
}


auto RenderMesh::GetVertexIndexBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return vertex_idx_buf_;
}


auto RenderMesh::GetPrimitiveIndexBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return prim_idx_buf_;
}


auto RenderMesh::GetCullDataBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return cull_data_buf_;
}


auto RenderMesh::GetSubmeshes() const -> std::span<RenderSubmesh const> {
  return submeshes_;
}


auto RenderMesh::GetInverseBindMatrices() const -> std::span<Matrix4 const> {
  return inv_bind_matrices_;
}


auto RenderMesh::GetVertexCount() const -> std::uint64_t {
  return vtx_count_;
}


auto RenderMesh::GetMeshletCount() const -> std::uint64_t {
  return meshlet_count_;
}


auto RenderMesh::Has32BitIndices() const -> bool {
  return idx32_;
}


auto RenderMesh::GetRevision() const -> std::uint64_t {
  return revision_;
}


auto RenderMesh::SetRevision(std::uint64_t const rev) -> void {
  revision_ = rev;
}
}
