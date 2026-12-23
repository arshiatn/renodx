/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Whether a placed mesh's box reaches into the view (rt_place.cs_6_5.hlsl: a kept instance in view that the game no longer
// draws is gone). RTX Remix's test, its default (enableHighPrecisionAntiCulling): the box turned as the instance is, against
// the view by separating axes: the view's five normals, the box's three, and the crosses of their edges [NV: dxvk-remix
// rtx_draw_call_tracker.cpp:585-595, rtx_intersection_test_helpers.h:135-290].
// [OURS: its view comes as angles and planes, ours as the view-projection's rows alone, so the camera's place, the four edges
// and the near and far distance are solved from those: the view needs a far plane, and it is the game's own (Remix: ten times it,
// rtx_options.h:670): what stands past it is still there.]
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_KEPT_VIEW_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_KEPT_VIEW_HLSLI_

// The view seen from the camera: a point t along an edge is t metres deep.
struct KeptView {
  float3 camera;
  float3 edges[4];
  float near_depth;
  float far_depth;
};

// The box around the camera's place: its middle, its axes' directions and half lengths.
struct KeptBox {
  float3 middle;
  float3 axes[3];
  float3 extents;
};

bool Separates(float3 axis, KeptView view, KeptBox box) {
  const float middle = dot(box.middle, axis);
  const float reach = dot(box.extents, abs(float3(dot(box.axes[0], axis), dot(box.axes[1], axis), dot(box.axes[2], axis))));
  const float4 edges = float4(dot(view.edges[0], axis), dot(view.edges[1], axis), dot(view.edges[2], axis), dot(view.edges[3], axis));
  const float low = min(min(edges.x, edges.y), min(edges.z, edges.w));
  const float high = max(max(edges.x, edges.y), max(edges.z, edges.w));
  return middle - reach > max(high * view.near_depth, high * view.far_depth) || middle + reach < min(low * view.near_depth, low * view.far_depth);
}

// `low` and `high`: the box in the mesh's own space; `place0` to `place2`: the instance's rows; `view_projection`: rows, clip =
// (dot(position, [0]), ...), its depth 0 to w either way round.
bool BoxInView(float3 low, float3 high, float4 place0, float4 place1, float4 place2, float4 view_projection[4]) {
  const float4 right = view_projection[0];
  const float4 up = view_projection[1];
  const float4 clip_depth = view_projection[2];
  const float4 depth = view_projection[3];
  const float3 from_right = cross(up.xyz, depth.xyz);
  const float3 from_up = cross(depth.xyz, right.xyz);
  const float3 from_depth = cross(right.xyz, up.xyz);
  const float determinant = dot(right.xyz, from_right);
  KeptView view;
  view.camera = -(from_right * right.w + from_up * up.w + from_depth * depth.w) / determinant;
  view.edges[0] = (from_depth - from_right - from_up) / determinant;
  view.edges[1] = (from_depth + from_right - from_up) / determinant;
  view.edges[2] = (from_depth - from_right + from_up) / determinant;
  view.edges[3] = (from_depth + from_right + from_up) / determinant;
  // The clip depth t metres deep is slope x t + start: 0 at one plane, t at the other.
  const float slope = dot(clip_depth.xyz, from_depth / determinant);
  const float start = dot(clip_depth, float4(view.camera, 1.f));
  // Unreal's projection has no far plane: slope or 1 - slope is 0 and the division gives none. 1,000 km stands for it.
  const float at_zero = abs(slope) < 1e-6f ? 1e6f : -start / slope;
  const float at_one = abs(1.f - slope) < 1e-6f ? 1e6f : start / (1.f - slope);
  view.near_depth = max(min(at_zero, at_one), 0.f);
  view.far_depth = max(at_zero, at_one);

  const float4 middle = float4((low + high) * 0.5f, 1.f);
  KeptBox box;
  box.middle = float3(dot(place0, middle), dot(place1, middle), dot(place2, middle)) - view.camera;
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) {
    const float3 along = float3(place0[axis], place1[axis], place2[axis]);
    const float size = length(along);
    box.axes[axis] = along / size;
    box.extents[axis] = (high[axis] - low[axis]) * 0.5f * size;
  }

  // The view's normals: its four sides, then its depth. Most boxes outside the view leave here.
  if (Separates(depth.xyz + right.xyz, view, box) || Separates(depth.xyz - right.xyz, view, box) || Separates(depth.xyz + up.xyz, view, box)
      || Separates(depth.xyz - up.xyz, view, box) || Separates(depth.xyz, view, box)) {
    return false;
  }
  const float3 view_edges[6] = {normalize(from_right), normalize(from_up), normalize(view.edges[0]), normalize(view.edges[1]),
                                normalize(view.edges[2]), normalize(view.edges[3])};
  [loop]
  for (uint box_axis = 0u; box_axis < 3u; ++box_axis) {
    if (Separates(box.axes[box_axis], view, box)) return false;
    [loop]
    for (uint edge = 0u; edge < 6u; ++edge) {
      const float3 crossed = cross(box.axes[box_axis], view_edges[edge]);
      // Nearly parallel edges give no axis (Remix's 0.1).
      if (dot(crossed, crossed) > 0.1f && Separates(crossed, view, box)) return false;
    }
  }
  return true;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_KEPT_VIEW_HLSLI_
