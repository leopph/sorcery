#ifndef HEIGHT_FOG_HLSLI
#define HEIGHT_FOG_HLSLI

#include "common.hlsli"
#include "fullscreen_tri.hlsli"
#include "height_fog_density.hlsli"
#include "shader_interop.h"
#include "utility.hlsli"


DECLARE_PARAMS(HeightFogDrawParams);


float3 NdcToWorld(float3 const pos_ndc, float4x4 const inv_view_proj_mtx) {
  float4 const pos_ws = mul(float4(pos_ndc, 1), inv_view_proj_mtx);
  return pos_ws.xyz / pos_ws.w;
}


// rgb: light added by the fog, a: transmittance of what is behind it
float4 PsMain(PsIn const ps_in) : SV_Target {
  ConstantBuffer<ShaderPerFrameConstants> const per_frame_cb = GetResource(g_params.per_frame_cb_idx);
  ConstantBuffer<ShaderPerViewConstants> const per_view_cb = GetResource(g_params.per_view_cb_idx);
  Texture2D<float> const depth_tex = GetResource(g_params.depth_tex_idx);

  float const depth = depth_tex.Load(int3(ps_in.pos_cs.xy, 0));
  float2 const ndc = UvToNdc(ps_in.uv);

  // Starting on the near plane instead of at the eye works for ortho cameras too.
  float3 const near_ws = NdcToWorld(float3(ndc, 1 - DEPTH_CLEAR_VALUE), per_view_cb.invViewProjMtx);
  float3 const surface_ws = NdcToWorld(float3(ndc, depth), per_view_cb.invViewProjMtx);

  float const transmittance = FogTransmittance(per_frame_cb.fog, near_ws, surface_ws);
  return float4(per_frame_cb.fog.color * (1 - transmittance), transmittance);
}

#endif
