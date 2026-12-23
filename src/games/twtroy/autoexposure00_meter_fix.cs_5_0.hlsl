// Exposure Meter Fix (Experimental, off): Troy's luma statistics (hdr_tone_mapper cs50_compute_luma_stats, 0xF9B80B32; its
// code from the assembly) with a barrier after the groupshared set. The game's has none: where a group runs as two waves
// (NVIDIA's 2 warps) a late set wipes the other's adds and the metered sum changes run to run. The add-on binds this in the
// game's place while the row is on (twwarhammer2/modded_auto_exposure.hpp LumaStatsCode); off, the game's own bytes run.
// It gives, bit for bit, what the game's own bytes give with a barrier there (test/tw_warhammer_shaders part 25).

cbuffer camera : register(b0)
{
  float4 g_viewport_dimensions : packoffset(c29);
  float4 g_render_target_dimensions : packoffset(c31);
}

cbuffer luma_stats_buffer : register(b1)
{
  float g_min_luma_black_point : packoffset(c0);
  float g_min_luma_white_point : packoffset(c0.y);
  float g_max_luma_black_point : packoffset(c0.z);
  float g_max_luma_white_point : packoffset(c0.w);
}

SamplerState s_bilinear_s : register(s0);
Texture2D<float4> t_input : register(t0);
RWByteAddressBuffer t_rw_luma_stats : register(u0);

groupshared uint g_luma_stats[3];  // only the sum (byte 8) is used

[numthreads(8, 8, 1)]
void main(uint3 vThreadID : SV_DispatchThreadID, uint3 vThreadIDInGroup : SV_GroupThreadID)
{
  g_luma_stats[2] = 0u;
  GroupMemoryBarrierWithGroupSync();
  float2 uv = (float2(0.5, 0.5) + (float2)vThreadID.xy) * float2(0.001953125, 0.001953125);
  uv *= g_render_target_dimensions.zw * g_viewport_dimensions.xy;
  float luma = dot(t_input.SampleLevel(s_bilinear_s, uv, 0).xyz, float3(0.212599993, 0.715200007, 0.0722000003));
  luma = min(g_max_luma_white_point, max(g_min_luma_black_point, luma));
  luma = (luma - g_min_luma_black_point) / (g_max_luma_white_point - g_min_luma_black_point);
  // ftou / utof / ftou: 14 bits a sample (2^18 samples fill a uint32).
  const uint quantised = (uint)(3.81469727e-006 * (float)(uint)(4.2949673e+009 * luma));
  InterlockedAdd(g_luma_stats[2], quantised);
  GroupMemoryBarrierWithGroupSync();
  if ((vThreadIDInGroup.y | vThreadIDInGroup.x) == 0u) {
    t_rw_luma_stats.InterlockedAdd(8, g_luma_stats[2]);
  }
}
