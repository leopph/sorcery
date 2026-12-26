#include "sorcery/scene/environment_component.hpp"

#include <algorithm>

#include <spdlog/spdlog.h>

#include "sorcery/world.hpp"
#include "sorcery/host/rendering/render_world.hpp"


RTTR_REGISTRATION {
  rttr::registration::class_<sorcery::EnvironmentComponent>{"Environment Component"}
    .REFLECT_REGISTER_SCENE_OBJECT_CTOR
    .property("ambientLight", &sorcery::EnvironmentComponent::GetAmbientLightVector,
      &sorcery::EnvironmentComponent::SetAmbientLightVector)
    .property("skyMode", &sorcery::EnvironmentComponent::GetSkyMode, &sorcery::EnvironmentComponent::SetSkyMode)
    .property("skyColor", &sorcery::EnvironmentComponent::GetSkyColor, &sorcery::EnvironmentComponent::SetSkyColor)
    .property("skybox", &sorcery::EnvironmentComponent::GetSkybox, &sorcery::EnvironmentComponent::SetSkyboxRefl)
    .property("skyboxIntensity", &sorcery::EnvironmentComponent::GetSkyboxIntensity,
      &sorcery::EnvironmentComponent::SetSkyboxIntensity)
    .property("fogEnabled", &sorcery::EnvironmentComponent::IsFogEnabled,
      &sorcery::EnvironmentComponent::SetFogEnabled)
    .property("fogColor", &sorcery::EnvironmentComponent::GetFogColor, &sorcery::EnvironmentComponent::SetFogColor)
    .property("fogDensity", &sorcery::EnvironmentComponent::GetFogDensity,
      &sorcery::EnvironmentComponent::SetFogDensity)
    .property("fogBaseHeight", &sorcery::EnvironmentComponent::GetFogBaseHeight,
      &sorcery::EnvironmentComponent::SetFogBaseHeight)
    .property("fogHeightFalloff", &sorcery::EnvironmentComponent::GetFogHeightFalloff,
      &sorcery::EnvironmentComponent::SetFogHeightFalloff);
}


namespace sorcery {
auto EnvironmentComponent::Clone() -> std::unique_ptr<SceneObject> {
  return std::make_unique<EnvironmentComponent>(*this);
}


auto EnvironmentComponent::OnAfterEnteringWorld(World& world) -> void {
  Component::OnAfterEnteringWorld(world);
  world.GetRenderWorld().Register(*this);
}


auto EnvironmentComponent::OnBeforeExitingWorld(World& world) -> void {
  world.GetRenderWorld().Unregister(*this);
  Component::OnBeforeExitingWorld(world);
}


auto EnvironmentComponent::GetAmbientLightVector() const -> Vector3 const& {
  return ambient_light_;
}


auto EnvironmentComponent::SetAmbientLightVector(Vector3 const& vector) -> void {
  ambient_light_ = vector;
}


auto EnvironmentComponent::GetAmbientLight() const -> Color {
  return Color{Vector4{ambient_light_, 1}};
}


auto EnvironmentComponent::SetAmbientLight(Color const& color) -> void {
  ambient_light_ = Vector3{static_cast<Vector4>(color)};
}


auto EnvironmentComponent::GetSkyMode() const -> SkyMode {
  return sky_mode_;
}


auto EnvironmentComponent::SetSkyMode(SkyMode const sky_mode) -> void {
  sky_mode_ = sky_mode;
}


auto EnvironmentComponent::GetSkyColor() const -> Vector3 const& {
  return sky_color_;
}


auto EnvironmentComponent::SetSkyColor(Vector3 const& sky_color) -> void {
  sky_color_ = sky_color;
}


auto EnvironmentComponent::GetSkybox() const -> AssetRef<Cubemap> {
  return skybox_;
}


auto EnvironmentComponent::SetSkybox(AssetRef<Cubemap> const& skybox) -> void {
  skybox_ = skybox;
}


auto EnvironmentComponent::GetSkyboxIntensity() const -> float {
  return skybox_intensity_;
}


auto EnvironmentComponent::SetSkyboxIntensity(float const intensity) -> void {
  if (intensity < 0) {
    spdlog::warn("Ignoring negative skybox intensity.");
    return;
  }

  skybox_intensity_ = intensity;
}


auto EnvironmentComponent::IsFogEnabled() const -> bool {
  return fog_enabled_;
}


auto EnvironmentComponent::SetFogEnabled(bool const enabled) -> void {
  fog_enabled_ = enabled;
}


auto EnvironmentComponent::GetFogColor() const -> Vector3 const& {
  return fog_color_;
}


auto EnvironmentComponent::SetFogColor(Vector3 const& color) -> void {
  if (color[0] < 0 || color[1] < 0 || color[2] < 0) {
    spdlog::warn("Ignoring negative fog color.");
    return;
  }

  fog_color_ = color;
}


auto EnvironmentComponent::GetFogDensity() const -> float {
  return fog_density_;
}


auto EnvironmentComponent::SetFogDensity(float const density) -> void {
  if (density < 0) {
    spdlog::warn("Ignoring negative fog density.");
    return;
  }

  fog_density_ = density;
}


auto EnvironmentComponent::GetFogBaseHeight() const -> float {
  return fog_base_height_;
}


auto EnvironmentComponent::SetFogBaseHeight(float const height) -> void {
  fog_base_height_ = height;
}


auto EnvironmentComponent::GetFogHeightFalloff() const -> float {
  return fog_height_falloff_;
}


auto EnvironmentComponent::SetFogHeightFalloff(float const falloff) -> void {
  fog_height_falloff_ = std::max(falloff, kMinFogHeightFalloff);
}


// Reflection requires matching getter and setter types
// ReSharper disable once CppPassValueParameterByConstReference
auto EnvironmentComponent::SetSkyboxRefl(AssetRef<Cubemap> skybox) noexcept -> void {
  SetSkybox(skybox);
}
}
