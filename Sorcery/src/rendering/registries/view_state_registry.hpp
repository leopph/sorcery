#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>

#include "sorcery/Math.hpp"
#include "sorcery/host/rendering/view_history_key.hpp"
#include "sorcery/rendering/config.hpp"
#include "sorcery/rendering/render_target.hpp"


namespace sorcery::rendering {
class RenderFrame;


struct ViewState {
  Matrix4 prev_view_proj_mtx;
  Vector2 prev_jitter_ndc;
  std::unique_ptr<RenderTarget> taa_history_rt;
  std::uint64_t last_used_frame;
};


class ViewStateRegistry {
public:
  [[nodiscard]]
  auto GetOrCreate(ViewHistoryKey key) -> ViewState&;

  auto CollectGarbage(RenderFrame const& frame) -> void;

private:
  std::unordered_map<ViewHistoryKey, ViewState> histories_;

  static constexpr std::uint64_t kViewHistoryMaxUnusedFrames{10};
  static_assert(kViewHistoryMaxUnusedFrames >= kFramesInFlight && "View history lifetime too short!");
};
}
