/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A soldier's pixel (its depth + SOLDIER_MARK in the depth's target) gets its motion to where that point of the body was last
// frame, and its depth back, negative where the motion is not known (motion.hlsli MotionWord): then it is the camera's. Every
// other pixel is handed on. What is written goes into the other pair of targets, so the draws after this can go on writing.
// SOLDIER_WITH_DEPTH: the rays' channels too. The motion's third is last frame's view depth less this one's (RTXDI's motion
// vectors), the depth's second the view depth, and the triangle's own normal goes into the surface's normals, which this pass
// writes in place (RTXDI's o_geoNormal: SceneGeometry.hlsli's cross product as ndirToOctUnorm32).
#include "./soldier_pixels.hlsli"

#ifdef SOLDIER_WITH_DEPTH
#define SOLDIER_MOTION float4
#define SOLDIER_DEPTH float2
#else
#define SOLDIER_MOTION float2
#define SOLDIER_DEPTH float
#endif

Texture2D<SOLDIER_MOTION> soldier_ids : register(t0);  // a soldier's pixel: (record, triangle or its first vertex); else the motion
Texture2D<SOLDIER_DEPTH> soldier_marks : register(t1);
Buffer<uint4> soldier_now : register(t2);   // this frame's records
Buffer<uint4> soldier_then : register(t3);  // last frame's
Buffer<uint> soldier_pasts : register(t4);  // soldier_past.cs's answers
Buffer<uint> soldier_block_draws : register(t5);
Buffer<uint4> soldier_draws : register(t6);
Buffer<uint4> soldier_then_blocks : register(t7);
Texture2DArray<float4> soldier_pages : register(t8);
Buffer<float4> soldier_moves : register(t9);
Buffer<uint> soldier_corner_cells : register(t10);
Buffer<uint2> soldier_corner_entries : register(t11);

RWTexture2D<SOLDIER_MOTION> soldier_motion : register(u0);
RWTexture2D<SOLDIER_DEPTH> soldier_depth : register(u1);
RWBuffer<uint> soldier_checked : register(u2);  // the pixels whose triangle was read, those the live check refused
#ifdef SOLDIER_WITH_DEPTH
RWTexture2D<uint> soldier_normals : register(u3);
#endif

static const float SOLDIER_MARK = 2.f;
static const float SOLDIER_MARK_STEP = 2.4e-7f;  // a float's step between 2 and 4
static const uint SOLDIER_MOVED = 0x80000000u;  // soldier_past.cs's
static const uint SOLDIER_OPEN = 0xFFFFFFFFu;
// A list of triangles is walked this far at most [OURS: a vertex begins about 10].
static const uint CORNER_STEPS = 256u;
// How far outside its triangle a pixel's centre may lie here (pixels): the raster snaps the corners to 1/256 pixel
// (D3D11.3 functional specification 3.4.1), and a corner this sum puts near the middle of two steps may go to the other one.
static const float SOLDIER_INSIDE = 1.f / 256.f;
// The live check [OURS: NVIDIA's triangle is the raster's own; here it is read again from the game's buffers, which may have
// changed]: a triangle further from the pixel than this (pixels), or whose surface lies further from the depth drawn (metres,
// the mark's own steps, and what the raster's snapped corners change on a triangle seen nearly on its edge), is not the one
// drawn: not known, and counted.
static const float SOLDIER_OUTSIDE = 0.25f;
static const float SOLDIER_OFF_DEPTH = 0.01f;
static const float SOLDIER_OFF_STEPS = 3.f;
// The game's vertex shader makes clip z and w in float32 from the map's origin: so many halves of the last bit of that distance may both be off
// [OURS: four, twice what a simulation of its sums needed 0.9 to 2.1 km from the origin].
static const float SOLDIER_OFF_SUMS = 4.f / 16777216.f;

groupshared uint group_checked[2];

uint SoldierVertexWord(uint slot, uint at)
{
  SOLDIER_READ(soldier_vertices, slot, at)
}

// A soldier's rows and bones in one frame.
struct Pose {
  float4 rows[3];  // from the eye
  uint bones;      // his first texel
  uint page;
  uint page_width;
};

