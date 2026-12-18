#include "EntityHierarchyWindow.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <limits>
#include <ranges>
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
  }
  ImGui::End();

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
      pending_command_ = CreateEntityCommand{};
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

    if (filter_state.active && filter_state.just_edited) {
      ImGui::SetNextItemOpen(true);
    }
  }

  if (app_->GetSelectedObject() && app_->GetSelectedObject().Get().Get() == &entity) {
    flags |= ImGuiTreeNodeFlags_Selected;
  }

  auto const name = entity.GetName();
  auto const is_open{
    ImGui::TreeNodeEx(static_cast<void const*>(&entity), flags, "%.*s", static_cast<int>(name.size()), name.data())
  };

  DrawEntityDragSource(entity);
  DrawEntityDropTarget(MakeObserver(&entity));

  if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
    app_->SetSelectedObject(MakeObjectPtr(MakeObserver(&entity)));
  }

  DrawEntityContextMenu(entity);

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

    if (ImGui::MenuItem("Duplicate")) {
      pending_command_ = DuplicateEntityCommand{MakeObserver(&entity)};
    }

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


auto EntityHierarchyWindow::ExecutePendingCommand() -> void {
  if (!pending_command_) {
    return;
  }

  auto const command = std::exchange(pending_command_, std::nullopt);

  std::visit(Overloaded{
    [this](CreateEntityCommand const&) {
      app_->GetActiveWorld().AddEntity(std::make_unique<Entity>());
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
    }
  }, *command);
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
}
