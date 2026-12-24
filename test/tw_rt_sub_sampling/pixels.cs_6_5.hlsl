// Which pixels a launch traces and which it answers for (rt_sub_sampling.hlsli), and the first ray's numbers and direction
// (rt_first_ray.hlsli), for tests.cpp to judge.
cbuffer Case : register(b0) {
  uint bounce_width;
  uint bounce_height;
  uint frame;
  uint sub_sampling;
  uint part;       // 0: the launch, 1: the first ray at `ray_pixel`
  uint fault;      // tests.cpp's planted ones; 0: none
  uint2 ray_pixel;
};
RWByteAddressBuffer found : register(u0);

// The first axis of the frame around a normal, as rt_scene.hlsli's CosineDirection(normal, 1, 0) gives it.
float3 CosineDirection(float3 normal, float u, float v) {
  return normalize(cross((abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), normal));
}
#include "../../src/games/twattila/dlaa_helper/rt_sub_sampling.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_first_ray.hlsli"

static const uint FAULT_ONE_SEED = 1u;     // every block has the first one's pattern
static const uint FAULT_HOLES_START = 2u;  // a thread's holes from its own place on
static const uint FAULT_ROW_FIRST = 3u;    // the pixel packed y << 16 | x
static const uint FAULT_EFFECT = 4u;       // the numbers of another effect
static const uint FAULT_VERTEX = 5u;       // of another vertex
static const uint FAULT_POLAR = 6u;        // the polar map of the numbers

void FirstRay() {
  float2 numbers = FirstRayNumbers((fault == FAULT_ROW_FIRST) ? ray_pixel.yx : ray_pixel);
  if (fault == FAULT_EFFECT) {
    numbers = SampleSequenceGenerator::Generate(2u, SampleGeneratorVertexBase::make(ray_pixel, 1u, frame & 8191u), SampleGeneratorEffectSeed::Base).xy;
  } else if (fault == FAULT_VERTEX) {
    numbers = SampleSequenceGenerator::Generate(2u, SampleGeneratorVertexBase::make(ray_pixel, 0u, frame & 8191u), SampleGeneratorEffectSeed::ScatterBSDF).xy;
  }
  float3 direction = FirstRayDirection(float3(0.f, 0.f, 1.f), numbers);
  if (fault == FAULT_POLAR) {
    direction = float3(sqrt(numbers.x) * float2(cos(6.2831853f * numbers.y), sin(6.2831853f * numbers.y)), sqrt(1.f - numbers.x));
  }
  found.Store2(0u, asuint(numbers));
  found.Store3(8u, asuint(direction));
}

uint Packed(bool inside, uint2 pixel) { return inside ? (pixel.x | (pixel.y << 16)) : 0xFFFFFFFFu; }

[numthreads(8, 8, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
  if (part == 1u) {
    if (index == 0u) FirstRay();
    return;
  }
  // rt_path.cs_6_5.hlsl's line of threads.
  const uint2 thread = uint2(group.x * 64u + index, group.y);
  const uint threads_wide = (bounce_width + 7u) / 8u * SubSamplingThreads();
  if (thread.x >= threads_wide) {
    // The last group's idle threads: they must have nothing.
    uint2 none;
    if (TracedPixel(thread, none) || UntracedPixel(thread, FirstUntracedPlace(thread), none)) found.Store(0u, 0xFFFFFFFEu);
    return;
  }
  uint2 pixel;
  bool inside = TracedPixel(thread, pixel);
  if (fault == FAULT_ONE_SEED) {
    inside = TracedPixel(uint2(thread.x % SubSamplingThreads(), 0u), pixel);
    pixel += uint2(thread.x / SubSamplingThreads(), thread.y) * 8u;
  }
  uint4 row = uint4(Packed(inside, pixel), 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu);
  uint slot = 1u;
  for (uint place = (fault == FAULT_HOLES_START) ? thread.x % SubSamplingThreads() : FirstUntracedPlace(thread); place < SUB_SAMPLING_BLOCK_PIXELS && slot < 4u;
       place += SubSamplingThreads()) {
    uint2 hole;
    const bool hole_inside = UntracedPixel(thread, place, hole);
    row[slot++] = Packed(hole_inside, hole);
  }
  found.Store4(16u + 16u * (thread.y * threads_wide + thread.x), row);
}
