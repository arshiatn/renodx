// One draw against the game's own, on the card: how many pixels differ, bit for bit, and whether each pixel's two numbers are right.
// t0-t4, t5, t6: the game's targets (their bits), depth and stencil; t7-t11, t12, t13: this draw's.
// t14: this draw's target 6 (record, number), t15: its target 7 (2 + depth); t16: the triangles by SV_PrimitiveID (target 6 of that draw);
// t17: the stencil of the instances drawn one after the other (their index + 1): which instance a pixel shows, from the game's shaders alone.
// t18: the mesh's indices (a triangle's first corner is its vertex number).
Texture2D<uint4> game_targets[5] : register(t0);
Texture2D<float> game_depth : register(t5);
Texture2D<uint2> game_stencil : register(t6);
Texture2D<uint4> targets[5] : register(t7);
Texture2D<float> depth : register(t12);
Texture2D<uint2> stencil : register(t13);
Texture2D<float2> numbers : register(t14);
Texture2D<float> mark : register(t15);
Texture2D<float2> triangles : register(t16);
Texture2D<uint2> instances : register(t17);
Buffer<uint> indices : register(t18);
RWByteAddressBuffer counts : register(u0);

cbuffer constants : register(b0) {
  uint row;           // of counts: 48 bytes each
  uint first_record;
  uint number_kind;   // 0 none, 1 the triangle's (the reference too: its record against the instance), 2 its first corner's vertex number
  uint triangle_count;
};

static const uint DRAWN = 0x55u;  // the stencil value of every draw

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 at = id.xy;
  const uint base = row * 48;
  uint different = (asuint(game_depth[at]) != asuint(depth[at]) ? 0x20u : 0u) | (game_stencil[at].g != stencil[at].g ? 0x40u : 0u);
  [unroll] for (uint target = 0; target < 5; ++target) different |= (any(game_targets[target][at] != targets[target][at]) ? 1u << target : 0u);
  if (different != 0) counts.InterlockedAdd(base + 4, 1);
  counts.InterlockedOr(base + 28, different);
  // Target 3, a 32-bit float: by how many of its smallest steps.
  if ((different & 8u) != 0) {
    counts.InterlockedAdd(base + 32, 1);
    counts.InterlockedMax(base + 36, (uint)abs((int)game_targets[3][at].x - (int)targets[3][at].x));
  }
  const bool drawn = game_stencil[at].g == DRAWN;
  if (drawn) counts.InterlockedAdd(base, 1);
  if (number_kind == 0) return;
  const bool marked = mark[at] >= 2.0;
  if (marked != drawn || (marked && abs((mark[at] - 2.0) - depth[at]) > 1.0 / 2097152.0)) counts.InterlockedAdd(base + 12, 1);
  if (!drawn) return;
  const uint instance = instances[at].g - 1;
  const uint triangle_number = (uint)triangles[at].y;
  float number = triangles[at].y;
  if (number_kind == 2) number = (float)indices[triangle_number * 3];
  if (numbers[at].x != (float)(first_record + instance) || numbers[at].y != number || triangle_number >= triangle_count) counts.InterlockedAdd(base + 8, 1);
  counts.InterlockedOr(base + 16, 1u << (instance & 31));
  counts.InterlockedMax(base + 20, triangle_number);
  counts.InterlockedMin(base + 24, triangle_number);
}
