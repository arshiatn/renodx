/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The upscaler's optional inputs (taa_dlss.hpp), in the colour input's space (dlss_inputs: the light as it is, or its square root
// with g_square_root; FSR's reactive mask reads only the colour before). Unbound textures read 0 and unbound outputs take
// nothing, so each row costs its own memory only.
// Particle layer: 43606BB8 drew into t_particles without blending, so rgb is the particles' light and a their transmittance T; the
// colour has no particles then. NVIDIA blends rgb + (1 - a) x colour: on the light that is the game's own light + T x colour; on the
// square roots rgb is what makes it equal that. Never below 0: sqrt(T) >= T. The layer and the depth of field's guide are Ray
// Reconstruction's only.
Texture2D<float4> t_color : register(t0);
Texture2D<float4> t_particles : register(t1);
Texture2D<float4> t_before_particles : register(t2);
Texture2D<float4> t_before_dof : register(t3);
RWTexture2D<float4> u_particle_layer : register(u0);
RWTexture2D<float4> u_color_before : register(u1);
RWTexture2D<float> u_dof_guide : register(u2);
cbuffer dlss_settings : register(b0) {
  float g_square_root;
}

float3 Encode(float3 light) {
  return (g_square_root != 0.f) ? sqrt(light) : light;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float3 color = max(t_color[id.xy].rgb, 0.f);
  const float3 encoded = Encode(color);
  const float4 particles = t_particles[id.xy];
  const float transmittance = saturate(particles.a);
  const float3 light = max(particles.rgb, 0.f);
  // On the light the difference is `light` itself, without its rounding.
  u_particle_layer[id.xy] = float4((g_square_root != 0.f) ? (sqrt(color * transmittance + light) - encoded * transmittance) : light, 1.f - transmittance);
  u_color_before[id.xy] = float4(Encode(max(t_before_particles[id.xy].rgb, 0.f)), 1.f);
  // NVIDIA's luminance; 0 where the blur changed nothing.
  const float3 blur = encoded - Encode(max(t_before_dof[id.xy].rgb, 0.f));
  u_dof_guide[id.xy] = (blur.r + 2.f * blur.g + blur.b) / 4.f;
}
