/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light tree's boxes and powers for this frame, from the leaves up (rt_d3d12.hpp light_tree_pipelines_; rt_light_tree.hpp cuts the
// tree beside the frame) [NV: Moreau + Pharr + Clarberg, "Dynamic Many-Light Sampling for Real-Time Ray Tracing", HPG 2019,
// section 3.2; Falcor 2 kernels/emissive_triangle_tree_refit.slang; no code of it is copied].
// Build (build.ps1, beside rt_light_pdf.hlsl and with its RTXDI copy): dxc -T cs_6_5 -E main -O3 -D PATH_REGIR -I <RTXDI>\Include
// -Fh rt_light_tree_leaves.h -Vn RT_LIGHT_TREE_LEAVES; with -D LIGHT_TREE_INNER -Fh rt_light_tree_inner.h -Vn RT_LIGHT_TREE_INNER.
#include "./rt_scene.hlsli"
#include "./rt_light_tree.hlsli"

cbuffer LightTreeRefit : register(b2) {  // ROOT_BOUNCE's first words
  uint refit_first;    // the pass's first place in the order
  uint refit_nodes;
  float refit_radius;  // the torches', 0.001 at least
};
RWStructuredBuffer<LightTreeNode> light_tree_written : register(u4, space2);
// rt_light_tree.hpp: each node's link as it was cut, the order (the leaves, then the inner nodes from the deepest level up), and
// two words for each torch of the tree: its number in this frame's list (NO_TREE_LIGHT: gone), and its power.
StructuredBuffer<uint> light_tree_plan : register(t9, space2);
static const uint PLAN_ORDER = 67584u;  // rt_light_tree.hpp LIGHT_TREE_NODES
static const uint PLAN_TORCHES = 135168u;

// The half that is never below `value`.
uint HalfUp(float value) {
  const float held = min(value, 65504.f);
  const uint half_value = f32tof16(held);
  return (f16tof32(half_value) < held) ? half_value + 1u : half_value;
}

[numthreads(128, 1, 1)]
void main(uint index : SV_DispatchThreadID) {
  if (index >= refit_nodes) return;
  const uint place = light_tree_plan[PLAN_ORDER + refit_first + index];
  const uint link = light_tree_plan[place];
  LightTreeNode node = (LightTreeNode)0;  // without power: no walk comes here, and the node above leaves it out
#if defined(LIGHT_TREE_INNER)
  node.link = link;
  const LightTreeNode left = light_tree_written[link];
  const LightTreeNode right = light_tree_written[link + 1u];
  const bool left_lit = LightTreePower(left) > 0.f;
  const bool right_lit = LightTreePower(right) > 0.f;
  if (left_lit || right_lit) {
    node.low = min(left_lit ? left.low : right.low, right_lit ? right.low : left.low);
    node.high = max(left_lit ? left.high : right.high, right_lit ? right.high : left.high);
    const float left_reach = LightTreeReach(left);
    const float right_reach = LightTreeReach(right);
    const bool endless = (left_lit && left_reach == 0.f) || (right_lit && right_reach == 0.f);
    // Both are halves already, so the greater one is as well.
    const uint reach = endless ? 0u : f32tof16(max(left_lit ? left_reach : 0.f, right_lit ? right_reach : 0.f));
    node.power_reach = HalfUp(LightTreePower(left) + LightTreePower(right)) | (reach << 16u);
  }
#else
  const uint torch = PLAN_TORCHES + (link & ~LIGHT_TREE_LEAF) * 2u;
  const uint number = light_tree_plan[torch];
  const float power = asfloat(light_tree_plan[torch + 1u]);
  node.link = LIGHT_TREE_LEAF;
  if (number != NO_TREE_LIGHT && power > 0.f) {
    const ListedLight light = ListedLightOf(number, false);  // from this frame's eye, as the surfaces
    node.low = light.place.xyz - refit_radius;
    node.high = light.place.xyz + refit_radius;
    node.link = LIGHT_TREE_LEAF | number;
    node.power_reach = HalfUp(power) | (((light.kind & TORCH_REAL) != 0u) ? 0u : (HalfUp(light.place.w) << 16u));
  }
#endif
  light_tree_written[place] = node;
}
