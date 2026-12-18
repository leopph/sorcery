#include "EntityHierarchyWindow.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <limits>
#include <ranges>
#include <string>
#include <utility>

#include "../editor_app.hpp"
#include "sorcery/util.hpp"
#include "sorcery/assets/prefab.hpp"
#include "sorcery/scene/Entity.hpp"


namespace sorcery::mage {
namespace {
auto NameLessCaseInsensitive(std::string_view const lhs, std::string_view const rhs) -> bool {
  auto const to_lower = [](char const c) {
    return std::tolower(static_cast<unsigned char>(c));
  };

  return std::ranges::lexicographical_compare(lhs, rhs, std::less{}, to_lower, to_lower);
}
}


EntityHierarchyWindow::EntityHierarchyWindow(EditorApp& app) :
  app_{std::addressof(app)} {}


auto EntityHierarchyWindow::Draw() -> void {
  ImGui::SetNextWindowSizeConstraints(ImVec2{150, 150}, ImVec2{
    std::numeric_limits<float>::max(), std::numeric_limits<float>::max()
  });

  if (rename_ctx_) {
    rename_ctx_->drawn_this_frame = false;
  }

  if (ImGui::Begin("Entities", nullptr, ImGuiWindowFlags_NoCollapse)) {
    auto const filter_edited = DrawToolbar();

    if (ImGui::BeginChild("EntityHierarchyContent", ImVec2{0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
      DrawBackgroundContextMenu();

      auto const& world = app_->GetActiveWorld();
      auto const filter_state = BuildFilterState(world, filter_edited);

      auto const roots = GetDisplayOrder(
        world.GetEntities() |
        std::views::filter([](auto const& entity) {
          return !entity->GetTransform().GetParent();
        }) |
        std::views::transform([](auto const& entity) {
          return MakeObserver(entity.get());
        }),
        filter_state);

      for (auto const root : roots) {
        DrawEntityNode(*root, filter_state);
      }
    }
    ImGui::EndChild();


    DrawEntityDropTarget(nullptr);
    DrawPrefabDropTarget();

    HandleShortcuts();
  }
  ImGui::End();

  // A rename whose entity wasn't drawn (filtered out, collapsed, deleted) is dropped, so we never touch a stale target.
  if (rename_ctx_ && !rename_ctx_->drawn_this_frame) {
    rename_ctx_.reset();
    pending_rename_action_.reset();
  }

  set_all_open_.reset();

  ExecutePendingRenameAction();
  ExecutePendingCommand();
}


auto EntityHierarchyWindow::DrawToolbar() -> bool {
  auto constexpr sort_mode_names = std::array{"Creation Order", "Name (A-Z)", "Name (Z-A)"};

  auto const sort_combo_width = ImGui::CalcTextSize(sort_mode_names[0]).x + ImGui::GetFrameHeight() +
                                ImGui::GetStyle().FramePadding.x * 2;

  ImGui::SetNextItemWidth(
    std::max(ImGui::GetContentRegionAvail().x - sort_combo_width - ImGui::GetStyle().ItemSpacing.x, 1.0f));

  auto const filter_edited = ImGui::InputTextWithHint("##EntityFilter", "Search", filter_.InputBuf,
    IM_ARRAYSIZE(filter_.InputBuf));

  if (filter_edited) {
    filter_.Build();
  }

  ImGui::SameLine();
  ImGui::SetNextItemWidth(sort_combo_width);

  if (auto sort_mode_idx = static_cast<int>(sort_mode_);
    ImGui::Combo("##EntitySort", &sort_mode_idx, sort_mode_names.data(), static_cast<int>(sort_mode_names.size()))) {
    sort_mode_ = static_cast<SortMode>(sort_mode_idx);
  }

  return filter_edited;
}


auto EntityHierarchyWindow::BuildFilterState(World const& world, bool const just_edited) const -> FilterState {
  auto ret = FilterState{
    .active = filter_.IsActive(),
    .just_edited = just_edited
  };

  if (!ret.active) {
    return ret;
  }

  for (auto const& entity : world.GetEntities()) {
    auto const name = entity->GetName();

    if (!filter_.PassFilter(name.data(), name.data() + name.size())) {
      continue;
    }

    for (auto e = MakeObserver(entity.get()); e && ret.visible_entities.emplace(e).second;) {
      auto const* const parent = e->GetTransform().GetParent();
      e = parent ? parent->GetEntity() : nullptr;
    }
  }

  return ret;
}


template<typename EntityRange>
auto EntityHierarchyWindow::GetDisplayOrder(
  EntityRange&& entities,
  FilterState const& filter_state
) const -> std::vector<ObserverPtr<Entity>> {
  auto ret = std::forward<EntityRange>(entities) |
             std::views::filter([&filter_state](auto const entity) {
               return !filter_state.active || filter_state.visible_entities.contains(entity);
             }) |
             std::ranges::to<std::vector<ObserverPtr<Entity>>>();

  if (sort_mode_ != SortMode::kCreationOrder) {
    std::ranges::stable_sort(ret, [this](auto const lhs, auto const rhs) {
      return PrecedesInDisplay(*lhs, *rhs);
    });
  }

  return ret;
}


auto EntityHierarchyWindow::PrecedesInDisplay(Entity const& lhs, Entity const& rhs) const -> bool {
  switch (sort_mode_) {
    case SortMode::kNameAscending: {
      return NameLessCaseInsensitive(lhs.GetName(), rhs.GetName());
    }
    case SortMode::kNameDescending: {
      return NameLessCaseInsensitive(rhs.GetName(), lhs.GetName());
    }
    case SortMode::kCreationOrder: {
      break;
    }
  }

  return false;
}


auto EntityHierarchyWindow::DrawBackgroundContextMenu() -> void {
  if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
    ImGui::OpenPopup(kBackgroundContextMenuId.data());
  }

  if (ImGui::BeginPopup(kBackgroundContextMenuId.data())) {
    if (ImGui::MenuItem("Create New Entity")) {
      pending_command_ = CreateEntityCommand{.parent = nullptr};
    }

    ImGui::Separator();

    if (ImGui::MenuItem("Expand All")) {
      pending_command_ = SetAllOpenCommand{.open = true};
    }

    if (ImGui::MenuItem("Collapse All")) {
      pending_command_ = SetAllOpenCommand{.open = false};
    }

    ImGui::EndPopup();
  }
}


auto EntityHierarchyWindow::DrawEntityNode(Entity& entity, FilterState const& filter_state) -> void {
  auto const children = GetDisplayOrder(
    entity.GetTransform().GetChildren() |
    std::views::transform([](auto const* const child) {
      return child->GetEntity();
    }),
    filter_state);

  ImGuiTreeNodeFlags flags{ImGuiTreeNodeFlags_OpenOnArrow};

  if (children.empty()) {
    flags |= ImGuiTreeNodeFlags_Leaf;
  } else {
    flags |= ImGuiTreeNodeFlags_DefaultOpen;

    if (set_all_open_) {
      ImGui::SetNextItemOpen(*set_all_open_);
    } else if (filter_state.active && filter_state.just_edited) {
      ImGui::SetNextItemOpen(true);
    }
  }

  if (app_->GetSelectedObject() && app_->GetSelectedObject().Get().Get() == &entity) {
    flags |= ImGuiTreeNodeFlags_Selected;
  }

  auto const is_renaming = IsRenaming(entity);

  if (is_renaming) {
    flags |= ImGuiTreeNodeFlags_AllowOverlap;
    rename_ctx_->drawn_this_frame = true;
  }

  auto const name = is_renaming ? std::string_view{} : entity.GetName();
  auto const is_open{
    ImGui::TreeNodeEx(static_cast<void const*>(&entity), flags, "%.*s", static_cast<int>(name.size()), name.data())
  };

  // Collapsed nodes don't draw their children, so write the descendants' open state directly.
  if (set_all_open_ && !is_open) {
    SetSubtreeOpenState(entity, *set_all_open_);
  }

  if (is_renaming) {
    DrawRenameInput();
  } else {
    DrawEntityDragSource(entity);
    DrawEntityDropTarget(MakeObserver(&entity));

    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
      app_->SetSelectedObject(MakeObjectPtr(MakeObserver(&entity)));
    }

    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsItemToggledOpen()) {
      pending_command_ = BeginRenameCommand{MakeObserver(&entity)};
    }

    DrawEntityContextMenu(entity);
  }

