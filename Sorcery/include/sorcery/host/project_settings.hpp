#pragma once

#include <expected>
#include <filesystem>
#include <string>

#include <sorcery/Core.hpp>


namespace sorcery {
namespace rendering {
class SceneRenderer;
}


[[nodiscard]] SORCERYAPI
auto LoadProjectSettings(
  std::filesystem::path const& project_dir_abs,
  rendering::SceneRenderer& scene_renderer
) -> std::expected<void, std::string>;

[[nodiscard]] SORCERYAPI
auto SaveProjectSettings(
  std::filesystem::path const& project_dir_abs,
  rendering::SceneRenderer const& scene_renderer
) -> std::expected<void, std::string>;
}
