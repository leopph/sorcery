#include "sorcery/host/settings_file.hpp"

#include <format>
#include <fstream>
#include <system_error>

#include "sorcery/host/platform.hpp"


namespace sorcery {
auto LoadSettingsFile(std::filesystem::path const& path) -> std::expected<YAML::Node, std::string> {
  std::error_code ec;

  if (!std::filesystem::exists(path, ec) && !ec) {
    return YAML::Node{YAML::NodeType::Map};
  }

  std::ifstream file{path};

  if (!file) {
    return std::unexpected{std::format("Failed to open {}.", WideToUtf8(path.wstring()))};
  }

  try {
    auto root = YAML::Load(file);

    if (root.IsNull()) {
      return YAML::Node{YAML::NodeType::Map};
    }

    if (!root.IsMap()) {
      return std::unexpected{std::format("Failed to parse {}: the root is not a map.", WideToUtf8(path.wstring()))};
    }

    return root;
  } catch (YAML::Exception const& ex) {
    return std::unexpected{std::format("Failed to parse {}: {}", WideToUtf8(path.wstring()), ex.what())};
  }
}


auto SaveSettingsFile(std::filesystem::path const& path, YAML::Node const& root) -> std::expected<void, std::string> {
  auto tmp_path = path;
  tmp_path += ".tmp";

  {
    std::ofstream file{tmp_path, std::ios::out | std::ios::trunc};
    YAML::Emitter emitter{file};
    emitter << root;
    file << '\n';
    file.close();

    if (!file || !emitter.good()) {
      return std::unexpected{std::format("Failed to write {}.", WideToUtf8(tmp_path.wstring()))};
    }
  }

  std::error_code ec;
  std::filesystem::rename(tmp_path, path, ec);

  if (ec) {
    return std::unexpected{std::format("Failed to replace {}: {}", WideToUtf8(path.wstring()), ec.message())};
  }

  return {};
}
}
