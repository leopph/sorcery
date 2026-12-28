#pragma once

#include <expected>
#include <filesystem>
#include <string>

// yaml-cpp incorrectly uses dllexport specifiers so we silence their warnings
#pragma warning (push)
#pragma warning (disable: 4251 4275)
#include <yaml-cpp/yaml.h>
#pragma warning (pop)

#include <sorcery/Core.hpp>


namespace sorcery {
// Returns the root map of the file. A missing or empty file is not an error, it results in an empty map.
[[nodiscard]] SORCERYAPI
auto LoadSettingsFile(std::filesystem::path const& path) -> std::expected<YAML::Node, std::string>;

// Replaces the file only after all of the new contents were written, so a failed save cannot corrupt it.
[[nodiscard]] SORCERYAPI
auto SaveSettingsFile(std::filesystem::path const& path, YAML::Node const& root) -> std::expected<void, std::string>;
}
