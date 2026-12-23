#pragma once

#include "wand/wand.hpp"


namespace sorcery::rendering {
struct CommonSamplers;


class IblBakePass {
public:
  struct Input {
    wand::Texture const* env_map;
    wand::Texture const* irradiance_map;
    wand::Texture const* prefiltered_env_map;
  };


  explicit
  IblBakePass(wand::GraphicsDevice& device);

  auto RecordBrdfIntegration(
    wand::CommandList& cmd
  ) const -> void;

  auto Record(
    wand::CommandList& cmd,
    CommonSamplers const& samplers,
    Input const& input
  ) const -> void;

  [[nodiscard]]
  auto GetBrdfIntegrationMap() const -> wand::Texture const&;

private:
  auto RecordIrradiance(
    wand::CommandList& cmd,
    CommonSamplers const& samplers,
    wand::Texture const& env_map,
    wand::Texture const& irradiance_map
  ) const -> void;

  auto RecordPrefilter(
    wand::CommandList& cmd,
    CommonSamplers const& samplers,
    wand::Texture const& env_map,
    wand::Texture const& prefiltered_env_map
  ) const -> void;

  wand::SharedDeviceHandle<wand::PipelineState> irradiance_pso_;
  wand::SharedDeviceHandle<wand::PipelineState> prefilter_pso_;
  wand::SharedDeviceHandle<wand::PipelineState> brdf_integration_pso_;
  wand::SharedDeviceHandle<wand::Texture> brdf_integration_map_;
  static auto constexpr kBrdfIntegrationMapSize = 128u;
};
}