struct Vertex {
  float4 place;
  uint4 bones;
  float4 weights;
};

float3 BonePlace(Pose pose, uint bone, float4 place)
{
  float3 moved;
  [unroll]
  for (uint row = 0u; row < 3u; ++row) {
    const uint texel = pose.bones + bone * 3u + row;
    precise const float sum = dot(place, soldier_pages[uint3(texel % pose.page_width, texel / pose.page_width, pose.page)]);
    moved[row] = sum;
  }
  return moved;
}

// The game's skins (weighted_skin 0x5F9CD405, 4 bones 0x1CC24AF4; the cut limbs' leave the places as they are), then the
// instance's rows without his place, which is added last: the edges keep their digits.
float3 Turned(Pose pose, Vertex corner, bool four_bones)
{
  precise float3 skinned;
  [branch]
  if (four_bones) {
    skinned = corner.weights.y * BonePlace(pose, corner.bones.y, corner.place) + corner.weights.z * BonePlace(pose, corner.bones.z, corner.place)
              + corner.weights.x * BonePlace(pose, corner.bones.x, corner.place)
              + (1.f - (corner.weights.x + (corner.weights.z + corner.weights.y))) * BonePlace(pose, corner.bones.w, corner.place);
  } else {
    skinned = corner.weights.x * BonePlace(pose, corner.bones.z, corner.place) + (1.f - corner.weights.x) * BonePlace(pose, corner.bones.y, corner.place);
  }
  precise const float3 turned = float3(dot(pose.rows[0].xyz, skinned), dot(pose.rows[1].xyz, skinned), dot(pose.rows[2].xyz, skinned));
  return turned;
}

float3 Origin(Pose pose)
{
  return float3(pose.rows[0].w, pose.rows[1].w, pose.rows[2].w);
}

// B8G8R8A8's bytes as the game's shader gets them: x the third.
uint4 Bytes(uint word)
{
  return uint4((word >> 16) & 255u, (word >> 8) & 255u, word & 255u, word >> 24);
}

Vertex ReadVertex(uint4 draw[4], uint index)
{
  const uint slot = (draw[1].w >> DRAW_VERTEX_SHIFT) & 0xFu;
  const uint first = draw[1].y + (uint)((int)index + (int)draw[1].x) * draw[1].z;
  const uint2 place = uint2(SoldierVertexWord(slot, first + draw[2].x), SoldierVertexWord(slot, first + draw[2].x + 1u));
  Vertex read;
  read.place = float4(f16tof32(place.x), f16tof32(place.x >> 16), f16tof32(place.y), 1.f);
  read.bones = Bytes(SoldierVertexWord(slot, first + draw[2].y));
  // With two bones the one's weight stands before their numbers in the same word.
  read.weights = ((draw[1].w & DRAW_FOUR_BONES) != 0u) ? Bytes(SoldierVertexWord(slot, first + draw[2].z)) / 255.f : read.bones / 255.f;
  return read;
}

struct Corners {
  float3 now[3];  // turned, from the soldier's own place
  float3 then[3];
  float2 off[3];  // clip x and y with the pixel as the origin
  float w[3];
};

// The raster's rows at a pixel: clip x and y less the pixel's own (times w), so the corners' products below lose nothing where
// a triangle is a thousandth of the way to it.
struct PixelRows {
  float4 x;
  float4 y;
};

Corners ReadCorners(uint4 draw[4], Pose now, Pose then, PixelRows rows, uint triangle_index)
{
  const uint3 indices = SoldierIndices(draw[1].w & DRAW_INDEX_BUFFER, draw[0].z + triangle_index * 3u);
  const float4 origin = float4(Origin(now), 1.f);
  const float2 shared_part = float2(dot(rows.x, origin), dot(rows.y, origin));
  const float shared_w = dot(motion_current[3], origin);
  Corners read;
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    const Vertex vertex = ReadVertex(draw, indices[corner]);
    read.now[corner] = Turned(now, vertex, (draw[1].w & DRAW_FOUR_BONES) != 0u);
    read.then[corner] = Turned(then, vertex, (draw[1].w & DRAW_FOUR_BONES) != 0u);
    read.off[corner] = float2(dot(rows.x.xyz, read.now[corner]), dot(rows.y.xyz, read.now[corner])) + shared_part;
    read.w[corner] = dot(motion_current[3].xyz, read.now[corner]) + shared_w;
  }
  return read;
}

