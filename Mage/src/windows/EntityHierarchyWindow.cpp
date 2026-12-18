#include "EntityHierarchyWindow.hpp"

#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "../editor_app.hpp"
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

  auto& world = app_->GetActiveWorld();

  if (ImGui::Begin("Entities", nullptr, ImGuiWindowFlags_NoCollapse)) {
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

    if (ImGui::BeginChild("EntityHierarchyContent", ImVec2{0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
      auto const contextId{"EntityHierarchyContextId"};

      if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        ImGui::OpenPopup(contextId);
      }

      if (ImGui::BeginPopup(contextId)) {
        if (ImGui::MenuItem("Create New Entity")) {
          world.AddEntity(std::make_unique<Entity>());
        }

        ImGui::EndPopup();
      }

      auto constexpr baseFlags{ImGuiTreeNodeFlags_OpenOnArrow};
      auto constexpr entityPayloadType{"ENTITY"};

      if (ImGui::BeginDragDropTarget()) {
        if (auto const payload{ImGui::AcceptDragDropPayload(entityPayloadType)}) {
          static_cast<Entity*>(payload->Data)->GetTransform().SetParent(nullptr);
          ImGui::EndDragDropTarget();
        }
      }

      auto const filtering = filter_.IsActive();

      std::unordered_set<ObserverPtr<Entity>> visible_entities;

      if (filtering) {
        for (auto const& entity : world.GetEntities()) {
          auto const name = entity->GetName();

          if (!filter_.PassFilter(name.data(), name.data() + name.size())) {
            continue;
          }

          for (auto e = MakeObserver(entity.get()); e && visible_entities.emplace(e).second;) {
            auto const* const parent = e->GetTransform().GetParent();
            e = parent ? parent->GetEntity() : nullptr;
          }
        }
      }

      auto const display_order = [this, filtering, &visible_entities](auto&& entities) {
        auto shown = entities | std::views::filter([filtering, &visible_entities](auto const entity) {
          return !filtering || visible_entities.contains(entity);
        }) | std::ranges::to<std::vector<ObserverPtr<Entity>>>();

        if (sort_mode_ != SortMode::kCreationOrder) {
          std::ranges::stable_sort(shown, [this](auto const lhs, auto const rhs) {
            return PrecedesInDisplay(*lhs, *rhs);
          });
        }

        return shown;
      };

      auto const display_entity_recursive = [this, &world, filter_edited, filtering, &display_order]
      (this auto const& self, Entity& entity) -> void {
        auto const children = display_order(
          entity.GetTransform().GetChildren() |
          std::views::transform([](auto const* const child) {
            return child->GetEntity();
          }));

        ImGuiTreeNodeFlags nodeFlags{baseFlags};

        if (children.empty()) {
          nodeFlags |= ImGuiTreeNodeFlags_Leaf;
        } else {
          nodeFlags |= ImGuiTreeNodeFlags_DefaultOpen;

          if (filtering && filter_edited) {
            ImGui::SetNextItemOpen(true);
          }
        }

        if (app_->GetSelectedObject() && app_->GetSelectedObject().Get().Get() == &entity) {
          nodeFlags |= ImGuiTreeNodeFlags_Selected;
        }

        auto const name = entity.GetName();
        auto const nodeOpen{
          ImGui::TreeNodeEx(static_cast<void const*>(&entity), nodeFlags, "%.*s", static_cast<int>(name.size()),
            name.data())
        };

        if (ImGui::BeginDragDropSource()) {
          ImGui::SetDragDropPayload(entityPayloadType, &entity, sizeof entity);
          ImGui::Text("%.*s", static_cast<int>(name.size()), name.data());
          ImGui::EndDragDropSource();
        }

        if (ImGui::BeginDragDropTarget()) {
          if (auto const payload{ImGui::AcceptDragDropPayload(entityPayloadType)}) {
            static_cast<Entity*>(payload->Data)->GetTransform().SetParent(&entity.GetTransform());
          }
          ImGui::EndDragDropTarget();
        }

        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
          app_->SetSelectedObject(MakeObjectPtr(MakeObserver(&entity)));
        }

        auto deleted{false};

        if (ImGui::BeginPopupContextItem()) {
          app_->SetSelectedObject(MakeObjectPtr(MakeObserver(&entity)));

          if (ImGui::MenuItem("Duplicate")) {
            auto clone = static_unique_ptr_cast<Entity>(entity.Clone());
            auto const obs = MakeObserver(clone.get());

            world.AddEntity(std::move(clone));
            obs->GetTransform().SetParent(entity.GetTransform().GetParent());

            app_->SetSelectedObject(MakeObjectPtr(obs));

            ImGui::CloseCurrentPopup();
          }

          if (ImGui::MenuItem("Delete")) {
            app_->SetSelectedObject(nullptr);
            world.RemoveEntity(entity);
            deleted = true;
            ImGui::CloseCurrentPopup();
          }
          ImGui::EndPopup();
        }

        ImGui::OpenPopupOnItemClick(nullptr, ImGuiPopupFlags_MouseButtonRight);

        if (nodeOpen) {
          if (!deleted) {
            for (auto const child : children) {
              self(*child);
            }
          }
          ImGui::TreePop();
        }
      };

      auto const roots = display_order(
        world.GetEntities() |
        std::views::filter([](auto const& entity) {
          return !entity->GetTransform().GetParent();
        }) |
        std::views::transform([](auto const& entity) {
          return MakeObserver(entity.get());
        }));

      for (auto const root : roots) {
        display_entity_recursive(*root);
      }
    }
    ImGui::EndChild();

    if (ImGui::BeginDragDropTarget()) {
      if (auto const* const payload{ImGui::GetDragDropPayload()};
        payload && payload->IsDataType(ObjectDragDropPayload::kTypeStr.data())) {
        if (auto const* const data{static_cast<ObjectDragDropPayload const*>(payload->Data)}) {
          if (auto const* const prefab{ReflCast<Prefab*>(data->ptr)}) {
            ImGui::AcceptDragDropPayload(ObjectDragDropPayload::kTypeStr.data());
            if (payload->IsDelivery()) {
              auto prefab_entities = prefab->Instantiate();
              world.AddEntities(prefab_entities);
            }
          }
        }
      }
      ImGui::EndDragDropTarget();
    }
  }
  ImGui::End();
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
}
