#pragma once

#include <vector>

#include <wand/wand.hpp>


namespace sorcery::rendering {
class DeferredReleaseQueue {
public:
  auto Release(wand::SharedDeviceHandle<wand::Buffer> buffer) -> void;
  auto Release(wand::SharedDeviceHandle<wand::BufferView> buffer_view) -> void;
  auto Release(wand::SharedDeviceHandle<wand::Texture> texture) -> void;
  auto Release(wand::SharedDeviceHandle<wand::PipelineState> pipeline_state) -> void;

  auto Clear() -> void;

private:
  std::vector<wand::SharedDeviceHandle<wand::Buffer>> buffers_;
  std::vector<wand::SharedDeviceHandle<wand::BufferView>> buffer_views_;
  std::vector<wand::SharedDeviceHandle<wand::Texture>> textures_;
  std::vector<wand::SharedDeviceHandle<wand::PipelineState>> pipeline_states_;
};
}