float Cross(float2 a, float2 b)
{
  return a.x * b.y - a.y * b.x;
}

// The pixel: its centre, what the raster's rows give there, and the depth drawn.
struct Pixel {
  float2 centre;
  PixelRows rows;
  float3 ray;        // what both rows give 0 for
  float view_depth;  // of the depth drawn
  float depth_steps;  // what the mark's own steps are there (metres)
};

// A triangle at the pixel: its corners' weights, whether its side is drawn, how far it is from the pixel (pixels), how far its
// surface lies from the depth drawn (metres), and how far the raster's snapped corners may put it there.
struct Hit {
  Corners corners;
  float3 weights;
  float outside;
  float off;
  float slope;
  bool drawn;
  bool covers;    // the pixel's centre is its by the raster's own rule (D3D11.3 functional specification 3.4.2.1, top-left)
  bool at_depth;  // `off` is within the live check's limits
};

float3 Weighted(float3 corners[3], float3 weights)
{
  precise const float3 sum = weights.x * corners[0] + weights.y * corners[1] + weights.z * corners[2];
  return sum;
}

Hit HitTriangle(uint4 draw[4], Pose now, Pose then, Pixel at, uint triangle_index)
{
  Hit hit;
  hit.corners = ReadCorners(draw, now, then, at.rows, triangle_index);
  const float2 a = hit.corners.off[0];
  const float2 b = hit.corners.off[1];
  const float2 c = hit.corners.off[2];
  hit.weights = float3(Cross(b, c), Cross(c, a), Cross(a, b));
  float turned = hit.weights.x + hit.weights.y + hit.weights.z;
  hit.weights /= turned;
  // As the raster sees it, its corners snapped to 1/256 pixel (D3D11.3 functional specification 3.4.1): that also says which side
  // of a triangle seen on its edge is drawn. A corner behind the eye: by the weights alone.
  hit.outside = (min(hit.weights.x, min(hit.weights.y, hit.weights.z)) >= 0.f) ? 0.f : 1e6f;
  hit.covers = hit.outside == 0.f;
  // How far the game's sums may put its corners from ours: metres, then pixels (SOLDIER_OFF_SUMS).
  const float sums = SOLDIER_OFF_SUMS * (length(motion_eye.xyz) + at.view_depth);
  const float2 sums_pixels = 0.5f * motion_times.zw * float2(length(motion_current[0].xyz), length(motion_current[1].xyz)) * (sums / at.view_depth);
  bool on_edge = false;
  [branch]
  if (min(hit.corners.w[0], min(hit.corners.w[1], hit.corners.w[2])) > 0.f) {
    float2 snapped[3];
    [unroll]
    for (uint corner = 0u; corner < 3u; ++corner) {
      const float2 place = at.centre + hit.corners.off[corner] / hit.corners.w[corner] * motion_times.zw * float2(0.5f, -0.5f);
      snapped[corner] = (round(place * 256.f) / 256.f - at.centre) * float2(1.f, -1.f);
    }
    turned = Cross(snapped[1] - snapped[0], snapped[2] - snapped[0]);
    hit.outside = 0.f;
    hit.covers = turned != 0.f;
    const float longest = max(length(snapped[1] - snapped[0]), max(length(snapped[2] - snapped[1]), length(snapped[0] - snapped[2])));
    // Its corners' box too: where it has no side its edges' lines have no ends (all corners in one place: a buffer read past its end gives zeros).
    on_edge = abs(turned) <= (SOLDIER_INSIDE + sums_pixels.x + sums_pixels.y) * longest
              && all(min(snapped[0], min(snapped[1], snapped[2])) <= SOLDIER_OUTSIDE) && all(max(snapped[0], max(snapped[1], snapped[2])) >= -SOLDIER_OUTSIDE);
    [unroll]
    for (uint edge = 0u; edge < 3u; ++edge) {
      const float2 from = snapped[edge];
      const float2 to = snapped[(edge + 1u) % 3u];
      const float outwards = ((turned < 0.f) ? 1.f : -1.f) * Cross(from, to);
      // The edge as it runs clockwise on the screen (y is up here): a top one goes right, a left one up.
      const float2 along = (turned < 0.f) ? (to - from) : (from - to);
      hit.outside = max(hit.outside, outwards / max(length(along), 1e-9f));
      hit.covers = hit.covers && (outwards < 0.f || (outwards == 0.f && ((along.y == 0.f) ? (along.x > 0.f) : (along.y > 0.f))));
    }
  }
  // Clip space has y up, so a clockwise triangle, a front face, has a negative sum.
  // One known by its own number was drawn: where it is too thin on the screen to tell its side from here, that is the raster's word.
  hit.drawn = ((draw[1].w & ((turned < 0.f) ? DRAW_FRONT : DRAW_BACK)) != 0u && turned != 0.f) || (on_edge && (draw[1].w & DRAW_BY_VERTEX) == 0u);
  // A pixel just outside takes the plane's value there, as the raster's own interpolation; only a triangle seen on its edge is
  // held to its corners.
  if (min(hit.weights.x, min(hit.weights.y, hit.weights.z)) < -1.f || !(dot(hit.weights, 1.f) > 0.5f)) {
    hit.weights = max(hit.weights, 0.f) + 1e-9f;
    hit.weights /= dot(hit.weights, 1.f);
  }
  hit.off = abs(dot(motion_current[3], float4(Weighted(hit.corners.now, hit.weights) + Origin(now), 1.f)) - at.view_depth);
  // The ray's change over SOLDIER_INSIDE against the plane; from its edge the plane goes any way.
  const float3 normal = cross(hit.corners.now[1] - hit.corners.now[0], hit.corners.now[2] - hit.corners.now[0]);
  const float3 ray_x = cross(motion_current[3].xyz, at.rows.y.xyz) * (2.f / motion_times.z);
  const float3 ray_y = cross(at.rows.x.xyz, motion_current[3].xyz) * (2.f / motion_times.w);
  const float share = SOLDIER_INSIDE * (abs(dot(normal, ray_x)) + abs(dot(normal, ray_y))) / max(abs(dot(normal, at.ray)), 1e-30f);
  hit.slope = (share < 1.f) ? share / (1.f - share) * at.view_depth : 1e6f;
  // The game's sums move the plane along the ray the further the more it is seen on its edge.
  const float moved = sums * dot(abs(hit.weights), 1.f) * length(normal) * abs(dot(motion_current[3].xyz, at.ray)) / max(abs(dot(normal, at.ray)), 1e-30f);
  hit.at_depth = hit.off <= SOLDIER_OFF_DEPTH + hit.slope + moved + at.depth_steps;
  return hit;
}

