#include "material_resolver.hpp"

#include <cassert>

#include "rendering/registries/render_resource_registry.hpp"
#include "rendering/shaders/shader_interop.h"
#include "sorcery/assets/Material.hpp"
#include "sorcery/host/rendering/texture_resolver.hpp"
#include "sorcery/host/rendering/upload_arena.hpp"


namespace sorcery::rendering {
namespace {
[[nodiscard]]
auto ToShaderBlendMode(MaterialBlendMode const mode) -> int {
  switch (mode) {
    case MaterialBlendMode::kOpaque: return BLEND_MODE_OPAQUE;
    case MaterialBlendMode::kAlphaClip: return BLEND_MODE_ALPHA_CLIP;
  }

  assert(false && "Invalid material blend mode.");
  return BLEND_MODE_OPAQUE;
}
}


MaterialResolver::MaterialResolver(wand::GraphicsDevice& device, RenderResourceRegistry& resource_registry,
                                   TextureResolver& texture_resolver) :
  device_{&device},
  resource_registry_{&resource_registry},
  texture_resolver_{&texture_resolver} {}


auto MaterialResolver::Resolve(
  Material const& mtl,
  UploadArena& upload_arena,
  DeferredReleaseQueue& release_queue,
  std::uint64_t const frame_number,
  wand::CommandList& cmd
) const -> RenderMaterial& {
  auto const [render_mtl, is_new] = resource_registry_->CreateOrGetMaterial(mtl.GetId(), release_queue);

  // Shortcut so that we don't have to do expensive texture resolutions just to determine whether we need to upload the material.
  if (render_mtl->GetLastResolvedFrameNumber() == frame_number) {
    return *render_mtl;
  }

  // Check whether we need to upload the material.
  // Either the material revision changed or the textures referenced by the material changed.
  // To check the latter case, we have to resolve the textures.

  std::array const textures{
    mtl.GetBaseColorMap().Observe(),
    mtl.GetMetallicMap().Observe(),
    mtl.GetRoughnessMap().Observe(),
    mtl.GetAoMap().Observe(),
    mtl.GetNormalMap().Observe(),
    mtl.GetOpacityMap().Observe(),
    mtl.GetEmissiveMap().Observe()
  };

  ResolvedMaterialTextures resolved;
  resolved.srv_indices.fill(INVALID_RES_IDX);

  for (auto i = 0uz; i < textures.size(); ++i) {
    auto const tex = textures[i];

    if (!tex) {
      continue;
    }

    auto const gpu_tex = texture_resolver_->Resolve(*tex, upload_arena, release_queue, cmd);

    resolved.obj_ids[i] = tex->GetId();
    resolved.srv_indices[i] = gpu_tex->GetShaderResource();
  }

  if (is_new || mtl.GetRevision() != render_mtl->GetRevision() || resolved.obj_ids != render_mtl->GetTextureIds()) {
    UploadMaterial(mtl, resolved, *render_mtl, upload_arena, cmd);
  }

  // Mark the material with a timestamp.
  render_mtl->SetLastResolvedFrameNumber(frame_number);

  return *render_mtl;
}


auto MaterialResolver::UploadMaterial(
  Material const& mtl,
  ResolvedMaterialTextures const& textures,
  RenderMaterial& render_mtl,
  UploadArena& upload_arena,
  wand::CommandList& cmd) -> void {
  ShaderMaterial const shader_mtl{
    .base_color = mtl.GetBaseColorVector(),
    .base_color_map_idx = textures.srv_indices[0],
    .emissive = mtl.GetEmissiveColorVector() * mtl.GetEmissiveIntensity(),
    .emissive_map_idx = textures.srv_indices[6],
    .metallic = mtl.GetMetallic(),
    .metallic_map_idx = textures.srv_indices[1],
    .roughness = mtl.GetRoughness(),
    .roughness_map_idx = textures.srv_indices[2],
    .ao = mtl.GetAo(),
    .ao_map_idx = textures.srv_indices[3],
    .normal_map_idx = textures.srv_indices[4],
    .opacity_map_idx = textures.srv_indices[5],
    .alpha_threshold = mtl.GetAlphaThreshold(),
    .blend_mode = ToShaderBlendMode(mtl.GetBlendMode()),
    .opacity = mtl.GetOpacity(),
    .opacity_channel = mtl.GetOpacityChannel(),
    .uv_scale = mtl.GetUvScale(),
    .uv_offset = mtl.GetUvOffset()
  };

  upload_arena.UploadBuffer(cmd, render_mtl.GetBufferView(), 0, std::span{
    reinterpret_cast<std::byte const*>(&shader_mtl), sizeof(shader_mtl)
  });

  render_mtl.SetRevision(mtl.GetRevision());
  render_mtl.SetTextureIds(textures.obj_ids);
}
}
