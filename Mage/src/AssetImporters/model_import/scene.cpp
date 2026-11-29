#include "scene.hpp"

#include <cstdint>
#include <format>
#include <ranges>
#include <span>
#include <stack>
#include <string_view>
#include <unordered_map>

#include <assimp/DefaultLogger.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <spdlog/spdlog.h>

#include "types.hpp"
#include "sorcery/char_encoding_helpers.hpp"


namespace sorcery::mage::model_import {
auto Convert(aiVector3D const& ai_vec) noexcept -> Vector3 {
  return Vector3{ai_vec.x, ai_vec.y, ai_vec.z};
}


auto Convert(aiQuaternion const& ai_quat) noexcept -> Quaternion {
  return Quaternion{ai_quat.w, ai_quat.x, ai_quat.y, ai_quat.z};
}


auto Convert(aiMatrix4x4 const& ai_mat) noexcept -> Matrix4 {
  return Matrix4{
    ai_mat.a1, ai_mat.a2, ai_mat.a3, ai_mat.a4,
    ai_mat.b1, ai_mat.b2, ai_mat.b3, ai_mat.b4,
    ai_mat.c1, ai_mat.c2, ai_mat.c3, ai_mat.c4,
    ai_mat.d1, ai_mat.d2, ai_mat.d3, ai_mat.d4
  };
}


auto LoadScene(std::filesystem::path const& src) -> std::unique_ptr<Assimp::Importer> {
  if (spdlog::get_level() == spdlog::level::trace) {
    Assimp::DefaultLogger::create("", Assimp::Logger::VERBOSE, aiDefaultLogStream_STDOUT | aiDefaultLogStream_DEBUGGER);
  }

  auto importer = std::make_unique<Assimp::Importer>();

  // Remove these scene components.
  importer->SetPropertyInteger(AI_CONFIG_PP_RVC_FLAGS, aiComponent_CAMERAS | aiComponent_LIGHTS | aiComponent_COLORS);
  // Remove point and line primitives.
  importer->SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_POINT | aiPrimitiveType_LINE);
  // Smoothing angle for smooth normal generation.
  importer->SetPropertyFloat(AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE, 80.0f);
  // By default, assimp’s FBX importer keeps pivot transforms as extra nodes named …$AssimpFbx$_Translation, …_Rotation and so on.
  // The hierarchy would show them as clutter. This flag folds them into a single transform per node.
  importer->SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
  // Limit bone weight count to 4 per vertex.
  importer->SetPropertyInteger(AI_CONFIG_PP_LBW_MAX_WEIGHTS, 4);
  // Remove degenerate primitives.
  importer->SetPropertyBool(AI_CONFIG_PP_FD_REMOVE, true);

  auto const scene{
    importer->ReadFile(std::string{ToUntypedSv(src.u8string())},
      aiProcess_CalcTangentSpace |
      aiProcess_GenSmoothNormals |
      aiProcess_JoinIdenticalVertices |
      aiProcess_ImproveCacheLocality |
      aiProcess_LimitBoneWeights |
      aiProcess_RemoveRedundantMaterials |
      aiProcess_SplitLargeMeshes |
      aiProcess_Triangulate |
      aiProcess_GenUVCoords |
      aiProcess_SortByPType |
      aiProcess_FindDegenerates |
      aiProcess_FindInvalidData |
      aiProcess_FindInstances |
      aiProcess_ValidateDataStructure |
      aiProcess_OptimizeMeshes |
      aiProcess_MakeLeftHanded |
      aiProcess_FlipUVs |
      aiProcess_FlipWindingOrder |
      aiProcess_TransformUVCoords |
      aiProcess_RemoveComponent)
  };

  if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
    spdlog::error("Failed to import model at {}: {}.", ToUntypedSv(src.u8string()), importer->GetErrorString());
    return nullptr;
  }

  return std::move(importer);
}


auto FlattenNodeHierarchy(aiScene const& scene) -> SceneNodeList {
  SceneNodeList list;

  std::stack<SceneNode> stack;
  stack.emplace(MakeObserver(scene.mRootNode), std::nullopt, scene.mRootNode->mName.C_Str(), 0);

  while (!stack.empty()) {
    auto const& node = list.emplace_back(std::move(stack.top()));
    stack.pop();

    for (auto const* const child : std::views::reverse(std::span{node.ptr->mChildren, node.ptr->mNumChildren})) {
      // Already placed at least one node in the list, so minus one is safe
      stack.emplace(MakeObserver(child), list.size() - 1, child->mName.C_Str(), 0);
    }
  }

  // How many children does node i have with a specific name
  auto name_counts = std::vector<std::unordered_map<std::string_view, std::uint32_t>>(list.size());

  for (auto [node_idx, node] : std::views::enumerate(list)) {
    if (node.name.empty()) {
      node.name = std::format("Node {}", node_idx);
    }

    // Root has no parent, but also no siblings so occurrence is always 0
    node.occurrence = node.parent_idx
                        ? name_counts[*node.parent_idx][node.name]++
                        : 0;
  }

  return list;
}
}
