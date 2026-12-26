#pragma once

#include <cassert>
#include <ranges>
#include <utility>

#include <imgui_stdlib.h>

#include "sorcery/reflection.hpp"
#include "sorcery/host/app.hpp"
#include "sorcery/host/object_registry.hpp"


namespace sorcery::mage {
template<std::derived_from<Object> T>
auto ObjectPicker<T>::Draw(ObjectPtr<T>& target_obj, bool const allow_null) noexcept -> bool {
  auto ret{false};

  if (ImGui::BeginPopup(popup_id_.c_str())) {
    if (ImGui::IsWindowAppearing()) {
      ImGui::SetKeyboardFocusHere();
    }

    if (ImGui::InputText(input_text_label_.c_str(), &filter_)) {
      QueryObjects(allow_null);
    }

    for (auto const [idx, obj] : std::views::enumerate(objects_)) {
      auto constexpr fmt{"{}##SelectableObjectPicker{}"};
      ImGui::PushID(static_cast<int>(idx));

      if constexpr (std::derived_from<T, Asset>) {
        if (ImGui::Selectable(std::format(fmt, obj.id.IsValid() ? obj.name : kNullDisplayName,
          popup_id_).c_str())) {
          target_obj = App::Instance().GetAssetManager().Resolve<T>(obj.id);
          ret = true;
        }
      } else {
        if (ImGui::Selectable(std::format(fmt, obj ? obj->GetName() : kNullDisplayName,
          popup_id_).c_str())) {
          target_obj = obj;
          ret = true;
        }
      }

      ImGui::PopID();
    }

    ImGui::EndPopup();
  }

  if (ImGui::Button(button_label_.c_str())) {
    filter_.clear();
    QueryObjects(allow_null);
    ImGui::OpenPopup(popup_id_.c_str());
  }

  ImGui::SameLine();

  auto const label = target_obj ? target_obj->GetName() : kNullDisplayName;
  ImGui::TextUnformatted(label.data(), label.data() + label.size());

  if (ImGui::BeginDragDropTarget()) {
    if (auto const payload{ImGui::AcceptDragDropPayload(ObjectDragDropPayload::kTypeStr.data())}) {
      if (auto const dragDropData{static_cast<ObjectDragDropPayload*>(payload->Data)};
        dragDropData && dragDropData->ptr && rttr::type::get(*dragDropData->ptr).
        is_derived_from(rttr::type::get<T>())) {
        target_obj = MakeObjectPtr(MakeObserver(static_cast<T*>(dragDropData->ptr)));
        ret = true;
      }
    }
    ImGui::EndDragDropTarget();
  }

  return ret;
}


template<std::derived_from<Object> T>
auto ObjectPicker<T>::QueryObjects(bool const insert_null) noexcept -> void {
  objects_.clear();

  if constexpr (std::derived_from<T, Asset>) {
    App::Instance().GetAssetManager().GetInfoForAssetsOfType<T>(objects_);

    std::erase_if(objects_, [this](auto const& asset_info) {
      return !Contains(asset_info.name, filter_);
    });

    std::ranges::sort(objects_, [](auto const& lhs, auto const& rhs) {
      return lhs.name < rhs.name;
    });

    if (insert_null) {
      objects_.insert(std::begin(objects_),
        AssetManager::AssetInfo{AssetId::Invalid(), std::string{}, rttr::type::get<T>()});
    }
  } else {
    App::Instance().GetObjectRegistry().FindObjectsOfType(objects_);

    std::erase_if(objects_, [this](auto const obj) {
      return obj && !Contains(obj->GetName(), filter_);
    });

    std::ranges::sort(objects_, [](auto const lhs, auto const rhs) {
      return !lhs || (rhs && lhs->GetName() < rhs->GetName());
    });

    if (insert_null) {
      objects_.insert(std::begin(objects_), nullptr);
    }
  }
}


template<typename F>
decltype(auto) ImGuiDisabled(bool const disabled, F&& func) {
  ImGui::BeginDisabled(disabled);

  if constexpr (std::is_void_v<std::invoke_result_t<F>>) {
    std::invoke(std::forward<F>(func));
    ImGui::EndDisabled();
  } else {
    decltype(auto) result = std::invoke(std::forward<F>(func));
    ImGui::EndDisabled();
    return result;
  }
}


template<typename T>
auto DrawReflectedProperties(T& obj, bool const allow_edit, bool& changed) -> void {
  DrawReflectedProperties(obj, allow_edit, changed, []([[maybe_unused]] rttr::property const& prop) {
    return true;
  });
}


template<typename T, typename Predicate>
auto DrawReflectedProperties(T& obj, bool const allow_edit, bool& changed, Predicate&& pred) -> void {
  DrawReflectedProperties(rttr::type::get(obj), obj, allow_edit, changed, std::forward<Predicate>(pred));
}


template<typename T, typename Predicate>
auto DrawReflectedProperties(rttr::type const& type, T& obj, bool const allow_edit, bool& changed,
                             Predicate&& pred) -> void {
  for (auto const& prop : type.get_properties()) {
    if (pred(prop)) {
      detail::DrawReflectedProperty(obj, prop, allow_edit, changed);
    }
  }
}
}
