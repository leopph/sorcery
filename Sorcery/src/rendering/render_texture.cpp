#include "render_texture.hpp"

#include "sorcery/host/rendering/deferred_release_queue.hpp"
#include "sorcery/rendering/dxgi_format.hpp"


namespace sorcery::rendering {
auto RenderTexture::Init(wand::GraphicsDevice& device, DeferredReleaseQueue& queue,
                         DirectX::TexMetadata const& metadata) -> void {
  ReleaseInto(queue);

  wand::TextureDesc desc;
  desc.width = static_cast<UINT>(metadata.width);
  desc.mip_levels = static_cast<UINT16>(metadata.mipLevels);
  desc.format = metadata.format;
  desc.sample_count = 1;
  desc.depth_stencil = false;
  desc.render_target = false;
  desc.shader_resource = true;
  desc.unordered_access = false;
  desc.component_mapping = GetFormatChannelCount(metadata.format) == 1
                             ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
                               D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                               D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                               D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                               D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1)
                             : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

  if (metadata.dimension == DirectX::TEX_DIMENSION_TEXTURE1D) {
    desc.dimension = wand::TextureDimension::k1D;
    desc.height = 1;
    desc.depth_or_array_size = static_cast<UINT16>(metadata.arraySize);
  } else if (metadata.dimension == DirectX::TEX_DIMENSION_TEXTURE2D) {
    if (metadata.IsCubemap()) {
      desc.dimension = wand::TextureDimension::kCube;
    } else {
      desc.dimension = wand::TextureDimension::k2D;
    }
    desc.height = static_cast<UINT>(metadata.height);
    desc.depth_or_array_size = static_cast<UINT16>(metadata.arraySize);
  } else if (metadata.dimension == DirectX::TEX_DIMENSION_TEXTURE3D) {
    desc.dimension = wand::TextureDimension::k3D;
    desc.height = static_cast<UINT>(metadata.height);
    desc.depth_or_array_size = static_cast<UINT16>(metadata.depth);
  }

  tex_ = device.CreateTexture(desc, wand::CpuAccess::kNone, nullptr);
}


auto RenderTexture::ReleaseInto(DeferredReleaseQueue& queue) const -> void {
  if (tex_) {
    queue.Release(tex_);
  }
}


auto RenderTexture::GetTexture() const -> wand::SharedDeviceHandle<wand::Texture> const& {
  return tex_;
}
}
