#pragma once

#include <cstdint>

#include <imgui.h>

#include "sorcery/observer_ptr.hpp"


namespace sorcery {
class Entity;
class World;


namespace mage {
class EditorApp;


class EntityHierarchyWindow {
public:
  explicit EntityHierarchyWindow(EditorApp& app);

  auto Draw() -> void;

private:
  enum class SortMode : std::uint8_t {
    kCreationOrder  = 0,
    kNameAscending  = 1,
    kNameDescending = 2
  };


  [[nodiscard]]
  auto PrecedesInDisplay(
    Entity const& lhs,
    Entity const& rhs
  ) const -> bool;

  ObserverPtr<EditorApp> app_;
  ImGuiTextFilter filter_;
  SortMode sort_mode_{SortMode::kCreationOrder};
};
}
}
