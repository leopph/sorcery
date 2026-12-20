#pragma once

#include <array>
#include <cstdint>

#include "wand/wand.hpp"

#include "sorcery/object_id.hpp"


namespace sorcery {
class Material;


namespace rendering {
class RenderResourceRegistry;
class RenderMaterial;
class UploadArena;
class DeferredReleaseQueue;
class TextureResolver;


class MaterialResolver {
public:
  MaterialResolver(wand::GraphicsDevice& device, RenderResourceRegistry& resource_registry,
                   TextureResolver& texture_resolver);
  MaterialResolver(MaterialResolver const& other) = delete;
  MaterialResolver(MaterialResolver&& other) noexcept = delete;

  ~MaterialResolver() = default;

  auto operator=(MaterialResolver const& other) -> MaterialResolver& = delete;
  auto operator=(MaterialResolver&& other) -> MaterialResolver& = delete;

  [[nodiscard]]
  auto Resolve(
    Material const& mtl,
    UploadArena& upload_arena,
    DeferredReleaseQueue& release_queue,
    std::uint64_t frame_number,
    wand::CommandList& cmd
  ) const -> RenderMaterial&;

private:
  struct ResolvedMaterialTextures {
    std::array<ObjectId, 7> obj_ids{};
    std::array<std::uint32_t, 7> srv_indices{};
  };


  static
  auto UploadMaterial(
    Material const& mtl,
    ResolvedMaterialTextures const& textures,
    RenderMaterial& render_mtl,
    UploadArena& upload_arena,
    wand::CommandList& cmd
  ) -> void;


  wand::GraphicsDevice* device_;
  RenderResourceRegistry* resource_registry_;
  TextureResolver* texture_resolver_;
};
}
}
