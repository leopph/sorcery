#include "ibl_bake_pass.hpp"

#include <array>
#include <cmath>
#include <span>

#include "rendering/common_samplers.hpp"
#include "rendering/pipeline_presets.hpp"
#include "rendering/render_formats.hpp"

#ifndef NDEBUG
#include "rendering/shaders/generated/Debug/brdf_integration_ps.h"
#include "rendering/shaders/generated/Debug/brdf_integration_vs.h"
#include "rendering/shaders/generated/Debug/envmap_prefilter_ps.h"
#include "rendering/shaders/generated/Debug/envmap_prefilter_vs.h"
#include "rendering/shaders/generated/Debug/irradiance_ps.h"
#include "rendering/shaders/generated/Debug/irradiance_vs.h"
#else
#include "rendering/shaders/generated/Release/brdf_integration_ps.h"
#include "rendering/shaders/generated/Release/brdf_integration_vs.h"
#include "rendering/shaders/generated/Release/envmap_prefilter_ps.h"
#include "rendering/shaders/generated/Release/envmap_prefilter_vs.h"
#include "rendering/shaders/generated/Release/irradiance_ps.h"
#include "rendering/shaders/generated/Release/irradiance_vs.h"
#endif


namespace sorcery::rendering {
IblBakePass::IblBakePass(wand::GraphicsDevice& device) :
  irradiance_pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_irradiance_vs_bytes, ARRAYSIZE(g_irradiance_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_irradiance_ps_bytes, ARRAYSIZE(g_irradiance_ps_bytes)},
      .depth_stencil_state = kDepthStencilDisabled, .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {kIrradianceMapFormat}, .NumRenderTargets = 1}
      },
    }, sizeof(IrradianceDrawParams) / 4)
  },
  prefilter_pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_envmap_prefilter_vs_bytes, ARRAYSIZE(g_envmap_prefilter_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_envmap_prefilter_ps_bytes, ARRAYSIZE(g_envmap_prefilter_ps_bytes)},
      .depth_stencil_state = kDepthStencilDisabled, .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {kPrefilteredEnvMapFormat}, .NumRenderTargets = 1}
      },
    }, sizeof(EnvmapPrefilterDrawParams) / 4)
  },
  brdf_integration_pso_{
    device.CreatePipelineState(wand::PipelineDesc{
      .vs = CD3DX12_SHADER_BYTECODE{&g_brdf_integration_vs_bytes, ARRAYSIZE(g_brdf_integration_vs_bytes)},
      .ps = CD3DX12_SHADER_BYTECODE{&g_brdf_integration_ps_bytes, ARRAYSIZE(g_brdf_integration_ps_bytes)},
      .depth_stencil_state = kDepthStencilDisabled, .rt_formats = CD3DX12_RT_FORMAT_ARRAY{
        D3D12_RT_FORMAT_ARRAY{.RTFormats = {kBrdfIntegrationMapFormat}, .NumRenderTargets = 1}
      },
    }, 0)
  },
  brdf_integration_map_{
    device.CreateTexture(wand::TextureDesc{
      .dimension = wand::TextureDimension::k2D, .width = kBrdfIntegrationMapSize, .height = kBrdfIntegrationMapSize,
      .depth_or_array_size = 1, .mip_levels = 1,
      .format = kBrdfIntegrationMapFormat, .sample_count = 1,
      .component_mapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .depth_stencil = false, .render_target = true,
      .shader_resource = true, .unordered_access = false
    }, wand::CpuAccess::kNone, std::array{
      D3D12_CLEAR_VALUE{.Format = kBrdfIntegrationMapFormat, .Color = {0.F, 0.F, 0.F, 1.F}}
    }.data())
  } {}


auto IblBakePass::RecordBrdfIntegration(wand::CommandList& cmd) const -> void {
  auto constexpr brdf_integration_viewport = D3D12_VIEWPORT{
    .TopLeftX = 0.F, .TopLeftY = 0.F, .Width = static_cast<FLOAT>(kBrdfIntegrationMapSize),
    .Height = static_cast<FLOAT>(kBrdfIntegrationMapSize), .MinDepth = 0.F, .MaxDepth = 1.F
  };

  auto constexpr brdf_integration_scissor_rect = D3D12_RECT{
    .left = 0, .top = 0, .right = kBrdfIntegrationMapSize, .bottom = kBrdfIntegrationMapSize
  };

  cmd.SetPipelineState(*brdf_integration_pso_);
  cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cmd.SetRenderTargets(std::array{static_cast<wand::Texture const*>(brdf_integration_map_.get())}, nullptr);
  cmd.SetViewports(std::span{&brdf_integration_viewport, 1});
  cmd.SetScissorRects(std::span{&brdf_integration_scissor_rect, 1});
  cmd.ClearRenderTarget(*brdf_integration_map_, std::array{0.F, 0.F, 0.F, 1.F}, {});
  cmd.DrawInstanced(3, 1, 0, 0);

  cmd.Seal(*brdf_integration_map_);
}


