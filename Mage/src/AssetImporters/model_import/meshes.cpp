#include "meshes.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <iterator>
#include <map>
#include <queue>
#include <ranges>
#include <span>
#include <unordered_map>
#include <utility>

#include <spdlog/spdlog.h>

#include "hash.hpp"
#include "identity.hpp"
#include "scene.hpp"
#include "sorcery/char_encoding_helpers.hpp"
#include "sorcery/mesh_utils.hpp"
#include "sorcery/Serialization.hpp"


namespace sorcery::mage::model_import {
namespace {
using NodesByMesh = std::vector<std::vector<NodeIndex>>;
using MeshesByGroup = std::vector<std::vector<MeshIndex>>;


[[nodiscard]]
auto CollectNodesByMesh(
  std::span<SceneNode const> const nodes,
  std::size_t const mesh_count
) -> NodesByMesh {
  NodesByMesh nodes_by_mesh(mesh_count);

  for (auto const [node_idx, node] : std::views::enumerate(nodes)) {
    for (auto j = 0u; j < node.ptr->mNumMeshes; ++j) {
      // Guard against the case where a node lists the same mesh multiple times
      if (auto& this_mesh_nodes = nodes_by_mesh[node.ptr->mMeshes[j]];
        this_mesh_nodes.empty() || std::cmp_not_equal(this_mesh_nodes.back(), node_idx)) {
        this_mesh_nodes.emplace_back(node_idx);
      }
    }
  }

  return nodes_by_mesh;
}


[[nodiscard]]
auto CollectMeshesByGroup(
  NodesByMesh const& nodes_by_mesh,
  std::span<std::optional<SourceMesh> const> const meshes
) -> MeshesByGroup {
  using HashNodeList = decltype([](std::span<NodeIndex const> const nodes) {
    auto h = Mix64(nodes.size());

    for (auto const n : nodes) {
      h = Mix64(h ^ n);
    }

    return h;
  });

  using NodeListEq = decltype([](std::span<NodeIndex const> const lhs, std::span<NodeIndex const> const rhs) {
    return std::ranges::equal(lhs, rhs);
  });

  // 0: static, 1: skinned
  std::array<std::unordered_map<std::span<NodeIndex const>, MeshGroupIndex, HashNodeList, NodeListEq>, 2>
    groups_by_node_list;
  MeshesByGroup meshes_by_group;

  for (auto const [mesh_idx, node_list] : std::views::enumerate(nodes_by_mesh)) {
    // Meshes that failed to convert are just simply not added to any group
    // Saves us some extra bookkeeping later
    if (!meshes[mesh_idx]) {
      continue;
    }

    auto& map = groups_by_node_list[meshes[mesh_idx]->skin.has_value() ? 1 : 0];
    auto const [it, inserted] = map.try_emplace(node_list, meshes_by_group.size());

    // If inserted, the group / node list pattern is first visited, so create a new group for it
    if (inserted) {
      meshes_by_group.emplace_back();
    }

    meshes_by_group[it->second].emplace_back(mesh_idx);
  }

  return meshes_by_group;
}


[[nodiscard]]
auto CollectGroupsByNode(
  MeshesByGroup const& meshes_by_group,
  NodesByMesh const& nodes_by_mesh,
  std::size_t const node_count
) -> GroupsByNode {
  GroupsByNode groups_by_node(node_count);

  for (auto const [group_idx, mesh_indices] : std::views::enumerate(meshes_by_group)) {
    // For each node, we generate the list of groups that the node references.
    // All meshes in the same group have the same node pattern so it doesnt matter which one we use, front is good.
    for (auto const node_idx : nodes_by_mesh[mesh_indices.front()]) {
      groups_by_node[node_idx].emplace_back(group_idx);
    }
  }

  return groups_by_node;
}


[[nodiscard]]
auto CollectAnchorNodeByGroup(
  NodesByMesh const& nodes_by_mesh,
  MeshesByGroup const& meshes_by_group
) -> AnchorNodeByGroup {
  return meshes_by_group | std::views::transform([&](auto const& meshes) -> std::optional<NodeIndex> {
    auto const first_mesh_idx = meshes.front();
    auto const& mesh_nodes = nodes_by_mesh.at(first_mesh_idx);

    if (mesh_nodes.empty()) {
      // Unreferenced mesh case.
      return std::nullopt;
    }

    return mesh_nodes.front();
  }) | std::ranges::to<std::vector<std::optional<NodeIndex>>>();
}


// Extracts the vertex attributes, indices and material index of a mesh. Returns nullopt if the mesh is missing required
// vertex attributes.
[[nodiscard]]
auto ExtractSourceMesh(
  aiMesh const& mesh,
  unsigned const idx_in_scene,
  std::filesystem::path const& src
) -> std::optional<SourceMesh> {
  // These meshes are always triangle-only, because AI_CONFIG_PP_SBP_REMOVE is set to remove points and lines,
  // aiProcess_Triangulate splits up primitives with more than 3 vertices and aiProcess_SortByPType splits up meshes 
  // with more than 1 primitive type into homogeneous ones

  auto const name = mesh.mName.Empty() ? std::format("Mesh {}", idx_in_scene) : mesh.mName.C_Str();

  if (!mesh.HasPositions()) {
    spdlog::warn(R"(Skipping mesh "{}" in file "{}" because it is missing vertex positions.)", name,
      ToUntypedSv(src.u8string()));
    return std::nullopt;
  }

  if (!mesh.HasNormals()) {
    spdlog::warn(R"(Skipping mesh "{}" in file "{}" because it is missing vertex normals.)", name,
      ToUntypedSv(src.u8string()));
    return std::nullopt;
  }

  auto const has_uvs = mesh.HasTextureCoords(0);

  if (!has_uvs) {
    spdlog::warn(R"(Mesh "{}" in file "{}" is missing texture coordinates. Filling in zeroes.)", name,
      ToUntypedSv(src.u8string()));
  }

  auto const has_tangents = mesh.HasTangentsAndBitangents();

  if (!has_tangents) {
    spdlog::warn(R"(Mesh "{}" in file "{}" is missing tangents. Filling in fallback values.)", name,
      ToUntypedSv(src.u8string()));
  }

  SourceMesh ret;

  ret.positions.reserve(mesh.mNumVertices);
  ret.normals.reserve(mesh.mNumVertices);
  ret.uvs.reserve(mesh.mNumVertices);
  ret.tangents.reserve(mesh.mNumVertices);

  for (auto j = 0u; j < mesh.mNumVertices; ++j) {
    ret.positions.emplace_back(Convert(mesh.mVertices[j]));
    ret.normals.emplace_back(Normalized(Convert(mesh.mNormals[j])));
    ret.uvs.emplace_back(has_uvs ? Vector2{Convert(mesh.mTextureCoords[0][j])} : Vector2{});

    if (has_tangents) {
      ret.tangents.emplace_back(Convert(mesh.mTangents[j]));
    } else {
      auto const& normal = ret.normals.back();
      auto const axis = std::abs(normal[0]) < 0.9f ? Vector3{1, 0, 0} : Vector3{0, 1, 0};
      ret.tangents.emplace_back(Normalized(Cross(axis, normal)));
    }
  }

  for (auto j = 0u; j < mesh.mNumFaces; ++j) {
    std::ranges::copy(std::span{mesh.mFaces[j].mIndices, mesh.mFaces[j].mNumIndices}, std::back_inserter(ret.indices));
  }

  if (mesh.HasBones()) {
    auto& skin = ret.skin.emplace();
    skin.weights.resize(mesh.mNumVertices);
    skin.indices.resize(mesh.mNumVertices);

    for (auto j = 0u; j < mesh.mNumBones; ++j) {
      auto const bone = mesh.mBones[j];

      auto const bone_idx = static_cast<std::uint32_t>(skin.bones.size());
      skin.bones.emplace_back(Convert(bone->mOffsetMatrix).Transpose(), bone->mName.C_Str());

      for (auto k = 0u; k < bone->mNumWeights; ++k) {
        auto const& weight{bone->mWeights[k]};

        auto found_free_weight_slot = false;

        for (auto l = 0; l < 4; ++l) {
          if (skin.weights[weight.mVertexId][l] == 0.0f) {
            skin.weights[weight.mVertexId][l] = weight.mWeight;
            skin.indices[weight.mVertexId][l] = bone_idx;
            found_free_weight_slot = true;
            break;
          }
        }

        assert(found_free_weight_slot);
      }
    }
  }

  ret.mtl_idx = mesh.mMaterialIndex;

  return ret;
}


// Collects every mesh of the scene with its node's absolute transform baked into its vertices.
[[nodiscard]]
auto CollectBakedMeshes(
  aiScene const& scene,
  std::filesystem::path const& src
) -> std::vector<SourceMesh> {
  std::vector<SourceMesh> baked_meshes;

  baked_meshes.reserve(scene.mNumMeshes);

  struct NodeAndAccumTrafo {
    Matrix4 absolute_parent_transform;
    ObserverPtr<aiNode const> node;
  };

  std::queue<NodeAndAccumTrafo> node_transform_queue;
  node_transform_queue.emplace(Matrix4::Identity(), MakeObserver(scene.mRootNode));

  while (!node_transform_queue.empty()) {
    auto const& [absolute_parent_transform, node] = node_transform_queue.front();
    auto const abs_transform{Convert(node->mTransformation).Transpose() * absolute_parent_transform};
    auto const abs_transform_inv{abs_transform.Inverse()};
    auto const abs_transform_inv_transp{abs_transform_inv.Transpose()};

    for (unsigned i = 0; i < node->mNumMeshes; ++i) {
      auto const mesh_scene_idx = node->mMeshes[i];
      auto const ai_mesh = scene.mMeshes[mesh_scene_idx];

      auto mesh = ExtractSourceMesh(*ai_mesh, mesh_scene_idx, src);

      if (!mesh) {
        continue;
      }

      // Baked meshes cannot be skinned.
      mesh->skin.reset();

      for (auto j = 0uz; j < mesh->positions.size(); ++j) {
        // Position, normal, and tangent lists are guaranteed to be same size

        auto& pos = mesh->positions[j];
        pos = Vector3{Vector4{pos, 1} * abs_transform};

        auto& norm = mesh->normals[j];
        norm = Vector3{Vector4{norm, 0} * abs_transform_inv_transp};

        auto& tangent = mesh->tangents[j];
        tangent = Vector3{Vector4{tangent, 0} * abs_transform_inv_transp};
      }

      baked_meshes.emplace_back(std::move(*mesh));
    }

    for (unsigned i = 0; i < node->mNumChildren; ++i) {
      node_transform_queue.emplace(abs_transform, MakeObserver(node->mChildren[i]));
    }

    node_transform_queue.pop();
  }

  return baked_meshes;
}


// Collects every mesh of the scene without any modification
[[nodiscard]]
auto CollectSourceMeshes(
  aiScene const& scene,
  std::filesystem::path const& src
) -> std::vector<std::optional<SourceMesh>> {
  std::vector<std::optional<SourceMesh>> meshes(scene.mNumMeshes);

  for (auto i = 0u; i < scene.mNumMeshes; ++i) {
    meshes[i] = ExtractSourceMesh(*scene.mMeshes[i], i, src);
  }

  return meshes;
}


auto AppendSkin(SourceSkin& dst, SourceSkin const& src) -> void {
  auto remap = std::vector<std::uint32_t>(src.bones.size());

  auto const is_about_equal = [](auto const a, auto const b) {
    return std::abs(a - b) <= 1e-5f * std::max({1.0f, std::abs(a), std::abs(b)});
  };

  // Deduplicate and append bones
  for (auto const [src_bone_idx, src_bone] : std::views::enumerate(src.bones)) {
    auto const it = std::ranges::find_if(dst.bones, [&](auto const& dst_bone) {
      if (dst_bone.node_name != src_bone.node_name) {
        return false;
      }

      for (auto i = 0uz; i < 4; ++i) {
        for (auto j = 0uz; j < 4; ++j) {
          if (!is_about_equal(dst_bone.inv_bind_mtx[i][j], src_bone.inv_bind_mtx[i][j])) {
            return false;
          }
        }
      }

      return true;
    });

    if (it != dst.bones.end()) {
      remap[src_bone_idx] = static_cast<std::uint32_t>(std::ranges::distance(dst.bones.begin(), it));
    } else {
      remap[src_bone_idx] = static_cast<std::uint32_t>(dst.bones.size());
      dst.bones.emplace_back(src_bone);
    }
  }

  // Append weights
  dst.weights.reserve(dst.weights.size() + src.weights.size());
  std::ranges::copy(src.weights, std::back_inserter(dst.weights));

  // Remap and append indices
  dst.indices.reserve(dst.indices.size() + src.indices.size());
  std::ranges::transform(src.indices, std::back_inserter(dst.indices), [&](auto const& idx) {
    Vector4U ret;

    for (auto i = 0uz; i < 4; ++i) {
      ret[i] = remap[idx[i]];
    }

    return ret;
  });
}


// Fuses meshes that share materials
[[nodiscard]]
auto FuseByMaterial(
  std::span<SourceMesh const> const meshes
) -> std::vector<SourceMesh> {
  std::map<std::uint32_t, std::vector<ObserverPtr<SourceMesh const>>> meshes_per_mtl_idx;

  for (auto const& mesh : meshes) {
    meshes_per_mtl_idx[mesh.mtl_idx].emplace_back(&mesh);
  }

  std::vector<SourceMesh> fused_meshes;
  fused_meshes.reserve(meshes_per_mtl_idx.size());

  for (auto const& [mtl_idx, mtl_meshes] : meshes_per_mtl_idx) {
    auto& fused_mesh = fused_meshes.emplace_back();

    fused_mesh.mtl_idx = mtl_idx;

    for (auto const mesh : mtl_meshes) {
      // Bake 'baseVertex' into indices
      fused_mesh.indices.reserve(fused_mesh.indices.size() + mesh->indices.size());
      std::ranges::transform(mesh->indices, std::back_inserter(fused_mesh.indices),
        [&fused_mesh](unsigned const idx) {
          return static_cast<unsigned>(idx + fused_mesh.positions.size());
        });

      fused_mesh.positions.reserve(fused_mesh.positions.size() + mesh->positions.size());
      std::ranges::copy(mesh->positions, std::back_inserter(fused_mesh.positions));

      fused_mesh.normals.reserve(fused_mesh.normals.size() + mesh->normals.size());
      std::ranges::copy(mesh->normals, std::back_inserter(fused_mesh.normals));

      fused_mesh.tangents.reserve(fused_mesh.tangents.size() + mesh->tangents.size());
      std::ranges::copy(mesh->tangents, std::back_inserter(fused_mesh.tangents));

      fused_mesh.uvs.reserve(fused_mesh.uvs.size() + mesh->uvs.size());
      std::ranges::copy(mesh->uvs, std::back_inserter(fused_mesh.uvs));

      if (auto& skin = mesh->skin) {
        auto& fused_skin = fused_mesh.skin ? *fused_mesh.skin : fused_mesh.skin.emplace();
        AppendSkin(fused_skin, *skin);
      }
    }
  }

  return fused_meshes;
}


template<class R, class T>
concept IterableRangeOf =
  std::ranges::forward_range<R> &&
  std::same_as<std::ranges::range_const_reference_t<R>, T const&>;

template<class R, class T>
concept SizedRangeOf =
  IterableRangeOf<R, T> &&
  std::ranges::sized_range<R>;


// Meshletizes the meshes and appends them to the mesh data as submeshes, one per mesh.
// Fills in the geometry, the submeshes, the bounds and the index format.
[[nodiscard]]
auto BuildMeshGeometry(
  SizedRangeOf<SourceMesh const> auto&& meshes,
  bool const force_idx32,
  JobSystem& job_system,
  MeshData& mesh_data
) -> bool {
  // Determine index format

  mesh_data.idx32 = force_idx32 || std::ranges::any_of(meshes, [](SourceMesh const& mesh) {
    // Explicitly testing greater equal.
    // Meshletization uses 0xFFFF as a signal value, not a valid index, so the max index value is 65534.
    return mesh.positions.size() >= std::numeric_limits<std::uint16_t>::max();
  });

  // Meshletize submeshes

  std::vector<std::optional<ComputeMeshletsResult>> meshletized_meshes(std::ranges::size(meshes));
  std::vector<ObserverPtr<Job>> meshletize_jobs;
  meshletize_jobs.reserve(std::ranges::size(meshes));

  for (auto const [i, mesh] : std::views::enumerate(meshes)) {
    meshletize_jobs.emplace_back(job_system.CreateJob(
      [&mesh, &meshletized = meshletized_meshes[i], idx32 = mesh_data.idx32, i] {
        auto& [positions, normals, uvs, tangents, indices, skin, mtl_idx] = mesh;

        auto const get_error_reason = [](ComputeMeshletsError const err) {
          switch (err) {
            case ComputeMeshletsError::kInvalidArg:
              return "invalid argument";
            case ComputeMeshletsError::kOutOfMemory:
              return "out of memory";
            case ComputeMeshletsError::kUnexpected:
              return "unexpected error";
            case ComputeMeshletsError::kUnknown:
              return "unknown error";
          }

          return "unidentified error";
        };

        auto indices16 = std::vector<std::uint16_t>{};

        if (!idx32) {
          indices16.resize(indices.size());
          std::ranges::transform(indices, indices16.begin(), [](unsigned const idx) {
            return static_cast<std::uint16_t>(idx);
          });
        }

        auto result = idx32
                        ? ComputeMeshlets<std::uint32_t, Vector3>(indices, positions)
                        : ComputeMeshlets<std::uint16_t, Vector3>(indices16, positions);

        if (!result) {
          spdlog::error("Failed to compute meshlets for submesh {}. Reason: {}.", i, get_error_reason(result.error()));
          return;
        }

        meshletized = std::move(*result);
      }));

    job_system.Submit(meshletize_jobs.back());
  }

  job_system.WaitAll(meshletize_jobs);

  // Combine geometry

  std::vector<SubmeshMeshletRange> submesh_meshlet_ranges;
  submesh_meshlet_ranges.reserve(std::ranges::size(meshes));

  std::vector<AABB> submesh_bounds;
  submesh_bounds.reserve(std::ranges::size(meshes));

  std::vector<std::uint32_t> submesh_base_vertices;
  submesh_base_vertices.reserve(std::ranges::size(meshes));

  SourceSkin fused_skin;

  for (auto const [i, mesh] : std::views::enumerate(meshes)) {
    if (!meshletized_meshes[i]) {
      return false;
    }

    auto& [meshlets, unique_vertex_indices, primitive_indices, cull_data] = *meshletized_meshes[i];
    auto& [positions, normals, uvs, tangents, indices, skin, mtlIdx] = mesh;

    submesh_base_vertices.emplace_back(static_cast<std::uint32_t>(mesh_data.positions.size()));

    submesh_meshlet_ranges.emplace_back(mesh_data.meshlets.size(), meshlets.size());

    mesh_data.meshlets.reserve(mesh_data.meshlets.size() + meshlets.size());
    std::ranges::transform(meshlets, std::back_inserter(mesh_data.meshlets),
      [&mesh_data](MeshletData const& meshlet) {
        // Offset index ranges by existing index counts
        return MeshletData{
          .vert_count = meshlet.vert_count,
          .vert_offset = meshlet.vert_offset + static_cast<std::uint32_t>(
                           mesh_data.vertex_indices.size() / (mesh_data.idx32 ? 4 : 2)),
          .prim_count = meshlet.prim_count,
          .prim_offset = meshlet.prim_offset + static_cast<std::uint32_t>(mesh_data.triangle_indices.size()),
        };
      });

    submesh_bounds.emplace_back(AABB::FromVertices(positions));

    mesh_data.positions.reserve(mesh_data.positions.size() + positions.size());
    std::ranges::copy(positions, std::back_inserter(mesh_data.positions));

    mesh_data.normals.reserve(mesh_data.normals.size() + normals.size());
    std::ranges::copy(normals, std::back_inserter(mesh_data.normals));

    mesh_data.tangents.reserve(mesh_data.tangents.size() + tangents.size());
    std::ranges::copy(tangents, std::back_inserter(mesh_data.tangents));

    mesh_data.uvs.reserve(mesh_data.uvs.size() + uvs.size());
    std::ranges::copy(uvs, std::back_inserter(mesh_data.uvs));

    mesh_data.vertex_indices.reserve(mesh_data.vertex_indices.size() + unique_vertex_indices.size());
    std::ranges::copy(unique_vertex_indices, std::back_inserter(mesh_data.vertex_indices));

    mesh_data.triangle_indices.reserve(mesh_data.triangle_indices.size() + primitive_indices.size());
    std::ranges::copy(primitive_indices, std::back_inserter(mesh_data.triangle_indices));

    mesh_data.cull_data.reserve(mesh_data.cull_data.size() + cull_data.size());
    std::ranges::copy(cull_data, std::back_inserter(mesh_data.cull_data));

    if (skin) {
      AppendSkin(fused_skin, *skin);
    }
  }

  mesh_data.bones.reserve(fused_skin.bones.size());
  std::ranges::transform(fused_skin.bones, std::back_inserter(mesh_data.bones), [](auto& src_bone) {
    return MeshBone{.name = std::move(src_bone.node_name), .inverse_bind_mtx = src_bone.inv_bind_mtx};
  });

  mesh_data.bone_weights.reserve(fused_skin.weights.size());
  std::ranges::copy(fused_skin.weights, std::back_inserter(mesh_data.bone_weights));

  mesh_data.bone_indices.reserve(fused_skin.indices.size());
  std::ranges::copy(fused_skin.indices, std::back_inserter(mesh_data.bone_indices));

  // Create and store submeshes

  mesh_data.submeshes.reserve(std::ranges::size(meshes));
  for (auto const [i, mesh] : std::views::enumerate(meshes)) {
    mesh_data.submeshes.emplace_back(SubmeshData{
      .first_meshlet = static_cast<std::uint32_t>(submesh_meshlet_ranges[i].first_meshlet),
      .meshlet_count = static_cast<std::uint32_t>(submesh_meshlet_ranges[i].meshlet_count),
      .base_vertex = submesh_base_vertices[i],
      .material_idx = mesh.mtl_idx,
      .bounds = submesh_bounds[i],
    });
  }

  // Bounds

  mesh_data.bounds = AABB::FromVertices(mesh_data.positions);

  return true;
}


auto ImportBakedMesh(aiScene const& scene, std::filesystem::path const& src, MeshImportSettings const& settings,
                     JobSystem& job_system) -> std::optional<MeshImport> {
  auto const meshes = FuseByMaterial(CollectBakedMeshes(scene, src));

  MeshImport mesh_import;
  auto& mesh_data = mesh_import.meshes.emplace_back();

  if (!BuildMeshGeometry(meshes, settings.force_idx32, job_system, mesh_data)) {
    return std::nullopt;
  }

  mesh_import.labels.keys.emplace_back("mesh:baked");
  mesh_import.labels.names.emplace_back(ToUntypedSv(src.stem().u8string()));

  return mesh_import;
}


[[nodiscard]]
auto ResolveBoneNodes(
  IterableRangeOf<SourceMesh const> auto&& meshes,
  SceneNodeList const& nodes
) -> std::unordered_map<std::string, NodeIndex> {
  auto ret = std::unordered_map<std::string, NodeIndex>{};

  for (auto const& mesh : meshes) {
    if (mesh.skin) {
      for (auto const& bone : mesh.skin->bones) {
        if (ret.contains(bone.node_name)) {
          continue;
        }

        auto bone_node_idx = std::optional<NodeIndex>{};

        for (auto const [node_idx, node] : std::views::enumerate(nodes)) {
          if (node.ptr->mName.C_Str() == bone.node_name) {
            if (bone_node_idx) {
              spdlog::warn("Multiple nodes found for bone '{}'", bone.node_name);
            }

            bone_node_idx = node_idx;
          }
        }

        if (bone_node_idx) {
          ret[bone.node_name] = *bone_node_idx;
        } else {
          spdlog::warn("No node found for bone '{}'", bone.node_name);
        }
      }
    }
  }

  return ret;
}


auto ImportMeshGroups(aiScene const& scene, std::filesystem::path const& src, MeshImportSettings const& settings,
                      JobSystem& job_system) -> std::optional<MeshImport> {
  MeshImport mesh_import;
  auto& [nodes, groups_by_node, node_by_bone] = mesh_import.hierarchy.emplace();
  nodes = FlattenNodeHierarchy(scene);

  auto const meshes = CollectSourceMeshes(scene, src);
  auto const nodes_by_mesh = CollectNodesByMesh(nodes, meshes.size());
  auto const meshes_by_group = CollectMeshesByGroup(nodes_by_mesh, meshes);
  groups_by_node = CollectGroupsByNode(meshes_by_group, nodes_by_mesh, nodes.size());
  node_by_bone = ResolveBoneNodes(meshes | std::views::filter([](auto const& opt) { return opt.has_value(); })
                                  | std::views::transform([](auto const& opt) -> auto& { return *opt; }), nodes);

  for (auto const& mesh_indices : meshes_by_group) {
    auto const group_meshes = mesh_indices | std::views::transform([&meshes](auto const mesh_idx) -> auto const& {
      return meshes[mesh_idx].value();
    });

    MeshData mesh_data;

    if (!BuildMeshGeometry(group_meshes, settings.force_idx32, job_system, mesh_data)) {
      return std::nullopt;
    }

    mesh_import.meshes.emplace_back(std::move(mesh_data));
  }

  auto const anchor_node_by_group = CollectAnchorNodeByGroup(nodes_by_mesh, meshes_by_group);
  mesh_import.labels = MakeMeshGroupLabels(nodes, anchor_node_by_group, src);
  return mesh_import;
}
}


auto ImportMeshes(aiScene const& scene, std::filesystem::path const& src,
                  MeshImportSettings const& settings, JobSystem& job_system) -> std::optional<MeshImport> {
  if (settings.import_as_single_mesh) {
    return ImportBakedMesh(scene, src, settings, job_system);
  }

  return ImportMeshGroups(scene, src, settings, job_system);
}


auto SerializeMesh(MeshData const& mesh_data) -> std::vector<std::byte> {
  std::vector<std::byte> bytes;

  // Element counts

  SerializeToBinary(mesh_data.positions.size(), bytes);
  SerializeToBinary(mesh_data.meshlets.size(), bytes);
  SerializeToBinary(mesh_data.vertex_indices.size(), bytes);
  SerializeToBinary(mesh_data.triangle_indices.size(), bytes);
  SerializeToBinary(mesh_data.material_slots.size(), bytes);
  SerializeToBinary(mesh_data.submeshes.size(), bytes);
  SerializeToBinary(mesh_data.bones.size(), bytes);

  // Geometry data

  std::ranges::copy(as_bytes(std::span{mesh_data.positions}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.normals}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.tangents}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.uvs}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.meshlets}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.vertex_indices}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.triangle_indices}), std::back_inserter(bytes));
  std::ranges::copy(as_bytes(std::span{mesh_data.cull_data}), std::back_inserter(bytes));

  if (!mesh_data.bones.empty()) {
    std::ranges::copy(as_bytes(std::span{mesh_data.bone_weights}), std::back_inserter(bytes));
    std::ranges::copy(as_bytes(std::span{mesh_data.bone_indices}), std::back_inserter(bytes));
  }

  // Bones

  for (auto const& bone : mesh_data.bones) {
    SerializeToBinary(bone.name, bytes);

    for (auto i = 0; i < 4; ++i) {
      for (auto j = 0; j < 4; ++j) {
        SerializeToBinary(bone.inverse_bind_mtx[i][j], bytes);
      }
    }
  }

  // Material slots

  for (auto const& mtl_slot : mesh_data.material_slots) {
    SerializeToBinary(mtl_slot.name, bytes);
  }

  // Submeshes

  for (auto const& submesh : mesh_data.submeshes) {
    SerializeToBinary(submesh.first_meshlet, bytes);
    SerializeToBinary(submesh.meshlet_count, bytes);
    SerializeToBinary(submesh.base_vertex, bytes);
    SerializeToBinary(submesh.material_idx, bytes);

    for (auto i{0}; i < 3; i++) {
      SerializeToBinary(submesh.bounds.min[i], bytes);
    }

    for (auto i{0}; i < 3; i++) {
      SerializeToBinary(submesh.bounds.max[i], bytes);
    }
  }

  // Bounds

  for (auto i{0}; i < 3; i++) {
    SerializeToBinary(mesh_data.bounds.min[i], bytes);
  }

  for (auto i{0}; i < 3; i++) {
    SerializeToBinary(mesh_data.bounds.max[i], bytes);
  }

  // Index format

  SerializeToBinary(mesh_data.idx32, bytes);

  return bytes;
}
}
