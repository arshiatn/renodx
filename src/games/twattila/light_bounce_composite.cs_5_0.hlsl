/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the bounce of a run of sun light draws in one compute pass over the light buffer's RGBA16F
// twin (light_bounce.hpp EndRun), as RTXPT's combine adds its indirect light [NV: RTXPT DeferredLightingCombine.hlsl:47-68,
// :146: diffuse colour x irradiance, a plain 32-bit sum stored with alpha 1]. [OURS: without its energy term, :93-102's
// diffuse *= 1 - FssEss + Fms Ems: it belongs to RTXPT's own specular; the game's materials have none on the ambient this light
// replaces, so what comes in weighs as what was taken out.] The added light is the apply's own (its entry
// point as a function: it reads SV_Position's pixel alone). Which pixels: those a draw of the run covered, by its stencil
// test on the pixel's stencil byte (`material_id`); no two draws of a run take the same byte. [OURS: D3D11 draws each
// lighting model by stencil, where RTXPT's G-buffer holds a material id for every pixel.]
static float run_diffuse_rule = 0.f;  // the pixel's draw's
#define BOUNCE_DIFFUSE_RULE(texel) run_diffuse_rule
#define BOUNCE_OVERLAY BOUNCE_OVERLAY_ATTILA
static float run_overlay_read = 0.f;  // the pixel's draw's
#define BOUNCE_OVERLAY_READ run_overlay_read
#define main BounceApply
#define LIGHT_BOUNCE_RESOLVED
#include "./light_bounce_apply.ps_5_0.hlsl"
#undef main

struct RunEntry {
  uint read_mask;
  uint function;  // D3D11_COMPARISON_FUNC
  uint reference;
  float diffuse_rule;  // SunDraw::diffuse_rule
};

cbuffer light_bounce_run : register(b13) {
  RunEntry run_entries[8];
  uint run_entry_count;
  uint2 run_view_size;
  uint run_overlay_entries;  // a bit an entry whose draw has the painted overlay (light_bounce_overlay.hlsli)
}

Texture2D<uint> material_id : register(t40);
RWTexture2D<float4> u_light : register(u0);

bool RunEntryPasses(RunEntry entry, uint material) {
  const uint reference = entry.reference & entry.read_mask;
  const uint stencil = material & entry.read_mask;
  switch (entry.function) {
    case 2u: return reference < stencil;
    case 3u: return reference == stencil;
    case 4u: return reference <= stencil;
    case 5u: return reference > stencil;
    case 6u: return reference != stencil;
    case 7u: return reference >= stencil;
    case 8u: return true;
    default: return false;
  }
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= run_view_size)) return;
  const uint material = material_id.Load(int3(id.xy, 0));
  [loop]
  for (uint index = 0u; index < run_entry_count; ++index) {
    [branch]
    if (!RunEntryPasses(run_entries[index], material)) continue;
    run_diffuse_rule = run_entries[index].diffuse_rule;
    run_overlay_read = ((run_overlay_entries >> index) & 1u) != 0u ? LB.last_steps : 0.f;
    float4 added;
    BounceApply(float4(float2(id.xy) + 0.5f, 0.f, 1.f), added);
    u_light[id.xy] = float4(max(u_light[id.xy].rgb, 0.f) + added.rgb, 1.f);
    return;
  }
}
