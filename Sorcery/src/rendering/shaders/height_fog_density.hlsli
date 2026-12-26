#ifndef HEIGHT_FOG_DENSITY_HLSLI
#define HEIGHT_FOG_DENSITY_HLSLI

#include "shader_interop.h"


// Extinction per meter at a point. Constant below the base height, exponential falloff above it.
float FogDensity(ShaderFog const fog, float const height) {
  return fog.density * exp(-fog.height_falloff * max(height - fog.base_height, 0.0));
}


// Integral of the normalized density over height, from the base height to h.
float FogHeightIntegral(ShaderFog const fog, float const h) {
  return h <= 0.0 ? h : (1.0 - exp(-fog.height_falloff * h)) / fog.height_falloff;
}


// Exact integral of FogDensity along the segment between two world space points.
float FogOpticalDepth(ShaderFog const fog, float3 const from, float3 const to) {
  float const h0 = from.y - fog.base_height;
  float const h1 = to.y - fog.base_height;
  float const dh = h1 - h0;

  // Close to horizontal the division blows up, but the density is practically constant.
  float const mean_density = abs(dh) < 0.1
                               ? FogDensity(fog, 0.5 * (from.y + to.y))
                               : fog.density * (FogHeightIntegral(fog, h1) - FogHeightIntegral(fog, h0)) / dh;

  return mean_density * distance(from, to);
}


float FogTransmittance(ShaderFog const fog, float3 const from, float3 const to) {
  return exp(-FogOpticalDepth(fog, from, to));
}

#endif
