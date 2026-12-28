#pragma once

#include <expected>
#include <string>


namespace sorcery::mage {
struct EditorSettings {
  static constexpr auto kUnlimitedFrameRate{-1};
  static constexpr auto kDefaultTargetFrameRate{200};
  static constexpr auto kMinTargetFrameRate{30};

  bool dark_mode{true};
  int target_frame_rate{kDefaultTargetFrameRate};

  float scene_cam_speed{5.0f};
  float scene_cam_near{0.1f};
  float scene_cam_far{1000.0f};
  float scene_cam_fov{60.0f};
  bool show_scene_grid{false};

  auto operator==(EditorSettings const&) const -> bool = default;
};


[[nodiscard]]
auto LoadEditorSettings() -> std::expected<EditorSettings, std::string>;

[[nodiscard]]
auto SaveEditorSettings(EditorSettings const& settings) -> std::expected<void, std::string>;
}
