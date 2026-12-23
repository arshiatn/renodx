// One camera sent both ways (tests.cpp TestBothWays). THE_FUNCTIONS: ClipOf, LastPictureShift and LastPixel, cut out of the
// tree's dlaa_helper\rt_camera.hlsli. The answers' first float2 after the pixel: last frame's projection (pixels), as
// SeenByLastTrace and rt_path.hlsli SeenLastFrame make it.
cbuffer Eye : register(b0)
{
  float4 previous_view_projection[4];
  float4 jitter;
  float4 last_jitter;
  float4 jitter_words;
  uint width;
  uint height;
  uint count;
}
#include "THE_FUNCTIONS"

struct Fed {
  uint2 pixel;
  float view_z;
  float3 motion;
  float3 place;
  float3 kept;
  float3 translation;
};
struct Answer {
  uint2 last;
  uint on_picture;
  float3 projected;
  float3 unused[2];
};
StructuredBuffer<Fed> fed : register(t0);
RWStructuredBuffer<Answer> answers : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (id.x >= count) return;
  const Fed value = fed[id.x];
  Answer answer = (Answer)0;
  answer.on_picture = LastPixel(value.pixel, value.view_z, value.motion, answer.last) ? 1u : 0u;
  const float4 clip = ClipOf(value.place, previous_view_projection);
  answer.projected.xy = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + LastPictureShift(clip.w)) * float2(width, height);
  answers[id.x] = answer;
}
