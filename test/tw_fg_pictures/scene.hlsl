// The test's made-up scene by a formula of time, so the picture between two frames is exact: a textured far wall that slides with
// the camera, a box in front with a motion of its own, a one-pixel line on the wall; its depth and motion; bent by a heat haze as the
// Total War tone mappers bend the finished picture (t02_0xFEA9F9E2.ps_4_0.hlsl "Distortion").
#include "../../src/games/twattila/render_scale.hlsli"

cbuffer scene : register(b0) {
  float2 size;       // the picture, pixels
  float2 render;     // the depth's and the motion's
  float time;        // frames
  float bent;        // the haze's strength, 0 none
  float seed;
  float flat_grey;   // not 0: that value everywhere
  float2 wall_step;  // pixels a frame
  float2 box_step;
  float2 box_start;
  float2 box_half;
  float2 marker;     // the HUD marker's centre, x below 0: none
  float motion_scale;
  float depth_turned;
}

Texture2D<float4> haze : register(t0);
Texture2D<float4> field : register(t1);
SamplerState haze_sampler : register(s0);
RWTexture2D<unorm float4> picture : register(u0);
RWTexture2D<float> depth : register(u1);
RWTexture2D<float2> motion : register(u2);
RWTexture2D<float4> misses : register(u3);

float2 HazeOffset(float2 uv, float strength) {
  float2 haze_size;
  haze.GetDimensions(haze_size.x, haze_size.y);
  const float4 r1 = haze.SampleLevel(haze_sampler, RenderShareUv(uv, haze_size), uv.y);
  return (float2(-0.498039216, -0.498039216) + r1.xy) * float2(0.0199999996, 0.0199999996) * strength;
}

float3 Surface(float2 at, float start) {
  float3 value = 0.f;
  float2 direction = {cos(start), sin(start)};
  for (int wave = 0; wave < 9; ++wave) {
    const float turns = 6.2831853f / (17.f + (wave * wave * 3.7f));
    value += sin(dot(at, direction) * turns + (float3(0.f, 1.3f, 2.9f) * (wave + 1)) + (start * wave));
    direction = float2((direction.x * -0.737f) - (direction.y * 0.676f), (direction.x * 0.676f) - (direction.y * 0.737f));
  }
  return value * 0.028f;
}

bool InBox(float2 at) {
  return all(abs(at - (box_start + (box_step * time))) < box_half);
}

float3 Scene(float2 at) {
  const float2 on_wall = at - (wall_step * time);
  const float3 wall = 0.4f + Surface(on_wall, 0.3f + seed) + (0.35f * saturate(1.f - abs(on_wall.x - (size.x * 0.6f))));
  const float3 box = 0.55f + Surface(at - (box_step * time), 2.1f + seed);
  const float2 inside = saturate(box_half + 0.5f - abs(at - (box_start + (box_step * time))));
  return lerp(wall, box, inside.x * inside.y);
}

[numthreads(8, 8, 1)]
void Picture(uint3 id : SV_DispatchThreadID) {
  float2 at = id.xy + 0.5f;
  if (all(abs(at - marker) < 24.f)) {
    picture[id.xy] = 1.f;
    return;
  }
  if (bent != 0.f) at += HazeOffset(at / size, bent) * size;
  picture[id.xy] = float4((flat_grey != 0.f ? flat_grey.xxx : Scene(at)), 1.f);
}

[numthreads(8, 8, 1)]
void Guides(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= (uint2)render)) return;
  const bool box = InBox((id.xy + 0.5f) * size / render);
  const float scale = 2000.f / 1999.f;  // near 1, far 2000: 0 near
  const float value = scale - (scale / (box ? 10.f : 100.f));
  depth[id.xy] = (depth_turned != 0.f ? 1.f - value : value);
  motion[id.xy] = -(box ? box_step : wall_step) * render / size * motion_scale;
}

// The field against what it stands for: x, the way back from the bent pixel against the haze itself; y, how far the point shown at
// the bent pixel misses the unbent one; both in parts of the picture.
[numthreads(8, 8, 1)]
void Misses(uint3 id : SV_DispatchThreadID) {
  float2 half_size;
  field.GetDimensions(half_size.x, half_size.y);
  if (any(id.xy >= (uint2)half_size)) return;
  const float2 uv = (id.xy + 0.5f) / half_size;
  const float4 kept = field[id.xy];
  misses[id.xy] = float4(length(kept.xy - HazeOffset(uv, bent)), length(kept.zw + HazeOffset(uv + kept.zw, bent)), length(kept.zw), 0.f);
}