  if (is_open) {
    for (auto const child : children) {
      DrawEntityNode(*child, filter_state);
    }

    ImGui::TreePop();
  }
}


auto EntityHierarchyWindow::DrawEntityContextMenu(Entity& entity) -> void {
  if (ImGui::BeginPopupContextItem()) {
    app_->SetSelectedObject(MakeObjectPtr(MakeObserver(&entity)));

    if (ImGui::MenuItem("Create Child")) {
      pending_command_ = CreateEntityCommand{.parent = MakeObserver(&entity)};
    }

    if (ImGui::MenuItem("Rename", "F2")) {
      pending_command_ = BeginRenameCommand{MakeObserver(&entity)};
    }

    if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
      pending_command_ = DuplicateEntityCommand{MakeObserver(&entity)};
    }

    if (ImGui::MenuItem("Move to Root", nullptr, false, entity.GetTransform().GetParent() != nullptr)) {
      pending_command_ = ReparentEntityCommand{
        .target = MakeObserver(&entity),
        .new_parent = nullptr
      };
    }

    ImGui::Separator();

    if (ImGui::MenuItem("Delete")) {
      pending_command_ = DeleteEntityCommand{MakeObserver(&entity)};
    }

    ImGui::EndPopup();
  }

  ImGui::OpenPopupOnItemClick(nullptr, ImGuiPopupFlags_MouseButtonRight);
}


