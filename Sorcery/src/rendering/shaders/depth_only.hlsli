#ifndef DEPTH_ONLY_HLSLI
#define DEPTH_ONLY_HLSLI

#include "common.hlsli"
#include "material_helpers.hlsli"
#include "mesh_shader_core.hlsli"
#include "shader_interop.h"


DECLARE_PARAMS(DepthOnlyDrawParams);
DECLARE_DRAW_CALL_PARAMS(g_draw_call_params);


struct VertexAttributes {
  float4 pos_cs : SV_POSITION;
  float2 uv : TEXCOORD;
};


struct PrimitiveAttributes {
  uint rt_idx : SV_RenderTargetArrayIndex;
};


class VertexProcessor {
  static VertexAttributes GetVertexAttributes(uint const vertex_idx) {
    StructuredBuffer<float4> const positions = ResourceDescriptorHeap[g_params.mesh.instance.pos_buf_srv];
    float4 const pos_os = positions[vertex_idx];

    const ConstantBuffer<ShaderPerInstanceConstants> per_inst_cb = ResourceDescriptorHeap[g_params.mesh.instance.
      per_inst_cbv];
    float4 const pos_ws = mul(pos_os, per_inst_cb.modelMtx);

    const ConstantBuffer<ShaderPerViewConstants> per_view_cb = ResourceDescriptorHeap[g_params.mesh.view.per_view_cbv];
    float4 const pos_cs = mul(pos_ws, per_view_cb.viewProjMtx);

    StructuredBuffer<float2> const uvs = ResourceDescriptorHeap[g_params.mesh.instance.uv_buf_srv];
    float2 const uv = uvs[vertex_idx];

    VertexAttributes ret;
    ret.pos_cs = pos_cs;
    ret.uv = uv;
    return ret;
  }
};


class PrimitiveProcessor {
  static PrimitiveAttributes GetPrimitiveAttributes(uint const prim_idx) {
    PrimitiveAttributes ret;
    ret.rt_idx = g_params.rt_idx;
    return ret;
  }
};


[numthreads(AS_THREAD_GROUP_SIZE, 1, 1)]
void AsMain(uint const dtid : SV_DispatchThreadID) {
  AmpShaderCore(dtid, g_params.mesh.dispatch.meshlet_offset, g_params.mesh.dispatch.meshlet_count,
    g_params.mesh.instance.cull_data_buf_srv, g_params.mesh.instance.per_inst_cbv, g_params.mesh.view.per_view_cbv);
}


[outputtopology("triangle")]
[numthreads(MS_THREAD_GROUP_SIZE, 1, 1)]
void MsMain(uint const gid : SV_GroupID,
            uint const gtid : SV_GroupThreadID,
            in payload CullingPayload payload,
            out vertices VertexAttributes out_vertices[MESHLET_MAX_VERTS],
            out primitives PrimitiveAttributes out_primitives[MESHLET_MAX_PRIMS],
            out indices uint3 out_indices[MESHLET_MAX_PRIMS]) {
  MeshShaderCore<VertexProcessor, PrimitiveProcessor>(gtid,
    payload.GetMeshletIndex(gid) + g_params.mesh.dispatch.meshlet_offset,
    g_params.mesh.dispatch.base_vertex, g_params.mesh.instance.idx32,
    GetResource(g_params.mesh.instance.meshlet_buf_srv), GetResource(g_params.mesh.instance.vertex_idx_buf_srv),
    GetResource(g_params.mesh.instance.prim_idx_buf_srv), out_vertices, out_primitives, out_indices);
}


void PsMain(VertexAttributes const ps_in) {
  const ConstantBuffer<ShaderMaterial> mtl = ResourceDescriptorHeap[g_params.mesh.dispatch.mtl_buf_cbv];

  if (mtl.blend_mode != BLEND_MODE_ALPHA_CLIP) {
    return;
  }

  float2 const uv = TransformMaterialUv(ps_in.uv, mtl);

  SamplerState const samp = SamplerDescriptorHeap[g_params.samp_idx];
  float const base_color_opacity = SampleBaseColorOpacity(mtl, samp, uv).a;

  if (IsClipped(mtl, CalculateOpacity(mtl, samp, uv, base_color_opacity))) {
    discard;
  }
}
#endif
