#pragma once

#include <sorcery/asset_ref.hpp>
#include <sorcery/Color.hpp>
#include <sorcery/Math.hpp>
#include <sorcery/sky_mode.hpp>
#include <sorcery/assets/Cubemap.hpp>
#include <sorcery/scene/Component.hpp>


namespace sorcery {
class EnvironmentComponent : public Component {
public:
  [[nodiscard]] SORCERYAPI
  auto Clone() -> std::unique_ptr<SceneObject> override;
  SORCERYAPI
  auto OnAfterEnteringWorld(World& world) -> void override;
  SORCERYAPI
  auto OnBeforeExitingWorld(World& world) -> void override;

  [[nodiscard]] SORCERYAPI
  auto GetAmbientLightVector() const -> Vector3 const&;
  SORCERYAPI
  auto SetAmbientLightVector(Vector3 const& vector) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetAmbientLight() const -> Color;
  SORCERYAPI
  auto SetAmbientLight(Color const& color) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetSkyMode() const -> SkyMode;
  SORCERYAPI
  auto SetSkyMode(SkyMode sky_mode) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetSkyColor() const -> Vector3 const&;
  SORCERYAPI
  auto SetSkyColor(Vector3 const& sky_color) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetSkybox() const -> AssetRef<Cubemap>;
  SORCERYAPI
  auto SetSkybox(AssetRef<Cubemap> const& skybox) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetSkyboxIntensity() const -> float;
  SORCERYAPI
  auto SetSkyboxIntensity(float intensity) -> void;

  [[nodiscard]] SORCERYAPI
  auto IsFogEnabled() const -> bool;
  SORCERYAPI
  auto SetFogEnabled(bool enabled) -> void;

  [[nodiscard]] SORCERYAPI
  auto GetFogColor() const -> Vector3 const&;
  SORCERYAPI
  auto SetFogColor(Vector3 const& color) -> void;

  // Extinction per meter at and below the base height.
  [[nodiscard]] SORCERYAPI
  auto GetFogDensity() const -> float;
  SORCERYAPI
  auto SetFogDensity(float density) -> void;

  // World space height above which the fog starts thinning out.
  [[nodiscard]] SORCERYAPI
  auto GetFogBaseHeight() const -> float;
  SORCERYAPI
  auto SetFogBaseHeight(float height) -> void;

  // How quickly the fog thins out above the base height. Clamped to kMinFogHeightFalloff.
  [[nodiscard]] SORCERYAPI
  auto GetFogHeightFalloff() const -> float;
  SORCERYAPI
  auto SetFogHeightFalloff(float falloff) -> void;

  static constexpr float kMinFogHeightFalloff{0.001f};

private:
  auto SetSkyboxRefl(AssetRef<Cubemap> skybox) noexcept -> void;

  Vector3 ambient_light_{20.0f / 255.0f};

  AssetRef<Cubemap> skybox_{nullptr};
  SkyMode sky_mode_{SkyMode::kColor};
  Vector3 sky_color_{0.F, 36.F / 255.F, 1.F};
  float skybox_intensity_{1.0f};

  bool fog_enabled_{false};
  Vector3 fog_color_{0.01f, 0.012f, 0.015f};
  float fog_density_{0.04f};
  float fog_base_height_{0.0f};
  float fog_height_falloff_{0.15f};

  RTTR_ENABLE(Component)
  RTTR_REGISTRATION_FRIEND
};
}
