#include "view_state_registry.hpp"

#include "sorcery/host/rendering/render_frame.hpp"


namespace sorcery::rendering {
auto ViewStateRegistry::GetOrCreate(ViewHistoryKey const key) -> ViewState& {
  return histories_[key];
}


auto ViewStateRegistry::CollectGarbage(RenderFrame const& frame) -> void {
  std::erase_if(histories_, [&frame](auto const& entry) {
    return frame.GetNumber() - entry.second.last_used_frame > kViewHistoryMaxUnusedFrames;
  });
}
}
