#include "environment_component_editor_drawer.hpp"

#include <limits>

#include <imgui.h>

#include "editor_drawer_registry.hpp"
#include "../gui_helpers.hpp"


namespace sorcery::mage {
auto EnvironmentComponentEditorDrawer::Draw(
  EditorDrawerContext const& ctx,
  EnvironmentComponent& obj,
  bool const allow_edit,
  bool& changed
) -> void {
  ctx.registry->DrawAs<Component>(obj, allow_edit, changed);

  ImGui::TextUnformatted("Ambient Light");
  ImGui::TableNextColumn();

  if (auto color = obj.GetAmbientLightVector(); ImGuiDisabled(!allow_edit, [&] {
    return ImGui::ColorEdit3("Ambient Light", color.GetData());
  })) {
    obj.SetAmbientLightVector(color);
  }

  ImGui::TableNextColumn();
  ImGui::TextUnformatted("Sky Mode");
  ImGui::TableNextColumn();

  constexpr char const* sky_modes[]{"Color", "Skybox"};
  auto sky_mode_selection = obj.GetSkyMode() == SkyMode::kColor ? 0 : 1;

  if (ImGuiDisabled(!allow_edit, [&] {
    return ImGui::Combo("##SkyModeCombo", &sky_mode_selection, sky_modes, 2);
  })) {
    obj.SetSkyMode(sky_mode_selection == 0 ? SkyMode::kColor : SkyMode::kSkybox);
  }

  ImGui::TableNextColumn();

  if (obj.GetSkyMode() == SkyMode::kColor) {
    ImGui::TextUnformatted("Color");
    ImGui::TableNextColumn();
    if (auto sky_color = obj.GetSkyColor(); ImGuiDisabled(!allow_edit, [&] {
      return ImGui::ColorEdit3("##skyColor", sky_color.GetData());
    })) {
      obj.SetSkyColor(sky_color);
    }
  } else if (obj.GetSkyMode() == SkyMode::kSkybox) {
    ImGui::TextUnformatted("Skybox");
    ImGui::TableNextColumn();
    static ObjectPicker<Cubemap> skybox_picker;
    if (auto skybox = obj.GetSkybox().Get(); ImGuiDisabled(!allow_edit, [&] {
      return skybox_picker.Draw(skybox);
    })) {
      obj.SetSkybox(MakeAssetRef(skybox.Get()));
    }

    ImGui::TableNextColumn();
    ImGui::TextUnformatted("Skybox Intensity");
    ImGui::TableNextColumn();

    if (auto intensity = obj.GetSkyboxIntensity(); ImGuiDisabled(!allow_edit, [&] {
      return ImGui::SliderFloat("##skyboxIntensity", &intensity, 0, 10);
    })) {
      obj.SetSkyboxIntensity(intensity);
    }
  } else {
    ImGui::TextColored(ImVec4{1, 1, 0, 1}, "%s", "Unknown sky mode.");
  }

  ImGui::TableNextColumn();
  ImGui::TextUnformatted("Fog");
  ImGui::TableNextColumn();

  if (auto fog_enabled = obj.IsFogEnabled(); ImGuiDisabled(!allow_edit, [&] {
    return ImGui::Checkbox("##fogEnabled", &fog_enabled);
  })) {
    obj.SetFogEnabled(fog_enabled);
  }

  if (obj.IsFogEnabled()) {
    ImGui::TableNextColumn();
    ImGui::TextUnformatted("Fog Color");
    ImGui::TableNextColumn();

    // Useful night fog colors are around 0.01, too dark to pick in 0-255 steps
    if (auto fog_color = obj.GetFogColor(); ImGuiDisabled(!allow_edit, [&] {
      return ImGui::ColorEdit3("##fogColor", fog_color.GetData(), ImGuiColorEditFlags_Float);
    })) {
      obj.SetFogColor(fog_color);
    }

    ImGui::TableNextColumn();
    ImGui::TextUnformatted("Fog Density");
    ImGui::TableNextColumn();

    if (auto fog_density = obj.GetFogDensity(); ImGuiDisabled(!allow_edit, [&] {
      return ImGui::DragFloat("##fogDensity", &fog_density, 0.001f, 0.0f, std::numeric_limits<float>::max(), "%.3f",
        ImGuiSliderFlags_AlwaysClamp);
    })) {
      obj.SetFogDensity(fog_density);
    }

    ImGui::TableNextColumn();
    ImGui::TextUnformatted("Fog Base Height");
    ImGui::TableNextColumn();

    if (auto fog_base_height = obj.GetFogBaseHeight(); ImGuiDisabled(!allow_edit, [&] {
      return ImGui::DragFloat("##fogBaseHeight", &fog_base_height, 0.1f);
    })) {
      obj.SetFogBaseHeight(fog_base_height);
    }

    ImGui::TableNextColumn();
    ImGui::TextUnformatted("Fog Height Falloff");
    ImGui::TableNextColumn();

    if (auto fog_height_falloff = obj.GetFogHeightFalloff(); ImGuiDisabled(!allow_edit, [&] {
      return ImGui::DragFloat("##fogHeightFalloff", &fog_height_falloff, 0.005f,
        EnvironmentComponent::kMinFogHeightFalloff, std::numeric_limits<float>::max(), "%.3f",
        ImGuiSliderFlags_AlwaysClamp);
    })) {
      obj.SetFogHeightFalloff(fog_height_falloff);
    }
  }
}
}