auto IblBakePass::Record(wand::CommandList& cmd, CommonSamplers const& samplers, Input const& input) const -> void {
  RecordIrradiance(cmd, samplers, *input.env_map, *input.irradiance_map);
  RecordPrefilter(cmd, samplers, *input.env_map, *input.prefiltered_env_map);
}


auto IblBakePass::GetBrdfIntegrationMap() const -> wand::Texture const& {
  return *brdf_integration_map_;
}


auto IblBakePass::RecordIrradiance(
  wand::CommandList& cmd,
  CommonSamplers const& samplers,
  wand::Texture const& env_map,
  wand::Texture const& irradiance_map
) const -> void {
  auto const& irradiance_map_desc = irradiance_map.GetDesc();

  auto const irradiance_viewport = CD3DX12_VIEWPORT{
    0.0F, 0.0F, static_cast<FLOAT>(irradiance_map_desc.width), static_cast<FLOAT>(irradiance_map_desc.height)
  };

  auto const irradiance_scissor = D3D12_RECT{
    .left = 0, .top = 0, .right = static_cast<LONG>(irradiance_map_desc.width),
    .bottom = static_cast<LONG>(irradiance_map_desc.height)
  };

  cmd.SetPipelineState(*irradiance_pso_);
  cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cmd.SetRenderTargets(std::array{&irradiance_map}, nullptr);
  cmd.SetViewports(std::span{static_cast<D3D12_VIEWPORT const*>(&irradiance_viewport), 1});
  cmd.SetScissorRects(std::span{&irradiance_scissor, 1});
  cmd.ClearRenderTarget(irradiance_map, std::array{0.F, 0.F, 0.F, 1.F}, {});

  cmd.SetPipelineParameter(wand::ParamField<IrradianceDrawParams>{}, {
    .environment_map_idx = cmd.ReferenceShaderResource(env_map),
    .bi_clamp_samp_idx = samplers.bi_clamp.Get(),
    .pad = {}
  });

  cmd.DrawInstanced(3, 6, 0, 0);
  cmd.Seal(irradiance_map);
}


auto IblBakePass::RecordPrefilter(
  wand::CommandList& cmd,
  CommonSamplers const& samplers,
  wand::Texture const& env_map,
  wand::Texture const& prefiltered_env_map
) const -> void {
  cmd.SetPipelineState(*prefilter_pso_);
  cmd.SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  cmd.SetShaderResource(WAND_PARAM(EnvmapPrefilterDrawParams, env_map_idx), env_map);
  cmd.SetPipelineParameter(WAND_PARAM(EnvmapPrefilterDrawParams, tri_clamp_samp_idx), samplers.tri_clamp.Get());

  auto const& envmap_desc = prefiltered_env_map.GetDesc();
  auto const mip_count = wand::GetActualMipLevels(envmap_desc);

  for (auto mip = 0uz; mip < mip_count; ++mip) {
    auto const mip_scale = std::pow(0.5, mip);
    auto const mip_width = static_cast<UINT>(envmap_desc.width * mip_scale);
    auto const mip_height = static_cast<UINT>(envmap_desc.height * mip_scale);

    auto const envmap_viewport = CD3DX12_VIEWPORT{
      0.0F, 0.0F, static_cast<FLOAT>(mip_width), static_cast<FLOAT>(mip_height)
    };

    auto const envmap_scissor = D3D12_RECT{
      .left = 0, .top = 0, .right = static_cast<LONG>(mip_width), .bottom = static_cast<LONG>(mip_height)
    };

    cmd.SetViewports(std::span{static_cast<D3D12_VIEWPORT const*>(&envmap_viewport), 1});
    cmd.SetScissorRects(std::span{&envmap_scissor, 1});
    cmd.SetRenderTargets(std::array{&prefiltered_env_map}, nullptr,
      static_cast<UINT16>(mip));
    cmd.ClearRenderTarget(prefiltered_env_map, std::array{0.F, 0.F, 0.F, 1.F}, {},
      static_cast<UINT16>(mip));

    auto const roughness = static_cast<float>(mip) / static_cast<float>(mip_count - 1);
    cmd.SetPipelineParameter(WAND_PARAM(EnvmapPrefilterDrawParams, roughness), roughness);

    cmd.DrawInstanced(3, 6, 0, 0);
    cmd.Seal(prefiltered_env_map);
  }
}
}
