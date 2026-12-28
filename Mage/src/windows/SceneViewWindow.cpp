#include "SceneViewWindow.hpp"

#include "../editor_app.hpp"
#include "../StandaloneCamera.hpp"
#include "sorcery/timing.hpp"
#include "sorcery/world.hpp"
#include "sorcery/assets/prefab.hpp"
#include "sorcery/host/platform.hpp"
#include "sorcery/host/window.hpp"
#include "sorcery/host/rendering/render_world.hpp"
#include "sorcery/scene/Entity.hpp"


namespace sorcery::mage {
SceneViewWindow::SceneViewWindow(ImGuiTextureReferences& tex_refs) :
  tex_refs_{&tex_refs} {}


auto SceneViewWindow::Draw(EditorApp& context) -> void {
  ImGui::SetNextWindowSizeConstraints(ImVec2{480, 270}, ImVec2{
    std::numeric_limits<float>::max(), std::numeric_limits<float>::max()
  });
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

  auto const is_visible{ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_MenuBar)};

  if (is_visible) {
    ImGui::PopStyleVar();

    auto openCamSettings{false};

    if (ImGui::BeginMenuBar()) {
      ImGui::SetNextItemWidth(100);

      if (ImGui::BeginCombo("##GizmoOpCombo", gizmo_op_options_[gizmo_op_idx_].label)) {
        for (auto i{0}; i < std::ssize(gizmo_op_options_); i++) {
          if (ImGui::Selectable(gizmo_op_options_[i].label, gizmo_op_idx_ == i)) {
            gizmo_op_idx_ = i;
          }
        }
        ImGui::EndCombo();
      }

      ImGui::SetNextItemWidth(100);

      if (ImGui::BeginCombo("##GizmoModeCombo", gizmo_mode_options_[gizmo_mode_idx_].label)) {
        for (auto i{0}; i < std::ssize(gizmo_mode_options_); i++) {
          if (ImGui::Selectable(gizmo_mode_options_[i].label, gizmo_mode_idx_ == i)) {
            gizmo_mode_idx_ = i;
          }
        }
        ImGui::EndCombo();
      }

      if (ImGui::Button("Camera")) {
        openCamSettings = true;
      }

      ImGui::EndMenuBar();
    }

    auto constexpr camSettingsPopupid{"camSettings"};

    if (openCamSettings) {
      ImGui::OpenPopup(camSettingsPopupid);
    }

    if (ImGui::BeginPopup(camSettingsPopupid)) {
      auto constexpr clipPlaneMin{0.01f};
      auto constexpr clipPlaneMax{10'000.0f};
      auto constexpr clipPlaneSliderSpeed{0.01f};
      auto constexpr clipPlaneSliderFormat{"%.2f"};
      auto constexpr clipPlaneSliderFlags{ImGuiSliderFlags_AlwaysClamp};

      if (auto nearPlane{cam_.GetNearClipPlane()}; ImGui::DragFloat("Near Clip Plane", &nearPlane, clipPlaneSliderSpeed,
        clipPlaneMin, clipPlaneMax, clipPlaneSliderFormat, clipPlaneSliderFlags)) {
        cam_.SetNearClipPlane(nearPlane);
        cam_.SetFarClipPlane(std::max(nearPlane, cam_.GetFarClipPlane()));
      }

      if (auto farPlane{cam_.GetFarClipPlane()}; ImGui::DragFloat("Far Clip Plane", &farPlane, clipPlaneSliderSpeed,
        clipPlaneMin, clipPlaneMax, clipPlaneSliderFormat, clipPlaneSliderFlags)) {
        cam_.SetFarClipPlane(farPlane);
        cam_.SetNearClipPlane(std::min(farPlane, cam_.GetNearClipPlane()));
      }

      ImGui::DragFloat("Speed", &cam_.speed, 0.1f, 0.1f, 10.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);

      if (auto fov{cam_.GetVerticalPerspectiveFov()}; ImGui::SliderFloat("FOV", &fov, 5, 120, "%.0f",
        ImGuiSliderFlags_AlwaysClamp)) {
        cam_.SetVerticalPerspectiveFov(fov);
      }

      ImGui::EndPopup();
    }

    auto const contentRegionSize{ImGui::GetContentRegionAvail()};

    if (!rt_ || rt_->GetDesc().width != static_cast<UINT>(contentRegionSize.x) ||
        rt_->GetDesc().height != static_cast<UINT>(contentRegionSize.y)) {
      rt_ = rendering::RenderTarget::New(App::Instance().GetGraphicsDevice(),
        rendering::RenderTarget::Desc{
          static_cast<UINT>(contentRegionSize.x), static_cast<UINT>(contentRegionSize.y), DXGI_FORMAT_R8G8B8A8_UNORM,
          std::nullopt, 1, L"Scene View RT"
        });
    }

    auto const wasCamMoving{cam_moving_};
    cam_moving_ = wasCamMoving
                    ? ImGui::IsMouseDown(ImGuiMouseButton_Right)
                    : ImGui::IsWindowHovered() && ImGui::IsMouseDown(ImGuiMouseButton_Right);

    if (!wasCamMoving && cam_moving_) {
      App::Instance().GetWindow().SetCursorLock(GetCursorPosition());
      App::Instance().GetWindow().SetCursorHiding(true);
      ImGuizmo::Enable(false);
    } else if (wasCamMoving && !cam_moving_) {
      App::Instance().GetWindow().SetCursorLock(std::nullopt);
      App::Instance().GetWindow().SetCursorHiding(false);
      ImGuizmo::Enable(true);
    }

    if (cam_moving_) {
      ImGui::SetWindowFocus();

      Vector3 posDelta{0, 0, 0};
      if (GetKey(Key::W) || GetKey(Key::UpArrow)) {
        posDelta += Vector3::Forward();
      }
      if (GetKey(Key::A) || GetKey(Key::LeftArrow)) {
        posDelta += Vector3::Left();
      }
      if (GetKey(Key::D) || GetKey(Key::RightArrow)) {
        posDelta += Vector3::Right();
      }
      if (GetKey(Key::S) || GetKey(Key::DownArrow)) {
        posDelta += Vector3::Backward();
      }

      Normalize(posDelta);

      if (GetKey(Key::Shift)) {
        posDelta *= 2;
      }

      cam_.position += cam_.orientation.Rotate(posDelta) * cam_.speed * timing::GetFrameTime();

      auto const [mouseX, mouseY]{GetMouseDelta()};
      auto constexpr sens{0.05f};

      cam_.orientation = Quaternion{Vector3::Up(), static_cast<f32>(mouseX) * sens} * cam_.orientation;
      cam_.orientation *= Quaternion{Vector3::Right(), static_cast<f32>(mouseY) * sens};
    }

    if (auto const selectedObject{context.GetSelectedObject()}) {
      selectedObject->OnDrawGizmosSelected();
    }

    ImGui::Image(tex_refs_->Reference(rt_), contentRegionSize);

    if (ImGui::BeginDragDropTarget()) {
      if (auto const* const payload{ImGui::GetDragDropPayload()};
        payload && payload->IsDataType(ObjectDragDropPayload::kTypeStr.data())) {
        if (auto const* const data{static_cast<ObjectDragDropPayload const*>(payload->Data)}) {
          if (auto const* const prefab{ReflCast<Prefab*>(data->ptr)}) {
            ImGui::AcceptDragDropPayload(ObjectDragDropPayload::kTypeStr.data());
            if (payload->IsDelivery()) {
              auto prefab_entities = prefab->Instantiate();
              context.GetActiveWorld().AddEntities(prefab_entities);
            }
          }
        }
      }
      ImGui::EndDragDropTarget();
    }

    auto const aspect{ImGui::GetWindowWidth() / ImGui::GetWindowHeight()};
    auto const camViewMtx{cam_.CalculateViewMatrix()};
    auto const camProjMtx{cam_.CalculateProjectionMatrix(aspect)};

    ImGuizmo::SetRect(ImGui::GetWindowPos().x, ImGui::GetWindowPos().y, ImGui::GetWindowWidth(),
      ImGui::GetWindowHeight());
    ImGuizmo::AllowAxisFlip(false);
    ImGuizmo::SetDrawlist();

    if (ImGui::IsWindowFocused() && GetKeyDown(Key::G)) {
      show_grid_ = !show_grid_;
    }

    if (show_grid_) {
      ImGuizmo::DrawGrid(camViewMtx.GetData(), camProjMtx.GetData(), Matrix4::Identity().GetData(),
        cam_.GetFarClipPlane());
    }

    if (focus_target_) {
      focus_target_->t += timing::GetFrameTime() * 5.0f;
      focus_target_->t = std::min(focus_target_->t, 1.0f);
      cam_.position = Lerp(focus_target_->source, focus_target_->target, focus_target_->t);

      if (focus_target_->t >= 1.0f) {
        focus_target_.reset();
      }
    }

    if (!context.GetImGuiIo().WantTextInput && !cam_moving_) {
      if (GetKeyDown(Key::Q)) {
        gizmo_op_idx_ = 0;
      }
      if (GetKeyDown(Key::W)) {
        gizmo_op_idx_ = 1;
      }
      if (GetKeyDown(Key::E)) {
        gizmo_op_idx_ = 2;
      }
      if (GetKeyDown(Key::R)) {
        gizmo_mode_idx_ = 1 - gizmo_mode_idx_;
      }
    }

    if (auto const selected_entity_ptr{ReflCast<Entity>(context.GetSelectedObject())}; selected_entity_ptr) {
      auto const selected_entity{selected_entity_ptr.Get()};

      if (!context.GetImGuiIo().WantTextInput && !cam_moving_ && GetKeyDown(Key::F)) {
        focus_target_.emplace(cam_.GetPosition(),
          selected_entity->GetTransform().GetWorldPosition() - cam_.GetForwardAxis() * 2, 0.0f);
      }

      auto const gizmo_op = gizmo_op_options_[gizmo_op_idx_].op;
      auto& transform = selected_entity->GetTransform();

      if (auto model_mtx = transform.GetLocalToWorldMatrix();
        Manipulate(camViewMtx.GetData(), camProjMtx.GetData(), gizmo_op, gizmo_mode_options_[gizmo_mode_idx_].mode,
          model_mtx.GetData())) {
        Vector3 pos, euler, scale;
        ImGuizmo::DecomposeMatrixToComponents(model_mtx.GetData(), pos.GetData(), euler.GetData(), scale.GetData());

        switch (gizmo_op) {
          case ImGuizmo::TRANSLATE: {
            transform.SetWorldPosition(pos);
            break;
          }
          case ImGuizmo::ROTATE: {
            transform.SetWorldRotation(Quaternion::FromEulerAngles(euler));
            break;
          }
          case ImGuizmo::SCALE: {
            transform.SetWorldScale(scale);
            break;
          }
          default:
            break;
        }
      }
    }
  } else {
    ImGui::PopStyleVar();
  }

  was_visible_ = is_visible;

  ImGui::End();
}


auto SceneViewWindow::AddViews(rendering::ViewList& views) const -> void {
  if (was_visible_ && rt_) {
    views.emplace_back(MakeObserver(&cam_), rt_, NormalizedViewport{0, 0, 1, 1}, view_history_);
  }
}


auto SceneViewWindow::GetCamera() noexcept -> StandaloneCamera& {
  return cam_;
}


auto SceneViewWindow::GetCamera() const noexcept -> StandaloneCamera const& {
  return cam_;
}


auto SceneViewWindow::IsShowingGrid() const noexcept -> bool {
  return show_grid_;
}


auto SceneViewWindow::ShowGrid(bool const show) noexcept -> void {
  show_grid_ = show;
}
}
