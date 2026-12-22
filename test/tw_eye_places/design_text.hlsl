// The design's own text of step P (d_v16_eye_1220.md 5.1, 6.3, with design_recheck_7 2.2): what tw_eye_places' bars are
// proven on until the step is in the tree. Never the add-on's: the tree's files are judged beside it once they exist.
#ifdef PLACES
Texture2D<float> depth : register(t0);
RWTexture2D<float4> positions : register(u0);
RWTexture2D<float4> sun : register(u1);

cbuffer rt_positions : register(b0)
{
  float4 inverse_view_projection[4];  // (ndc.xy, depth - 1, 1) to (the place from the eye, 1) / view depth
  float4 camera;                      // the eye
  uint4 size;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (all(id.xy == 0u)) sun[uint2(1, 0)] = float4(0.f, 0.f, 0.f, 1.f);
  if (any(id.xy >= size.xy)) return;
  const float z = depth[id.xy];
  if (z <= 0.f || z >= 1.f) {
    positions[id.xy] = 0.f;
    return;
  }
  const float2 ndc = (float2(id.xy) + 0.5f) / float2(size.xy) * float2(2.f, -2.f) + float2(-1.f, 1.f);
#ifdef FROM_NEAR_PLANE
  const float4 clip = float4(ndc, z, 1.f);  // rev 1's form: E1f's other side
#else
  const float4 clip = float4(ndc, z - 1.f, 1.f);
#endif
  const float4 along = float4(dot(inverse_view_projection[0], clip), dot(inverse_view_projection[1], clip),
                              dot(inverse_view_projection[2], clip), dot(inverse_view_projection[3], clip));
  float3 position = along.xyz * (1.f / along.w);
#ifndef SEA_LEFT_OUT
  if (size.z != 0u && position.y < -camera.y && camera.y > 0.f) position *= -camera.y / position.y;
#endif
  positions[id.xy] = float4(position, length(position));
}
#endif

#ifdef EYE_FUNCTIONS
float3 GlobalPlace(float3 place) { return (eye.w != 0.f) ? eye.xyz + place : place; }
float3 EyePlace(float3 place) { return (eye.w != 0.f) ? place - eye.xyz : place; }

// A pixel's place on last frame's picture (jitter: how far each picture is moved, xy in pixels, zw pixels x view depth);
// false: off it.
bool LastPixel(uint2 pixel, float view_z, float3 motion, out uint2 last)
{
  const float2 at = floor(float2(pixel) + 0.5f + motion.xy + (last_jitter.xy + last_jitter.zw / (view_z + motion.z)) - (jitter.xy + jitter.zw / view_z));
  last = 0u;
  if (any(at < 0.f) || any(at >= float2(width, height))) return false;
  last = uint2(at);
  return true;
}
#endif