auto EntityHierarchyWindow::DrawEntityDragSource(Entity& entity) const -> void {
  if (ImGui::BeginDragDropSource()) {
    auto const payload = MakeObserver(&entity);
    ImGui::SetDragDropPayload(kEntityDragDropTypeStr.data(), &payload, sizeof payload);

    auto const name = entity.GetName();
    ImGui::Text("%.*s", static_cast<int>(name.size()), name.data());

    ImGui::EndDragDropSource();
  }
}


auto EntityHierarchyWindow::DrawEntityDropTarget(ObserverPtr<Entity> const new_parent) -> void {
  if (ImGui::BeginDragDropTarget()) {
    if (auto const* const payload{ImGui::AcceptDragDropPayload(kEntityDragDropTypeStr.data())}) {
      pending_command_ = ReparentEntityCommand{
        .target = *static_cast<ObserverPtr<Entity> const*>(payload->Data),
        .new_parent = new_parent
      };
    }

    ImGui::EndDragDropTarget();
  }
}


auto EntityHierarchyWindow::DrawPrefabDropTarget() -> void {
  if (ImGui::BeginDragDropTarget()) {
    if (auto const* const payload{ImGui::GetDragDropPayload()};
      payload && payload->IsDataType(ObjectDragDropPayload::kTypeStr.data())) {
      if (auto const* const data{static_cast<ObjectDragDropPayload const*>(payload->Data)}) {
        if (auto const* const prefab{ReflCast<Prefab*>(data->ptr)}) {
          ImGui::AcceptDragDropPayload(ObjectDragDropPayload::kTypeStr.data());

          if (payload->IsDelivery()) {
            pending_command_ = InstantiatePrefabCommand{MakeObserver(prefab)};
          }
        }
      }
    }

    ImGui::EndDragDropTarget();
  }
}


auto EntityHierarchyWindow::DrawRenameInput() -> void {
  ImGui::SameLine();

  if (rename_ctx_->focus_requested) {
    ImGui::SetKeyboardFocusHere();
    rename_ctx_->focus_requested = false;
  }

  ImGui::SetNextItemWidth(-std::numeric_limits<float>::min());

  auto constexpr flags{ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll};
  auto const pressed_enter{ImGui::InputText("##EntityRename", &rename_ctx_->new_name, flags)};

  if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
    pending_rename_action_ = PendingRenameAction::kCancel;
  } else if (pressed_enter || ImGui::IsItemDeactivated()) {
    pending_rename_action_ = PendingRenameAction::kCommit;
  }
}


auto EntityHierarchyWindow::SetSubtreeOpenState(Entity const& entity, bool const open) const -> void {
  // Same ID scope an open TreeNodeEx(&entity) pushes for its children.
  ImGui::PushID(static_cast<void const*>(&entity));

  for (auto const* const child : entity.GetTransform().GetChildren()) {
    auto const child_entity = child->GetEntity();
    ImGui::GetStateStorage()->SetInt(ImGui::GetID(static_cast<void const*>(child_entity.Get())), open ? 1 : 0);
    SetSubtreeOpenState(*child_entity, open);
  }

  ImGui::PopID();
}


auto EntityHierarchyWindow::HandleShortcuts() -> void {
  if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || ImGui::GetIO().WantTextInput) {
    return;
  }

  auto const selected = GetSelectedEntityInActiveWorld();

  if (!selected) {
    return;
  }

  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) {
    pending_command_ = DuplicateEntityCommand{selected};
  } else if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
    pending_command_ = BeginRenameCommand{selected};
  }
}


