#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <variant>
#include <vector>

#include <imgui.h>

#include "sorcery/observer_ptr.hpp"


namespace sorcery {
class Entity;
class Prefab;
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


  struct FilterState {
    std::unordered_set<ObserverPtr<Entity>> visible_entities;
    bool active{false};
    bool just_edited{false};
  };


  struct CreateEntityCommand {};


  struct DuplicateEntityCommand {
    ObserverPtr<Entity> target;
  };


  struct DeleteEntityCommand {
    ObserverPtr<Entity> target;
  };


  struct ReparentEntityCommand {
    ObserverPtr<Entity> target;
    ObserverPtr<Entity> new_parent;
  };


  struct InstantiatePrefabCommand {
    ObserverPtr<Prefab const> prefab;
  };


  using EntityCommand = std::variant<
    CreateEntityCommand,
    DuplicateEntityCommand,
    DeleteEntityCommand,
    ReparentEntityCommand,
    InstantiatePrefabCommand
  >;


  [[nodiscard]]
  auto DrawToolbar() -> bool;

  [[nodiscard]]
  auto BuildFilterState(
    World const& world,
    bool just_edited
  ) const -> FilterState;

  template<typename EntityRange>
  [[nodiscard]]
  auto GetDisplayOrder(
    EntityRange&& entities,
    FilterState const& filter_state
  ) const -> std::vector<ObserverPtr<Entity>>;

  [[nodiscard]]
  auto PrecedesInDisplay(
    Entity const& lhs,
    Entity const& rhs
  ) const -> bool;

  auto DrawBackgroundContextMenu() -> void;
  auto DrawEntityNode(Entity& entity, FilterState const& filter_state) -> void;
  auto DrawEntityContextMenu(Entity& entity) -> void;
  auto DrawEntityDragSource(Entity& entity) const -> void;
  auto DrawEntityDropTarget(ObserverPtr<Entity> new_parent) -> void;
  auto DrawPrefabDropTarget() -> void;

  auto ExecutePendingCommand() -> void;
  auto ExecuteDuplicate(Entity& target) const -> void;
  auto ExecuteDelete(Entity const& target) const -> void;
  auto ExecuteReparent(Entity& target, ObserverPtr<Entity> new_parent) const -> void;
  auto ExecuteInstantiatePrefab(Prefab const& prefab) const -> void;

  ObserverPtr<EditorApp> app_;
  ImGuiTextFilter filter_;
  SortMode sort_mode_{SortMode::kCreationOrder};
  std::optional<EntityCommand> pending_command_;

  constexpr static std::string_view kEntityDragDropTypeStr{"ENTITY"};
  constexpr static std::string_view kBackgroundContextMenuId{"EntityHierarchyContextMenu"};
};
}
}
