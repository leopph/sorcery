#include "camera_setup.hpp"

#include <algorithm>

#include "random.hpp"
#include "rendering/projection_utils.hpp"
#include "rendering/render_formats.hpp"
#include "rendering/render_view_factory.hpp"
#include "rendering/registries/view_state_registry.hpp"
#include "sorcery/host/rendering/render_frame.hpp"


namespace sorcery::rendering {
namespace {
auto constexpr kTaaSubpixelSampleCount = 8u;


[[nodiscard]]
auto ComputeJitterNdc(std::uint64_t const frame_number, UINT const width, UINT const height) -> Vector2 {
  auto const jitter_idx = frame_number % kTaaSubpixelSampleCount;

  if constexpr (true) {
    auto const [r2_x, r2_y]{R2Sequence2d(jitter_idx)};
    return Vector2{
      // R2 is in [0,1]. We are creating the jitter offset in NDC space [-1, 1].
      // In NDC space, one pixel is 2/W and 2/H in size. The valid jitter range is +- half a pixel.
      // So this offset needs to be in [-1/W, 1/W] and [-1/H, 1/H].
      (r2_x - 0.5f) * 2.0f / static_cast<float>(width),
      (r2_y - 0.5f) * 2.0f / static_cast<float>(height)
    };
  } else {
    auto const halton_x{HaltonSequence(jitter_idx + 1, 2)};
    auto const halton_y{HaltonSequence(jitter_idx + 1, 3)};
    return Vector2{
      (2 * halton_x - 1) / static_cast<float>(width),
      (2 * halton_y - 1) / static_cast<float>(height)
    };
  }
}


namespace {
[[nodiscard]] auto MakeTaaAccumulationRtDesc(Extent2D<unsigned> const size, DXGI_FORMAT const format) {
  return RenderTarget::Desc{
    .width = size.width,
    .height = size.height,
    .color_format = format,
    .depth_stencil_format = std::nullopt,
    .sample_count = 1,
    .debug_name = L"View TAA Accumulation RT",
    .enable_unordered_access = true,
    .color_clear_value = std::array{0.0f, 0.0f, 0.0f, 1.0f},
    .depth_clear_value = 0.0f,
    .stencil_clear_value = 0,
    .dimension = wand::TextureDimension::k2D,
    .depth_or_array_size = 1
  };
}
}
}


CameraSetup::CameraSetup(wand::GraphicsDevice& device, ViewStateRegistry& view_state_registry) :
  device_{&device},
  view_state_registry_{&view_state_registry} {}


// Logically non-const
// ReSharper disable once CppMemberFunctionMayBeConst
auto CameraSetup::Prepare(
  std::span<CameraView const> const views,
  RenderFrame& frame,
  ConstantBufferAllocator<ShaderPerViewConstants>& cb_allocator,
  std::vector<PreparedCamera>& out
) -> void {
  out.clear();

  for (auto const& view : views) {
    auto const& rt_desc = view.rt->GetDesc();
    auto const rt_width = rt_desc.width;
    auto const rt_height = rt_desc.height;

    auto const vp = CD3DX12_VIEWPORT{
      view.normalized_viewport.left * static_cast<FLOAT>(rt_width),
      view.normalized_viewport.top * static_cast<float>(rt_height),
      std::max(
        view.normalized_viewport.right * static_cast<float>(rt_width) - view.normalized_viewport.left * static_cast<
          FLOAT>(rt_width), 1.0f),
      std::max(
        view.normalized_viewport.bottom * static_cast<float>(rt_height) - view.normalized_viewport.top * static_cast<
          float>(rt_height), 1.0f),
    };

    auto const scissor = CD3DX12_RECT{
      static_cast<LONG>(view.normalized_viewport.left * static_cast<FLOAT>(rt_width)),
      static_cast<LONG>(view.normalized_viewport.top * static_cast<FLOAT>(rt_height)),
      std::max(static_cast<LONG>(view.normalized_viewport.right * static_cast<FLOAT>(rt_width)), 1l),
      std::max(static_cast<LONG>(view.normalized_viewport.bottom * static_cast<FLOAT>(rt_height)), 1l),
    };

    auto const vp_aspect = vp.Width / vp.Height;
    auto const vp_width = static_cast<UINT>(vp.Width);
    auto const vp_height = static_cast<UINT>(vp.Height);

    auto const jitter_ndc = ComputeJitterNdc(frame.GetNumber(), vp_width, vp_height);

    auto const view_mtx = Camera::CalculateViewMatrix(view.position, view.right, view.up, view.forward);
    auto const proj_mtx = TransformProjectionMatrixForRendering(
      Camera::CalculateProjectionMatrix(view.type, view.fov_vert_deg, view.size_vert, vp_aspect, view.near_plane,
        view.far_plane) * Matrix4::Translate(Vector3{jitter_ndc, 0}));
    auto const view_proj_mtx = view_mtx * proj_mtx;

    auto const history = [&] {
      if (view.history.IsNone()) {
        return static_cast<ViewState*>(nullptr);
      }

      return &view_state_registry_->GetOrCreate(view.history);
    }();

    auto history_valid = false;
    auto history_view_proj_mtx = view_proj_mtx;
    auto history_jitter_ndc = jitter_ndc;
    auto taa_history_rt = static_cast<RenderTarget*>(nullptr);

    if (history) {
      auto& history_rt = history->taa_history_rt;
      auto const needs_new_history_rt = !history_rt || history->taa_history_rt->GetDesc().width != vp_width ||
                                        history_rt->GetDesc().height != vp_height;

      if (needs_new_history_rt) {
        if (history_rt) {
          frame.GetDeferredReleaseQueue().Release(history_rt->GetColorTex());
        }

        history_rt = RenderTarget::New(*device_,
          MakeTaaAccumulationRtDesc(Extent2D{.width = vp_width, .height = vp_height}, kTaaHistoryFormat));
      }

      history_valid = !needs_new_history_rt && history->last_used_frame + 1 == frame.GetNumber();

      if (history_valid) {
        history_view_proj_mtx = history->prev_view_proj_mtx;
        history_jitter_ndc = history->prev_jitter_ndc;
      }

      history->prev_view_proj_mtx = view_proj_mtx;
      history->prev_jitter_ndc = jitter_ndc;
      history->last_used_frame = frame.GetNumber();

      taa_history_rt = history->taa_history_rt.get();
    }

    auto const render_view = CreateRenderView({
      .view_mtx = view_mtx,
      .proj_mtx = proj_mtx,
      .prev_view_proj_mtx = history_view_proj_mtx,
      .viewport = vp,
      .scissor = scissor,
      .near_plane = view.near_plane,
      .far_plane = view.far_plane
    }, cb_allocator);

    out.emplace_back(render_view, history_view_proj_mtx, jitter_ndc, history_jitter_ndc, view.rt.get(), taa_history_rt,
      history_valid);
  }
}
}
