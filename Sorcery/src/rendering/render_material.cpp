#include "render_material.hpp"

#include "rendering/constant_buffer.hpp"
#include "rendering/shaders/shader_interop.h"
#include "sorcery/host/rendering/deferred_release_queue.hpp"


namespace sorcery::rendering {
RenderMaterial::RenderMaterial(wand::GraphicsDevice& device) :
  cb_{CreateConstantBuffer<ShaderMaterial>(device)} {}


auto RenderMaterial::GetBufferView() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return cb_;
}


auto RenderMaterial::GetRevision() const -> std::uint64_t {
  return revision_;
}


auto RenderMaterial::SetRevision(std::uint64_t const rev) -> void {
  revision_ = rev;
}


auto RenderMaterial::GetTextureIds() const -> std::array<ObjectId, 7> const& {
  return tex_ids_;
}


auto RenderMaterial::SetTextureIds(std::array<ObjectId, 7> const& ids) -> void {
  tex_ids_ = ids;
}


auto RenderMaterial::ReleaseInto(DeferredReleaseQueue& queue) const -> void {
  queue.Release(cb_);
}


auto RenderMaterial::GetLastResolvedFrameNumber() const -> std::optional<std::uint64_t> {
  return last_synced_frame_;
}


auto RenderMaterial::SetLastResolvedFrameNumber(std::uint64_t frame) -> void {
  last_synced_frame_ = frame;
}
}
