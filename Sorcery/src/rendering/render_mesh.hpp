#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "sorcery/Math.hpp"
#include "wand/wand.hpp"


namespace sorcery::rendering {
class DeferredReleaseQueue;


struct RenderSubmesh {
  std::uint32_t first_meshlet;
  std::uint32_t meshlet_count;
  std::uint32_t base_vertex;
  std::uint32_t mtl_idx;
};


struct RenderMeshDesc {
  std::uint64_t vertex_count;
  std::uint64_t meshlet_count;
  std::uint64_t vtx_idx_byte_count;
  std::uint64_t prim_idx_count;
  std::uint64_t cull_data_count;
  std::span<RenderSubmesh const> submeshes;
  std::span<Matrix4 const> inverse_bind_matrices;
  bool allocate_skinning_buffers;
  bool idx32;
};


class RenderMesh {
public:
  auto Init(wand::GraphicsDevice& device, DeferredReleaseQueue& queue, RenderMeshDesc const& desc) -> void;

  auto ReleaseInto(DeferredReleaseQueue& queue) const -> void;

  [[nodiscard]]
  auto GetPositionBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetNormalBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetTangentBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetUvBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetBoneWeightBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetBoneIndexBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetMeshletBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetVertexIndexBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetPrimitiveIndexBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetCullDataBuffer() const -> wand::SharedDeviceHandle<wand::BufferView> const&;

  [[nodiscard]]
  auto GetSubmeshes() const -> std::span<RenderSubmesh const>;

  [[nodiscard]]
  auto GetInverseBindMatrices() const -> std::span<Matrix4 const>;

  [[nodiscard]]
  auto GetVertexCount() const -> std::uint64_t;
  [[nodiscard]]
  auto GetMeshletCount() const -> std::uint64_t;

  [[nodiscard]]
  auto Has32BitIndices() const -> bool;

  [[nodiscard]]
  auto GetRevision() const -> std::uint64_t;
  auto SetRevision(std::uint64_t rev) -> void;

private:
  wand::SharedDeviceHandle<wand::BufferView> pos_buf_;
  wand::SharedDeviceHandle<wand::BufferView> norm_buf_;
  wand::SharedDeviceHandle<wand::BufferView> tan_buf_;
  wand::SharedDeviceHandle<wand::BufferView> uv_buf_;
  wand::SharedDeviceHandle<wand::BufferView> bone_weight_buf_;
  wand::SharedDeviceHandle<wand::BufferView> bone_idx_buf_;
  wand::SharedDeviceHandle<wand::BufferView> meshlet_buf_;
  wand::SharedDeviceHandle<wand::BufferView> vertex_idx_buf_;
  wand::SharedDeviceHandle<wand::BufferView> prim_idx_buf_;
  wand::SharedDeviceHandle<wand::BufferView> cull_data_buf_;
  std::vector<RenderSubmesh> submeshes_;
  std::vector<Matrix4> inv_bind_matrices_;
  std::uint64_t vtx_count_{};
  std::uint64_t meshlet_count_{};
  std::uint64_t revision_{};
  bool idx32_{};
};
}
