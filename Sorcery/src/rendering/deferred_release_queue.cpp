#include "sorcery/host/rendering/deferred_release_queue.hpp"

#include <utility>


namespace sorcery::rendering {
auto DeferredReleaseQueue::Release(wand::SharedDeviceHandle<wand::Buffer> buffer) -> void {
  buffers_.emplace_back(std::move(buffer));
}


auto DeferredReleaseQueue::Release(wand::SharedDeviceHandle<wand::BufferView> buffer_view) -> void {
  buffer_views_.emplace_back(std::move(buffer_view));
}


auto DeferredReleaseQueue::Release(wand::SharedDeviceHandle<wand::Texture> texture) -> void {
  textures_.emplace_back(std::move(texture));
}


auto DeferredReleaseQueue::Release(wand::SharedDeviceHandle<wand::PipelineState> pipeline_state) -> void {
  pipeline_states_.emplace_back(std::move(pipeline_state));
}


auto DeferredReleaseQueue::Clear() -> void {
  buffers_.clear();
  buffer_views_.clear();
  textures_.clear();
  pipeline_states_.clear();
}
}
