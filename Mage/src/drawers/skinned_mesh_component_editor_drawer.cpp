#include "skinned_mesh_component_editor_drawer.hpp"

#include <imgui.h>

#include "editor_drawer_registry.hpp"
#include "../gui_helpers.hpp"


namespace sorcery::mage {
auto SkinnedMeshComponentEditorDrawer::Draw(
  EditorDrawerContext const& ctx,
  SkinnedMeshComponent& obj,
  bool const allow_edit,
  bool& changed
) -> void {
  ctx.registry->DrawAs<MeshComponentBase>(obj, allow_edit, changed);
}
}
