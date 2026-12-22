#ifndef ENVMAP_PREFILTER_HLSLI
#define ENVMAP_PREFILTER_HLSLI

#include "brdf.hlsli"
#include "common.hlsli"
#include "cube_faces.hlsli"
#include "shader_interop.h"


DECLARE_PARAMS(EnvmapPrefilterDrawParams);


float4 PsMain(PsIn const attr) : SV_Target {
  TextureCube const env_map = GetResource(g_params.env_map_idx);
  SamplerState const tri_clamp_samp = GetSampler(g_params.tri_clamp_samp_idx);

  float3 const prefiltered = PrefilterEnvMap(normalize(attr.dir), g_params.roughness, env_map, tri_clamp_samp);
  return float4(prefiltered, 1);
}


#endif
