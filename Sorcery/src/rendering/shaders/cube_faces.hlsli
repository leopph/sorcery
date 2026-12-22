#ifndef CUBE_FACES_HLSLI
#define CUBE_FACES_HLSLI

#include "shader_interop.h"
#include "utility.hlsli"


struct PsIn {
  float4 pos_cs : SV_Position;
  float3 dir : DIRECTION;
  uint face : SV_RenderTargetArrayIndex;
};


float3 CubeFaceDirection(uint const face, float2 const ndc) {
  switch (face) {
    case 0: return float3(1, ndc.y, -ndc.x);
    case 1: return float3(-1, ndc.y, ndc.x);
    case 2: return float3(ndc.x, 1, -ndc.y);
    case 3: return float3(ndc.x, -1, ndc.y);
    case 4: return float3(ndc.x, ndc.y, 1);
    default: return float3(-ndc.x, ndc.y, -1);
  }
}


PsIn VsMain(uint const vertex_id : SV_VertexID, uint const face : SV_InstanceID) {
  float2 const uv = float2((vertex_id << 1) & 2, vertex_id & 2);
  float2 const ndc = UvToNdc(uv);

  PsIn ret;
  ret.pos_cs = float4(ndc, DEPTH_CLEAR_VALUE, 1);
  ret.dir = CubeFaceDirection(face, ndc);
  ret.face = face;
  return ret;
}

#endif
