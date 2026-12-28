#include "sorcery/host/project_settings.hpp"

#include <format>
#include <utility>

#include "rendering/render_settings.hpp"
#include "rendering/scene_renderer.hpp"
#include "sorcery/serialization.hpp"
#include "sorcery/host/settings_file.hpp"


namespace sorcery {
namespace {
constexpr auto kFileName = "ProjectSettings.yaml";
constexpr auto kRenderingKey = "rendering";
}


auto LoadProjectSettings(
  std::filesystem::path const& project_dir_abs,
  rendering::SceneRenderer& scene_renderer
) -> std::expected<void, std::string> {
  // Start from the defaults so that nothing carries over from the previously loaded project.
  rendering::RenderSettings render_settings;
  scene_renderer.SetRenderSettings(render_settings);

  auto const root = LoadSettingsFile(project_dir_abs / kFileName);

  if (!root) {
    return std::unexpected{root.error()};
  }

  if (auto const rendering_node = (*root)[kRenderingKey]; rendering_node && !rendering_node.IsNull()) {
    if (!rendering_node.IsMap()) {
      return std::unexpected{std::format("Failed to load {}: \"{}\" is not a map.", kFileName, kRenderingKey)};
    }

    ReflectionDeserializeFromYaml(rendering_node, render_settings, YamlDeserializeContext{});
    scene_renderer.SetRenderSettings(render_settings);
  }

  return {};
}


auto SaveProjectSettings(
  std::filesystem::path const& project_dir_abs,
  rendering::SceneRenderer const& scene_renderer
) -> std::expected<void, std::string> {
  auto const path = project_dir_abs / kFileName;

  // Load the file first to keep the sections that are not handled here.
  auto root = LoadSettingsFile(path);

  if (!root) {
    return std::unexpected{std::move(root).error()};
  }

  (*root)[kRenderingKey] = ReflectionSerializeToYaml(scene_renderer.GetRenderSettings(), YamlSerializeContext{});
  return SaveSettingsFile(path, *root);
}
}
