#pragma once

#include "wand/wand.hpp"


namespace sorcery::rendering {
struct CommonSamplers {
  explicit
  CommonSamplers(wand::GraphicsDevice& device);

  wand::UniqueSamplerHandle point_clamp;
  wand::UniqueSamplerHandle point_wrap;
  wand::UniqueSamplerHandle bi_clamp;
  wand::UniqueSamplerHandle tri_clamp;
  wand::UniqueSamplerHandle af16_clamp;
  wand::UniqueSamplerHandle af16_wrap;
  wand::UniqueSamplerHandle cmp_pcf_ge;
  wand::UniqueSamplerHandle cmp_pcf_le;
};
}
