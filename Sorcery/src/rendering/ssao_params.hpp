#pragma once

#include <cstdint>


namespace sorcery::rendering {
struct SsaoParams {
  float radius{0.1f};
  float bias{0.025f};
  float power{6.0f};
  std::uint32_t sample_count{12};

  auto operator==(SsaoParams const&) const -> bool = default;
};
}
