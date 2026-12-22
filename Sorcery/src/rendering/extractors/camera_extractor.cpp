#include "camera_extractor.hpp"

#include <flat_set>
#include <utility>


namespace sorcery::rendering {
// Logically a non-static member
// ReSharper disable once CppMemberFunctionMayBeStatic
auto CameraExtractor::Extract(
  std::span<View const> const views,
  std::vector<CameraView>& out_camera_views,
  std::vector<std::shared_ptr<RenderTarget>>& out_unique_render_targets
) const -> void {
  out_camera_views.clear();
  out_unique_render_targets.clear();

  out_camera_views.reserve(views.size());

  auto unique_rts = std::flat_set{std::sorted_unique, std::move(out_unique_render_targets)};

  for (auto const& view : views) {
    assert(view.camera && "View camera cannot be null!");
    assert(view.target && "View target cannot be null!");

    auto const& cam = *view.camera;

    out_camera_views.emplace_back(cam.GetPosition(), cam.GetRightAxis(), cam.GetUpAxis(), cam.GetForwardAxis(),
      cam.GetNearClipPlane(), cam.GetFarClipPlane(), cam.GetType(), cam.GetVerticalPerspectiveFov(),
      cam.GetVerticalOrthographicSize(), view.viewport, view.target, view.history);

    unique_rts.emplace(view.target);
  }

  out_unique_render_targets = std::move(unique_rts).extract();
}
}
