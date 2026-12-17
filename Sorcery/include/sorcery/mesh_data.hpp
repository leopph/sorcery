#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <sorcery/animation_data.hpp>
#include <sorcery/Bounds.hpp>
#include <sorcery/Core.hpp>
#include <sorcery/Math.hpp>


namespace sorcery {
// A material slot is a named entry of a mesh
// where material instances can be applied
struct MaterialSlotInfo {
  std::string name;
};


// A meshlet is a small part of a submesh that can be rendered efficiently
struct MeshletData {
  std::uint32_t vert_count;
  std::uint32_t vert_offset;
  std::uint32_t prim_count;
  std::uint32_t prim_offset;
};


// Cull data for meshlets, used for frustum culling or other optimizations
struct MeshletCullData {
  BoundingSphere bounding_sphere;
  Vector<std::uint8_t, 4> normal_cone;
  float apex_offset;
};


// Describes a triangle in a meshlet
struct MeshletTriangleData {
  std::uint32_t idx0 : 10;
  std::uint32_t idx1 : 10;
  std::uint32_t idx2 : 10;
};


// A submesh is a part of a mesh that can be rendered with a single material.
struct SubmeshData {
  std::uint32_t first_meshlet;
  std::uint32_t meshlet_count;
  std::uint32_t base_vertex;
  std::uint32_t material_idx;
  AABB bounds;
};


// A mesh bone refers to a transform by name and stores its corresponding precomputed inverse bind matrix.
struct MeshBone {
  std::string name;
  Matrix4 inverse_bind_mtx;
};


// A mesh is a list of submeshes, material slots, and bones.
struct MeshData {
  std::vector<Vector3> positions;
  std::vector<Vector3> normals;
  std::vector<Vector3> tangents;
  std::vector<Vector2> uvs;
  std::vector<Vector4> bone_weights;
  std::vector<Vector4U> bone_indices;
  std::vector<MeshletData> meshlets;
  std::vector<std::uint8_t> vertex_indices;
  std::vector<MeshletTriangleData> triangle_indices;
  std::vector<MeshletCullData> cull_data;
  std::vector<MaterialSlotInfo> material_slots;
  std::vector<SubmeshData> submeshes;
  std::vector<MeshBone> bones;
  AABB bounds;
  bool idx32;
};


LEOPPHAPI extern std::uint16_t const kMeshletMaxVerts;
LEOPPHAPI extern std::uint16_t const kMeshletMaxPrims;
}