auto EntityHierarchyWindow::GetSelectedEntityInActiveWorld() const -> ObserverPtr<Entity> {
  auto const selected = ReflCast<Entity>(app_->GetSelectedObject());

  if (!selected) {
    return nullptr;
  }

  auto const entity = selected.Get();
  return entity->GetWorld().Get() == &app_->GetActiveWorld() ? entity : nullptr;
}


auto EntityHierarchyWindow::IsRenaming(Entity const& entity) const -> bool {
  return rename_ctx_ && rename_ctx_->target.Get() == &entity;
}


auto EntityHierarchyWindow::ExecutePendingCommand() -> void {
  if (!pending_command_) {
    return;
  }

  auto const command = std::exchange(pending_command_, std::nullopt);

  std::visit(Overloaded{
    [this](CreateEntityCommand const& cmd) {
      ExecuteCreate(cmd.parent);
    },
    [this](DuplicateEntityCommand const& cmd) {
      ExecuteDuplicate(*cmd.target);
    },
    [this](DeleteEntityCommand const& cmd) {
      ExecuteDelete(*cmd.target);
    },
    [this](ReparentEntityCommand const& cmd) {
      ExecuteReparent(*cmd.target, cmd.new_parent);
    },
    [this](InstantiatePrefabCommand const& cmd) {
      ExecuteInstantiatePrefab(*cmd.prefab);
    },
    [this](BeginRenameCommand const& cmd) {
      BeginRename(*cmd.target);
    },
    [this](SetAllOpenCommand const& cmd) {
      set_all_open_ = cmd.open;
    }
  }, *command);
}


auto EntityHierarchyWindow::ExecutePendingRenameAction() -> void {
  auto const action = std::exchange(pending_rename_action_, std::nullopt);

  if (!action || !rename_ctx_) {
    return;
  }

  if (*action == PendingRenameAction::kCommit) {
    if (auto const new_name = Trim(rename_ctx_->new_name); !new_name.empty()) {
      rename_ctx_->target->SetName(new_name);
    }
  }

  rename_ctx_.reset();
}


auto EntityHierarchyWindow::ExecuteCreate(ObserverPtr<Entity> const parent) const -> void {
  auto entity = std::make_unique<Entity>();
  auto const entity_obs = MakeObserver(entity.get());

  app_->GetActiveWorld().AddEntity(std::move(entity));

  if (parent) {
    entity_obs->GetTransform().SetParent(&parent->GetTransform());
  }

  app_->SetSelectedObject(MakeObjectPtr(entity_obs));
}


auto EntityHierarchyWindow::ExecuteDuplicate(Entity& target) const -> void {
  auto clone = static_unique_ptr_cast<Entity>(target.Clone());
  auto const clone_obs = MakeObserver(clone.get());

  app_->GetActiveWorld().AddEntity(std::move(clone));
  clone_obs->GetTransform().SetParent(target.GetTransform().GetParent());

  app_->SetSelectedObject(MakeObjectPtr(clone_obs));
}


auto EntityHierarchyWindow::ExecuteDelete(Entity const& target) const -> void {
  app_->SetSelectedObject(nullptr);
  app_->GetActiveWorld().RemoveEntity(target);
}


auto EntityHierarchyWindow::ExecuteReparent(Entity& target, ObserverPtr<Entity> const new_parent) const -> void {
  auto* const new_parent_transform = new_parent ? &new_parent->GetTransform() : nullptr;

  if (target.GetTransform().GetParent() == new_parent_transform) {
    return;
  }

  try {
    target.GetTransform().SetParent(new_parent_transform);
  } catch ([[maybe_unused]] std::exception const& e) {
    // SetParent already logged why, e.g. dropping an entity onto its own descendant.
  }
}


auto EntityHierarchyWindow::ExecuteInstantiatePrefab(Prefab const& prefab) const -> void {
  auto entities = prefab.Instantiate();
  app_->GetActiveWorld().AddEntities(entities);
}


auto EntityHierarchyWindow::BeginRename(Entity& target) -> void {
  app_->SetSelectedObject(MakeObjectPtr(MakeObserver(&target)));

  rename_ctx_ = RenameContext{
    .target = MakeObserver(&target),
    .new_name = std::string{target.GetName()}
  };
}
}