// The motion between a place now and one last frame, both from this frame's eye (motion_past.hlsli MotionClip: the same sums,
// so what stands under a still camera gets 0), and how much further from the camera it was.
float3 MotionOf(float3 place, float3 before)
{
  precise const float4 previous = MotionClip(motion_previous, float4(before, 1.f));
  precise const float4 current = MotionClip(motion_current, float4(place, 1.f));
  if (previous.w <= 0.f) return 0.f;
  // precise: the driver would merge one of the two divides with the difference, and its rounding would be left where nothing moves.
  precise const float2 was = previous.xy / previous.w;
  precise const float2 is = current.xy / current.w;
  precise const float2 motion = (was - is) * float2(0.5f, -0.5f) * motion_times.zw;
  precise const float further = previous.w - current.w;
  return all(isfinite(motion)) ? float3(motion, further) : 0.f;
}

#ifdef SOLDIER_WITH_DEPTH
// RTXDI's ndirToOctUnorm32.
uint PackNormal(float3 normal)
{
  float2 place = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  if (normal.z < 0.f) place = (1.f - abs(place.yx)) * float2((place.x >= 0.f) ? 1.f : -1.f, (place.y >= 0.f) ? 1.f : -1.f);
  const uint2 steps = (uint2)(saturate(place * 0.5f + 0.5f) * 65534.f);
  return steps.x | (steps.y << 16);
}
#endif

