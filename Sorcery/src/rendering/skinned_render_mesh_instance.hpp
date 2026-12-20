#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "wand/wand.hpp"

#include "rendering/render_mesh_instance_state.hpp"
#include "sorcery/rendering/config.hpp"


namespace sorcery::rendering {
class DeferredReleaseQueue;


class SkinnedRenderMeshInstance {
public:
  auto Init(wand::GraphicsDevice& device, DeferredReleaseQueue& release_queue, std::uint64_t vtx_count,
            std::uint64_t bone_count) -> void;

  auto ReleaseInto(DeferredReleaseQueue& release_queue) const -> void;

  [[nodiscard]]
  auto GetState() -> RenderMeshInstanceState&;
  [[nodiscard]]
  auto GetState() const -> RenderMeshInstanceState const&;

  [[nodiscard]]
  auto GetSkinnedPositionBuffer(unsigned frame_idx) const -> wand::SharedDeviceHandle<wand::BufferView>;
  [[nodiscard]]
  auto GetSkinnedNormalBuffer(unsigned frame_idx) const -> wand::SharedDeviceHandle<wand::BufferView>;
  [[nodiscard]]
  auto GetSkinnedTangentBuffer(unsigned frame_idx) const -> wand::SharedDeviceHandle<wand::BufferView>;
  [[nodiscard]]
  auto GetBoneMatrixBuffer(unsigned frame_idx) const -> wand::SharedDeviceHandle<wand::BufferView>;

  [[nodiscard]]
  auto GetVertexCapacity() const -> std::uint64_t;
  [[nodiscard]]
  auto GetBoneCapacity() const -> std::uint64_t;

  [[nodiscard]]
  auto GetLastSkinnedFrameNumber(std::uint32_t frame_idx) const -> std::optional<std::uint64_t>;
  auto SetLastSkinnedFrameNumber(std::uint32_t frame_idx, std::uint64_t frame_number) -> void;
  auto InvalidateSkinningHistory() -> void;

  [[nodiscard]]
  auto BoneTransforms() const -> std::span<std::optional<Matrix4> const>;
  [[nodiscard]]
  auto BoneTransforms() -> std::vector<std::optional<Matrix4>>&;

private:
  RenderMeshInstanceState state_;

  std::array<wand::SharedDeviceHandle<wand::BufferView>, kFramesInFlight> skinned_pos_buf_;
  std::array<wand::SharedDeviceHandle<wand::BufferView>, kFramesInFlight> skinned_norm_buf_;
  std::array<wand::SharedDeviceHandle<wand::BufferView>, kFramesInFlight> skinned_tan_buf_;
  std::array<wand::SharedDeviceHandle<wand::BufferView>, kFramesInFlight> bone_mtx_buf_;

  std::array<std::optional<std::uint64_t>, kFramesInFlight> last_skinned_frame_{};

  std::uint64_t vtx_capacity_{};
  std::uint64_t bone_capacity_{};
  std::vector<std::optional<Matrix4>> bone_transforms_;
};
}
