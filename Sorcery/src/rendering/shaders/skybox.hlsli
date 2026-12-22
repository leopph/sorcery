#ifndef SKYBOX_HLSLI
#define SKYBOX_HLSLI

#include "common.hlsli"
#include "shader_interop.h"
#include "utility.hlsli"


DECLARE_PARAMS(SkyboxDrawParams);


struct PsIn {
  float4 pos_cs : SV_Position;
  float3 dir_ws : TEXCOORD;
};


PsIn VsMain(uint const vertex_id : SV_VertexID) {
  const ConstantBuffer<ShaderPerViewConstants> per_view_cb = ResourceDescriptorHeap[g_params.per_view_cb_idx];

  float2 const uv = float2((vertex_id << 1) & 2, vertex_id & 2);
  float2 const ndc = UvToNdc(uv);
  float4 const pos_vs = mul(float4(ndc, 1 - DEPTH_CLEAR_VALUE, 1), per_view_cb.invProjMtx);

  PsIn ret;
  ret.pos_cs = float4(ndc, DEPTH_CLEAR_VALUE, 1);
  ret.dir_ws = mul(pos_vs.xyz / pos_vs.w, (float3x3)per_view_cb.invViewMtx);
  return ret;
}


float4 PsMain(PsIn const vs_out) : SV_Target {
  TextureCube const cubemap = ResourceDescriptorHeap[g_params.cubemap_idx];
  SamplerState const samp = SamplerDescriptorHeap[g_params.samp_idx];
  ConstantBuffer<ShaderPerFrameConstants> const per_frame_cb = GetResource(g_params.per_frame_cb_idx);
  return float4(per_frame_cb.skybox_intensity *
                cubemap.Sample(samp, mul(vs_out.dir_ws, (float3x3)per_frame_cb.skybox_inv_rotation)).rgb, 1);
}
#endif