// Writes the motion and depth of a soldier's pixel (`id`: its two numbers) of `draw`; whether its triangle was read, and refused.
uint2 ResolvePixel(uint2 pixel, uint2 id, float depth, uint4 draw[4])
{
  // The place drawn there, by its depth alone: along the pixel's ray (what both of the raster's rows give 0 for), as far as the
  // depth says (clip z = a w + b for every perspective).
  const float2 ndc = (pixel + 0.5f) / motion_times.zw * float2(2.f, -2.f) + float2(-1.f, 1.f) - motion_game_jitter.xy;
  Pixel at;
  at.centre = pixel + 0.5f;
  at.rows.x = motion_current[0] - ndc.x * motion_current[3];
  at.rows.y = motion_current[1] - ndc.y * motion_current[3];
  const float along = dot(motion_current[2].xyz, motion_current[3].xyz) / dot(motion_current[3].xyz, motion_current[3].xyz);
  const float across = motion_current[2].w - along * motion_current[3].w;
#ifdef SOLDIER_WITH_DEPTH
  at.view_depth = soldier_marks[pixel].y;  // the raster's own
  at.depth_steps = 0.f;
#else
  at.view_depth = across / (depth - along);
  at.depth_steps = (SOLDIER_OFF_STEPS * SOLDIER_MARK_STEP * at.view_depth + SOLDIER_OFF_SUMS * (length(motion_eye.xyz) + at.view_depth)) * at.view_depth / abs(across);
#endif
  at.ray = cross(at.rows.x.xyz, at.rows.y.xyz);
  float3 place = at.ray * ((at.view_depth - motion_current[3].w) / dot(motion_current[3].xyz, at.ray));
  float3 before = place;
  bool known = false;
  bool checked = false;

  const uint2 past = uint2(soldier_pasts[id.x * 2u], soldier_pasts[id.x * 2u + 1u]);
  [branch]
  if ((draw[1].w & DRAW_READABLE) != 0u && id.x - draw[0].x < draw[0].y && past.x != 0u && past.x != SOLDIER_OPEN) {
    Pose now;
    Pose then;
    now.bones = (uint)floor(0.5f + asfloat(soldier_now[id.x * 4u + 3u].x));
    now.page = draw[2].w;
    now.page_width = draw[3].x;
    then = now;
    const bool moved = (past.x & SOLDIER_MOVED) != 0u;
    [unroll]
    for (uint row = 0u; row < 3u; ++row) {
      now.rows[row] = asfloat(soldier_now[id.x * 4u + row]);
      then.rows[row] = moved ? now.rows[row] : asfloat(soldier_then[(past.x - 1u) * 4u + row]);
    }
    if (moved) {
      const float3 move = soldier_moves[past.x & ~SOLDIER_MOVED].xyz;
      then.rows[0].w += move.x;
      then.rows[1].w += move.y;
      then.rows[2].w += move.z;
    }
    MotionRowsFromEye(now.rows);
    MotionRowsFromEye(then.rows);
    if (past.y != 0u && past.y != SOLDIER_OPEN) {
      const uint4 bones_block = soldier_then_blocks[(past.y - 1u) / SOLDIER_BLOCK];
      then.bones = (uint)floor(0.5f + asfloat(soldier_then[(past.y - 1u) * 4u + 3u].x));
      then.page = bones_block.z;
      then.page_width = bones_block.w >> 8;
    }

    Hit hit = (Hit)0;
    hit.outside = 1e6f;
    [branch]
    if ((draw[1].w & DRAW_BY_VERTEX) == 0u) {
      if (id.y < draw[0].w) hit = HitTriangle(draw, now, then, at, id.y);
    } else {
      // Of the triangles that begin with the vertex the one that covers the pixel, by the raster's own rule at a shared edge. The game's sums may
      // put a corner a step beside ours: then the one at the drawn depth that is less on its own edge.
      float least = 1e30f;
      uint entry = soldier_corner_cells[draw[3].y + (id.y & draw[3].w)];
      [loop]
      for (uint step = 0u; entry != 0u && step < CORNER_STEPS; ++step) {
        const uint2 corner = soldier_corner_entries[entry - 1u];
        [branch]
        if (corner.x == id.y) {
          const Hit candidate = HitTriangle(draw, now, then, at, entry - 1u - draw[3].z);
          // Those at the depth drawn first, however much they are on their edge.
          const float score = (candidate.outside > SOLDIER_INSIDE)
                                  ? 3.f + candidate.outside
                                  : (candidate.at_depth ? 0.f : 2.f) + (candidate.covers ? 0.f : 1.f) + min(candidate.off + candidate.slope, 0.999f);
          if (candidate.drawn && score < least) {
            least = score;
            hit = candidate;
          }
        }
        entry = corner.y;
      }
    }
    checked = true;
    known = hit.drawn && hit.outside <= SOLDIER_OUTSIDE && hit.at_depth;
    if (known) {
      place = Weighted(hit.corners.now, hit.weights) + Origin(now);
      before = Weighted(hit.corners.then, hit.weights) + Origin(then);
#ifdef SOLDIER_WITH_DEPTH
      // Towards the eye, as the other draws' (`place` is from it).
      const float3 normal = normalize(cross(hit.corners.now[1] - hit.corners.now[0], hit.corners.now[2] - hit.corners.now[0]));
      if (all(isfinite(normal))) soldier_normals[pixel] = PackNormal((dot(normal, place) > 0.f) ? -normal : normal);
#endif
    }
  }
  const float3 motion = MotionOf(place, before);
#ifdef SOLDIER_WITH_DEPTH
  soldier_motion[pixel] = float4(motion, 0.f);
  // The raster's own, not the weighted corners': on a triangle seen on its edge they lie up to 10 cm apart, and the rays start there (rt_positions.cs)
  // [NV: RTXDI FullSample GBufferHelpers.hlsli:49].
  soldier_depth[pixel] = float2(known ? depth : -depth, at.view_depth);
#else
  soldier_motion[pixel] = motion.xy;
  soldier_depth[pixel] = known ? depth : -depth;
#endif
  return uint2(checked, checked && !known);
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint in_group : SV_GroupIndex)
{
  if (in_group < 2u) group_checked[in_group] = 0u;
  GroupMemoryBarrierWithGroupSync();
  uint2 checked = 0u;
  const SOLDIER_DEPTH mark = soldier_marks[pixel];
  const SOLDIER_MOTION written = soldier_ids[pixel];
  [branch]
  if (mark.x >= SOLDIER_MARK) {
    const uint2 id = (uint2)written.xy;
    uint4 draw[4] = {(uint4)0u, (uint4)0u, (uint4)0u, (uint4)0u};
    if (id.x / SOLDIER_BLOCK < soldier_draw_blocks) {
      const uint first = soldier_block_draws[id.x / SOLDIER_BLOCK] * SOLDIER_DRAW_TEXELS;
      [unroll]
      for (uint texel = 0u; texel < SOLDIER_DRAW_TEXELS; ++texel) draw[texel] = soldier_draws[first + texel];
    }
    [branch]
    if ((draw[1].w >> DRAW_DISPATCH_SHIFT) == soldier_dispatch) checked = ResolvePixel(pixel, id, mark.x - SOLDIER_MARK, draw);
  } else if (soldier_dispatch == 0u) {
    soldier_motion[pixel] = written;
    soldier_depth[pixel] = mark;
  }
  if (checked.x != 0u) InterlockedAdd(group_checked[0], 1u);
  if (checked.y != 0u) InterlockedAdd(group_checked[1], 1u);
  GroupMemoryBarrierWithGroupSync();
  if (in_group < 2u && group_checked[in_group] != 0u) {
    uint ignored;
    InterlockedAdd(soldier_checked[in_group], group_checked[in_group], ignored);
  }
}
