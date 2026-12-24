// Tales of Arise screen-space reflection of water and shiny floors (Bandai, FScreenSpaceLocalReflectionTO14CS): the
// mirrored light of the last frame's scene (rgb, x 0.7) and the ray's strength (alpha). From 0xB81E220D.cs_5_0.cso,
// written out by hand from its listing. Two blurs weighted by the strength follow (0x91EC6207, 0x3222F1EF).
// Changed: the store's range only. The game's target held 8 bits (0 to 1), ours holds 16-bit floats
// (light_pictures.hpp): the brightness stays, and what the 8 bits kept out still stays out (below).

Texture2D<float> closest_depth : register(t0);  // cm, mips
Texture2D<float4> scene_color : register(t1);   // half size, linear
Texture2D<float> scene_depth : register(t2);    // cm

SamplerState point_sampler : register(s0);
SamplerState color_sampler : register(s1);

cbuffer Globals : register(b0) {
  int4 view_rect : packoffset(c19);          // min, max
  float4 buffer_size : packoffset(c20);      // xy: size, z: this pass's divisor
  float4 depth_uv_scale : packoffset(c21);   // zw
  float color_saturation : packoffset(c22.x);  // SSRColorSaturation_TO14 (post-process volumes)
  float reproject : packoffset(c22.y);         // 1: into the last frame's place
}

cbuffer View : register(b1) {
  float4 view[134];
}

RWTexture2D<float4> reflection : register(u0);

static const uint STEPS = 22;
static const float STEP = 1.f / 22.f;
static const float HALF_MAX = 65504.f;

static const float DITHER[16] = {
    0.f, 0.5f, 0.125f, 0.625f,
    0.75f, 0.22f, 0.875f, 0.375f,
    0.1875f, 0.6875f, 0.0625f, 0.5625f,
    0.9375f, 0.4375f, 0.8125f, 0.3125f,
};

float3 ToClip(float3 position) {
  return position.x * view[0].xyw + position.y * view[1].xyw + position.z * view[2].xyw + view[3].xyw;
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  const float2 center = float2(pixel) + 0.5f;
  const float2 ndc = center / float2(view_rect.zw - view_rect.xy) * buffer_size.z * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float depth = scene_depth.SampleLevel(point_sampler, center * buffer_size.z / buffer_size.xy, 0.f);

  // The place in the world less the camera; reflections end 1 m above its height.
  const float2 view_ray = depth * ndc;
  const float4 world = view_ray.x * view[44] + view_ray.y * view[45] + depth * view[46] + view[47];
  const float3 position = world.xyz / world.w + view[62].xyz;
  const float height_fade = saturate(1.f - position.z * 0.01f);
  if (height_fade <= 0.f) {
    reflection[pixel] = 0.f;
    return;
  }

  const uint frame = asuint(view[133].w) % 3u;
  const uint2 dither_pixel = pixel + (frame == 1u ? uint2(1u, 0u) : (frame == 2u ? uint2(0u, 1u) : uint2(0u, 0u)));
  const float dither = DITHER[((dither_pixel.x & 3u) << 2u) | (dither_pixel.y & 3u)];

  // Mirrored on the level plane: 22 steps in screen space, 1 / depth linear along the ray.
  const float3 direction = normalize(position) * float3(1.f, 1.f, -1.f);
  const float2 far_share = saturate(depth * float2(0.00002f, 0.0002f));
  const float3 start = position + float3(0.f, 0.f, far_share.x * 1000.f);
  const float3 start_clip = ToClip(start);
  const float3 end_clip = ToClip(start + direction * (depth * (far_share.y * far_share.y * 4.3f + 0.7f)));
  const float2 start_uv = start_clip.xy / start_clip.z * view[58].xy + view[58].wz;
  const float2 ray_uv = (end_clip.xy / end_clip.z - start_clip.xy / start_clip.z) * view[58].xy;
  const float start_inverse = 1.f / start_clip.z;
  const float ray_inverse = 1.f / end_clip.z - start_inverse;
  const float thickness = max((end_clip.z - start_clip.z) * STEP, 0.f);

  float2 uv = (dither + 1.f) * (ray_uv * STEP) + start_uv;
  float inverse = (dither + 1.f) * (ray_inverse * STEP) + start_inverse;
  uint hit_step = STEPS;
  [loop]
  for (uint index = 0u; index < STEPS; ++index) {
    if (abs(1.f / inverse - closest_depth.SampleLevel(point_sampler, uv * depth_uv_scale.zw, 0.f)) < thickness) {
      hit_step = index;
      break;
    }
    uv += ray_uv * STEP;
    inverse += ray_inverse * STEP;
  }
  if (hit_step == STEPS) {
    reflection[pixel] = 0.f;
    return;
  }

  // Between the step before and the hit: two halvings, then linear in depth.
  const float surface = closest_depth.SampleLevel(point_sampler, uv * depth_uv_scale.zw, 0.f);
  float3 near = float3(uv - ray_uv * STEP, inverse - ray_inverse * STEP);
  float3 far = float3(uv, inverse);
  [unroll]
  for (uint halving = 0u; halving < 2u; ++halving) {
    const float3 middle = (near + far) * 0.5f;
    if (1.f / middle.z - surface <= 0.f) {
      near = middle;
    } else {
      far = middle;
    }
  }
  const float near_depth = 1.f / near.z;
  const float depth_range = 1.f / far.z - near_depth;
  const float share = saturate((surface - near_depth) / depth_range);
  float2 hit_uv = lerp(near.xy, far.xy, share);
  const float hit_depth = share * depth_range + near_depth;

  if (reproject == 1.f) {
    const float2 hit_ndc = (hit_uv - view[58].wz) / view[58].xy;
    const float device_z = (view[27].w < 1.f) ? (1.f / ((hit_depth + view[57].w) * view[57].z))
                                              : (hit_depth * view[26].z + view[27].z);
    const float3 last_clip = hit_ndc.x * view[114].xyw + hit_ndc.y * view[115].xyw + device_z * view[116].xyw + view[117].xyw;
    hit_uv = last_clip.xy / last_clip.z * view[58].xy + view[58].wz;
  }

  // Weaker along the ray and toward the screen's left, right and upper edge.
  const float strength = (1.f - float(hit_step) * STEP * 0.6f) * saturate(hit_uv.y * 10.f) * saturate(hit_uv.x * 15.f)
                         * saturate((1.f - hit_uv.x) * 15.f);
  const float3 color = (strength > 0.f) ? scene_color.SampleLevel(color_sampler, hit_uv, 0.f).rgb : 0.01f;
  const float luminance = dot(color, float3(0.3f, 0.4f, 0.3f));
  const float3 mirrored = (color_saturation * (color - luminance) + luminance) * 0.7f;

  // The 8-bit target turned a negative channel (a saturation above 1) and NaN into 0 and infinity into 1. Kept out here
  // too: the second blur takes 60 % of its last frame, which would never let go of a NaN. Any brightness a 16-bit float
  // holds goes through.
  reflection[pixel] = float4(clamp(mirrored, 0.f, HALF_MAX), max(strength, 0.f) * height_fade);
}
