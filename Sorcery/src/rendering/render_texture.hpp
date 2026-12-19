#pragma once

#include <DirectXTex.h>

#include "wand/wand.hpp"


namespace sorcery::rendering {
class DeferredReleaseQueue;


class RenderTexture {
public:
  auto Init(wand::GraphicsDevice& device, DeferredReleaseQueue& queue, DirectX::TexMetadata const& metadata) -> void;
  auto ReleaseInto(DeferredReleaseQueue& queue) const -> void;

  [[nodiscard]]
  auto GetTexture() const -> wand::SharedDeviceHandle<wand::Texture> const&;

private:
  wand::SharedDeviceHandle<wand::Texture> tex_;
};
}
