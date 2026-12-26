#include "gui_helpers.hpp"

#include <imgui_internal.h>

#include "sorcery/scene/Entity.hpp"


namespace ImGui {
auto Spinner(char const* label, float const radius, int const thickness, ImU32 const& color) -> bool {
  auto window = GetCurrentWindow();
  if (window->SkipItems) {
    return false;
  }

  auto const& g{*GImGui};
  auto const& style = g.Style;
  auto const id{window->GetID(label)};

  auto const pos{window->DC.CursorPos};
  ImVec2 const size{(radius) * 2, (radius + style.FramePadding.y) * 2};

  ImRect const bb{pos, ImVec2(pos.x + size.x, pos.y + size.y)};
  ItemSize(bb, style.FramePadding.y);
  if (!ItemAdd(bb, id)) {
    return false;
  }

  // Render
  window->DrawList->PathClear();

  auto constexpr num_segments{30};
  auto const start{std::abs(ImSin(static_cast<float>(g.Time) * 1.8f) * (num_segments - 5))};

  auto const a_min = IM_PI * 2.0f * static_cast<float>(start) / static_cast<float>(num_segments);
  auto constexpr a_max = IM_PI * 2.0f * (static_cast<float>(num_segments) - 3) / static_cast<float>(num_segments);

  auto const centre = ImVec2(pos.x + radius, pos.y + radius + style.FramePadding.y);

  for (auto i = 0; i < num_segments; i++) {
    auto const a = a_min + static_cast<float>(i) / static_cast<float>(num_segments) * (a_max - a_min);
    window->DrawList->PathLineTo(ImVec2{
      centre.x + ImCos(a + static_cast<float>(g.Time) * 8) * radius,
      centre.y + ImSin(a + static_cast<float>(g.Time) * 8) * radius
    });
  }

  window->DrawList->PathStroke(color, false, static_cast<float>(thickness));
  return true;
}
}


namespace sorcery::mage {
namespace detail {
auto ObjectPickerBase::GetNextInstanceId() noexcept -> int {
  return sNextInstanceId++;
}


int ObjectPickerBase::sNextInstanceId{0};


auto DrawReflectedProperty(rttr::instance const& obj, rttr::property const prop, bool const allow_edit,
                           bool& changed) -> void {
  if (auto const hidden = prop.get_metadata(reflection::kHideInInspector);
    hidden.is_valid() && hidden.is_type<bool>() && hidden.get_value<bool>()) {
    return;
  }

  auto const in_table = ImGui::TableGetColumnCount() >= 2;
  auto const prop_name = prop.get_name().to_string();

  if (in_table) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(prop_name.c_str());
    ImGui::TableSetColumnIndex(1);
  }

  ImGui::PushID(prop_name.c_str());
  auto const* const label = in_table ? "##value" : prop_name.c_str();

  auto const prop_type = prop.get_type();

  auto type_supported = false;

  // T*, ObserverPtr<T>, etc.
  if (prop_type.is_pointer() || (prop_type.is_wrapper() && prop_type.get_wrapped_type().is_pointer())) {
    // std::remove_pointer<T>
    auto const ptr_type = prop_type.is_pointer() ? prop_type : prop_type.get_wrapped_type();

    if (ptr_type == rttr::type::get<Entity*>()) {
      type_supported = true;

      static ObjectPicker<Entity> picker;

      auto const value = prop.get_value(obj);
      auto const ptr_value = prop_type.is_wrapper() ? value.extract_wrapped_value() : value;
      auto entity = MakeObjectPtr(MakeObserver(ptr_value.get_value<Entity*>()));

      if (ImGuiDisabled(!allow_edit, [&] { return picker.Draw(entity); })) {
        auto new_value = rttr::variant{entity.Get().Get()};
        [[maybe_unused]] auto const converted = new_value.convert(prop_type);
        assert(converted);
        [[maybe_unused]] auto const success = prop.set_value(obj, new_value);
        assert(success);
        changed = true;
      }
    }
  } else if (prop.get_type().is_arithmetic()) {
    // If arithmetic
    type_supported = true;

    auto prop_value = prop.get_value(obj);
    assert(prop_value.is_valid());

    // If bool

    if (prop_value.is_type<bool>()) {
      if (auto bool_val = prop_value.get_value<bool>(); ImGuiDisabled(!allow_edit, [&] {
        return ImGui::Checkbox(label, &bool_val);
      })) {
        [[maybe_unused]] auto const success = prop.set_value(obj, bool_val);
        assert(success);
        changed = true;
      }
    } else {
      // This applies to all controls except the bool checkbox
      ImGui::SetNextItemWidth(-FLT_MIN);

      // If float

      if (prop_value.is_type<float>()) {
        if (auto float_val = prop_value.get_value<float>(); ImGuiDisabled(!allow_edit, [&] {
          return ImGui::DragFloat(label, &float_val);
        })) {
          [[maybe_unused]] auto const success = prop.set_value(obj, float_val);
          assert(success);
          changed = true;
        }
      } else {
        // If other arithmetic

        auto success = false;
        auto prop_value_str = prop_value.to_string(&success);
        assert(success);

        if (ImGuiDisabled(!allow_edit, [&] {
          return ImGui::InputText(label, &prop_value_str);
        })) {
          if (rttr::variant new_val{prop_value_str}; new_val.convert(prop.get_type())) {
            success = prop.set_value(obj, new_val);
            assert(success);
            changed = true;
          }
        }
      }
    }
  } else if (prop_type.is_enumeration()) {
    // If enum
    type_supported = true;

    ImGui::SetNextItemWidth(-FLT_MIN);

    auto const enumeration = prop.get_enumeration();
    assert(enumeration.is_valid());

    auto const prop_val = prop.get_value(obj);
    assert(prop_val.is_valid());

    if (ImGuiDisabled(!allow_edit, [&] {
      return ImGui::BeginCombo(label, enumeration.value_to_name(prop_val).data());
    })) {
      for (auto const& name : enumeration.get_names()) {
        if (auto const value_of_name = enumeration.name_to_value(name); ImGui::Selectable(name.data(),
          prop_val == value_of_name)) {
          [[maybe_unused]] auto const success = prop.set_value(obj, value_of_name);
          assert(success);
          changed = true;
        }
      }

      ImGui::EndCombo();
    }
  }

  if (!type_supported) {
    ImGui::TextDisabled("Unsupported type");
  }

  ImGui::PopID();
}
}


auto DrawSpinner(char const* const label, float const radius, int const thickness, ImU32 const& color) -> bool {
  return ImGui::Spinner(label, radius, thickness, color);
}
}
