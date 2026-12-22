// The eye's functions on fed values (tests.cpp TestFunctions). THE_FUNCTIONS: design_text.hlsl's, or the ones cut out of
// the tree's dlaa_helper\rt_camera.hlsli.
cbuffer Eye : register(b0)
{
  float4 eye;
  float4 history_step;
  float4 trace_step;
  float4 jitter;
  float4 last_jitter;
  uint width;
  uint height;
  uint count;
}
#include "THE_FUNCTIONS"

struct Fed {
  uint2 pixel;
  float view_z;
  float3 motion;
  float3 place;       // from the eye
  float3 kept;        // last frame's, from last frame's eye
  float3 translation; // a placed instance's, from the map's origin
};
struct Answer {
  uint2 last;
  uint on_picture;
  float3 global_place;
  float3 eye_place;    // of `translation`
  float3 kept_now;     // `kept` from this frame's eye
};
StructuredBuffer<Fed> fed : register(t0);
RWStructuredBuffer<Answer> answers : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (id.x >= count) return;
  const Fed value = fed[id.x];
  Answer answer;
  answer.on_picture = LastPixel(value.pixel, value.view_z, value.motion, answer.last) ? 1u : 0u;
  answer.global_place = GlobalPlace(value.place);
  answer.eye_place = EyePlace(value.translation);
  answer.kept_now = value.kept + history_step.xyz;
  answers[id.x] = answer;
}
