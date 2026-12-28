#include "editor_settings.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <optional>
#include <system_error>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <ShlObj_core.h>
#include <Windows.h>

#include "sorcery/reflection.hpp"
#include "sorcery/serialization.hpp"
#include "sorcery/host/settings_file.hpp"

RTTR_REGISTRATION {
  using sorcery::mage::EditorSettings;

  rttr::registration::class_<EditorSettings>("EditorSettings")
    .property("dark_mode", &EditorSettings::dark_mode)
    .property("target_frame_rate", &EditorSettings::target_frame_rate)
    .property("scene_cam_speed", &EditorSettings::scene_cam_speed)
    .property("scene_cam_near", &EditorSettings::scene_cam_near)
    .property("scene_cam_far", &EditorSettings::scene_cam_far)
    .property("scene_cam_fov", &EditorSettings::scene_cam_fov)
    .property("show_scene_grid", &EditorSettings::show_scene_grid);
}


namespace sorcery::mage {
namespace {
[[nodiscard]]
auto GetEditorSettingsDirectory() -> std::optional<std::filesystem::path> {
  PWSTR local_app_data{nullptr};
  auto const hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local_app_data);

  std::optional<std::filesystem::path> ret;

  if (SUCCEEDED(hr)) {
    ret = std::filesystem::path{local_app_data} / "Sorcery";
  }

  // Has to be freed even if the call failed.
  CoTaskMemFree(local_app_data);
  return ret;
}


constexpr auto kFileName = "EditorSettings.yaml";
constexpr auto kNoDirectoryError = "Failed to find the local app data folder.";
}


auto LoadEditorSettings() -> std::expected<EditorSettings, std::string> {
  auto const dir = GetEditorSettingsDirectory();

  if (!dir) {
    return std::unexpected{kNoDirectoryError};
  }

  auto const root = LoadSettingsFile(*dir / kFileName);

  if (!root) {
    return std::unexpected{root.error()};
  }

  EditorSettings ret;
  ReflectionDeserializeFromYaml(*root, ret, YamlDeserializeContext{});

  if (ret.target_frame_rate != EditorSettings::kUnlimitedFrameRate) {
    ret.target_frame_rate = std::max(ret.target_frame_rate, EditorSettings::kMinTargetFrameRate);
  }

  ret.scene_cam_speed = std::clamp(ret.scene_cam_speed, 0.1f, 10.0f);
  ret.scene_cam_near = std::clamp(ret.scene_cam_near, 0.01f, 10'000.0f);
  ret.scene_cam_far = std::clamp(ret.scene_cam_far, ret.scene_cam_near, 10'000.0f);
  ret.scene_cam_fov = std::clamp(ret.scene_cam_fov, 5.0f, 120.0f);
  return ret;
}


auto SaveEditorSettings(EditorSettings const& settings) -> std::expected<void, std::string> {
  auto const dir = GetEditorSettingsDirectory();

  if (!dir) {
    return std::unexpected{kNoDirectoryError};
  }

  std::error_code ec;
  std::filesystem::create_directories(*dir, ec);

  if (ec) {
    return std::unexpected{std::format("Failed to create the editor settings folder: {}", ec.message())};
  }

  return SaveSettingsFile(*dir / kFileName, ReflectionSerializeToYaml(settings, YamlSerializeContext{}));
}
}
