#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <sorcery/asset_residency_policy.hpp>
#include <sorcery/Bounds.hpp>
#include <sorcery/mesh_data.hpp>
#include <sorcery/observer_ptr.hpp>
#include <sorcery/assets/Asset.hpp>


namespace sorcery {
class Mesh;


namespace detail {
auto ClearMeshCpuData(Mesh& mesh) -> void;
}


class Submesh {
public:
  explicit Submesh(SubmeshData const& data);

  [[nodiscard]] SORCERYAPI
  auto GetFirstMeshlet() const -> std::uint32_t;
  [[nodiscard]] SORCERYAPI
  auto GetMeshletCount() const -> std::uint32_t;
  [[nodiscard]] SORCERYAPI
  auto GetBaseVertex() const -> std::uint32_t;
  [[nodiscard]] SORCERYAPI
  auto GetMaterialIndex() const -> std::uint32_t;
  [[nodiscard]] SORCERYAPI
  auto GetBounds() const -> AABB const&;

private:
  std::uint32_t first_meshlet_;
  std::uint32_t meshlet_count_;
  std::uint32_t base_vertex_;
  std::uint32_t material_idx_;
  AABB bounds_;
};


class Mesh final : public Asset {
  RTTR_ENABLE(Asset)

public:
  Mesh() = default;
  Mesh(Mesh const&) = delete;
  Mesh(Mesh&& other) noexcept = delete;
  SORCERYAPI Mesh(MeshData data, CpuResidencyPolicy cpu_data_policy);

  ~Mesh() override = default;

  auto operator=(Mesh const&) -> void = delete;
  auto operator=(Mesh&& other) noexcept -> void = delete;

  [[nodiscard]] SORCERYAPI
  auto GetData() const -> ObserverPtr<MeshData const>;
  SORCERYAPI
  auto SetData(MeshData data, CpuResidencyPolicy cpu_data_policy) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetCpuDataPolicy() const -> CpuResidencyPolicy;

  [[nodiscard]] SORCERYAPI
  auto GetMaterialSlots() const noexcept -> std::span<MaterialSlotInfo const>;
  [[nodiscard]] SORCERYAPI
  auto GetSubmeshes() const noexcept -> std::span<Submesh const>;
  [[nodiscard]] SORCERYAPI
  auto GetBones() const noexcept -> std::span<MeshBone const>;

  [[nodiscard]] SORCERYAPI
  auto GetBounds() const noexcept -> AABB const&;
  [[nodiscard]] SORCERYAPI
  auto GetVertexCount() const noexcept -> std::size_t;
  [[nodiscard]] SORCERYAPI
  auto GetPrimitiveCount() const noexcept -> std::size_t;
  [[nodiscard]] SORCERYAPI
  auto GetMeshletCount() const noexcept -> std::size_t;
  [[nodiscard]] SORCERYAPI
  auto Has32BitVertexIndices() const noexcept -> bool;

  // Returns whether the mesh has skinning data.
  // If the functions returns true, it is guaranteed that GetBones() returns a non-empty span and that
  // the mesh has bone weights and bone indices for each vertex.
  [[nodiscard]] SORCERYAPI
  auto IsSkinned() const noexcept -> bool;

  [[nodiscard]] SORCERYAPI
  auto GetRevision() const noexcept -> std::uint64_t;

private:
  std::unique_ptr<MeshData> mesh_data_;

  std::vector<MaterialSlotInfo> mtl_slots_;
  std::vector<Submesh> submeshes_;
  std::vector<MeshBone> bones_;
  AABB bounds_;
  std::size_t vertex_count_{0};
  std::size_t primitive_count_{0};
  std::size_t meshlet_count_{0};
  std::uint64_t revision_{};
  bool idx32_{false};
  CpuResidencyPolicy cpu_data_policy_{CpuResidencyPolicy::kReleaseAfterUpload};

  friend auto detail::ClearMeshCpuData(Mesh& mesh) -> void;
};
}
