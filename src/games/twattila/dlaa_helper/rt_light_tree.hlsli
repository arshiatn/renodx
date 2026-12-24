/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The walk through NVIDIA's light tree over the frame's torches (R-2574; rt_light_tree.hpp makes the tree): one random number,
// stretched again at each step, picks one torch, and the chance it had is the product of the steps' [NV: Falcor 9
// Source/Falcor/Rendering/Lights/LightBVHSampler.slang:293-331 traverseTree; Moreau + Clarberg, Ray Tracing Gems chapter 18].
// Two weights for a step: that of "Real-Time Stochastic Lightcuts" (Lin + Yuksel, I3D 2020), or Falcor's own where
// LIGHT_TREE_FALCOR holds: a caller defines it before the include, as true or as a switch of its own.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HLSLI_

#ifndef LIGHT_TREE_FALCOR
#define LIGHT_TREE_FALCOR false
#endif

// rt_light_tree.hpp LightTreeNode.
struct LightTreeNode {
  float3 low;        // its box, from the frame's eye as the surfaces
  uint power_reach;  // two halves: the power; above it the farthest reach below the node, 0 = light without an end
  float3 high;
  uint link;  // the first of its two children, which lie side by side, or LIGHT_TREE_LEAF + the torch's number in the frame's list
};
StructuredBuffer<LightTreeNode> light_tree : register(t8, space2);
static const uint LIGHT_TREE_LEAF = 0x80000000u;
static const uint NO_TREE_LIGHT = 0xFFFFFFFFu;
static const uint LIGHT_TREE_NEW_ROOT = 65536u;  // of the tree that holds what came since the cut (rt_light_tree.hpp)

float LightTreePower(LightTreeNode node) { return f16tof32(node.power_reach); }
float LightTreeReach(LightTreeNode node) { return f16tof32(node.power_reach >> 16u); }

// The paper's: these five functions follow its released code (github.com/DQLin/RealTimeStochasticLightcuts 77b991c7,
// LightTreeUtilities.hlsli and SLCHelperFunctions.hlsli firstChildWeight; the names and the game's fall-off are this mod's):
//
// Copyright (c) 2020, Daqi Lin <daqi@cs.utah.edu>
// All rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
// modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

// The box's farthest way along `direction` (MaxDistAlong).
float LightTreeFarthestAlong(float3 surface, float3 direction, LightTreeNode node) {
  const float3 from = direction * surface;
  const float3 to_low = direction * node.low - from;
  const float3 to_high = direction * node.high - from;
  return max(to_low.x, to_high.x) + max(to_low.y, to_high.y) + max(to_low.z, to_high.z);
}

// The largest cosine any point of the box can have (GeomTermBoundApproximate, its default).
float LightTreeAngleBound(float3 surface, float3 normal, LightTreeNode node) {
  const float highest = LightTreeFarthestAlong(surface, normal, node);
  if (highest <= 0.f) return 0.f;
  const float3 nearest = min(max(surface, node.low), node.high) - surface;
  const float3 sideways = nearest - dot(nearest, normal) * normal;
  return highest * rsqrt(dot(sideways, sideways) + highest * highest);
}

float LightTreeNearestSquared(float3 surface, LightTreeNode node) {
  const float3 nearest = min(max(surface, node.low), node.high) - surface;
  return dot(nearest, nearest);
}

float LightTreeFarthestSquared(float3 surface, LightTreeNode node) {
  const float3 farthest = max(abs(node.low - surface), abs(node.high - surface));
  return dot(farthest, farthest);
}

// The left one's share of the two lights, each over its squared distance (normalizedWeights).
float LightTreeShare(float left_squared, float right_squared, float left_light, float right_light) {
  const float left = right_squared * left_light;
  const float right = left_squared * right_light;
  return left / (left + right);
}

// The rest is this mod's writing (LightTreeLeftChance's second half follows firstChildWeight step by step).

// What is left of a torch's light at `distance_squared` in Game's Look [OURS OP-223: forced, the game's light ends at its reach;
// it stands where 1 / distance^2 does]. For the linear torches as well: only the chance differs, never the light. Beside a node
// that holds a light without an end, or none at all, both take 1 / distance^2.
float LightTreeGameFalloff(float distance_squared, LightTreeNode node) {
  const float left = max(1.f - sqrt(distance_squared) / LightTreeReach(node), 0.f);
  return left * left;
}

// Falcor's weight for a node's power: cosine bound / distance to the box's middle^2, that distance no less than half the box's
// longest side [NV: LightBVHSampler.slang:190-284 boundCosineTerm, computeImportance without the lighting cone; the bounding
// sphere is its default, LightBVHSampler.h:69; Utils/Geometry/GeometryHelpers.slang:224-242].
float LightTreeFalcorWeight(float3 surface, float3 normal, LightTreeNode node, bool game_falloff) {
  const float3 half_sides = (node.high - node.low) * 0.5f;
  const float3 to_middle = (node.low + node.high) * 0.5f - surface;
  const float distance_squared = dot(to_middle, to_middle);
  const float sphere_squared = dot(half_sides, half_sides);
  float bound = 1.f;
  if (any(normal != 0.f) && distance_squared >= sphere_squared) {  // from inside the sphere the bound is 1
    const float cosine = clamp(dot(normal, to_middle * rsqrt(distance_squared)), -1.f, 1.f);
    const float sphere_sine_squared = sphere_squared / distance_squared;
    const float sphere_cosine = sqrt(1.f - sphere_sine_squared);
    // cos(max(0, the angle to the middle - the sphere's)).
    bound = (cosine > sphere_cosine) ? 1.f : saturate(cosine * sphere_cosine + sqrt((1.f - cosine * cosine) * sphere_sine_squared));
  }
  if (game_falloff) return bound * LightTreeGameFalloff(LightTreeNearestSquared(surface, node), node);
  const float longest = max(half_sides.x, max(half_sides.y, half_sides.z));
  return bound / max(distance_squared, longest * longest);
}

// The chance of the left of two nodes; false: no torch of either can light the surface. `normal` 0: a surface that passes light,
// or a point in the fog, which every direction lights.
bool LightTreeLeftChance(float3 surface, float3 normal, LightTreeNode left, LightTreeNode right, out float chance) {
  chance = 0.f;
  const bool game_falloff = LightTreeReach(left) > 0.f && LightTreeReach(right) > 0.f;
  float left_light = LightTreePower(left);
  float right_light = LightTreePower(right);
  if (LIGHT_TREE_FALCOR) {
    // A node without power has no box to weigh [NV: Falcor 2 emissive_triangle_tree.slang compute_node_importance].
    left_light = (left_light > 0.f) ? (left_light * LightTreeFalcorWeight(surface, normal, left, game_falloff)) : 0.f;
    right_light = (right_light > 0.f) ? (right_light * LightTreeFalcorWeight(surface, normal, right, game_falloff)) : 0.f;
    if (left_light + right_light <= 0.f) return false;
    chance = left_light / (left_light + right_light);
    return true;
  }
  // The paper's: the mean of the shares by the boxes' nearest and farthest points, its equations 1 and 2 [REF: firstChildWeight
  // as shipped, without light cones], on a binned builder as Falcor's [REF: Figueiredo et al., SIGGRAPH 2025,
  // github.com/pedrovfigueiredo/nis-manylights 36f658dc src/pbrt/lightsamplers.h SLCRTImportance over LightBVHTree].
  if (any(normal != 0.f)) {
    left_light *= LightTreeAngleBound(surface, normal, left);
    right_light *= LightTreeAngleBound(surface, normal, right);
  }
  const float left_nearest = LightTreeNearestSquared(surface, left);
  const float right_nearest = LightTreeNearestSquared(surface, right);
  const float left_farthest = LightTreeFarthestSquared(surface, left);
  const float right_farthest = LightTreeFarthestSquared(surface, right);
  if (game_falloff) {
    const float left_most = left_light * LightTreeGameFalloff(left_nearest, left);
    const float right_most = right_light * LightTreeGameFalloff(right_nearest, right);
    if (left_most + right_most <= 0.f) return false;
    const float left_least = left_light * LightTreeGameFalloff(left_farthest, left);
    const float right_least = right_light * LightTreeGameFalloff(right_farthest, right);
    chance = left_most / (left_most + right_most);
    // Both boxes end past their reach: the nearest points' share alone.
    if (left_least + right_least > 0.f) chance = 0.5f * (chance + left_least / (left_least + right_least));
    return true;
  }
  if (left_light + right_light <= 0.f) return false;
  if (left_light <= 0.f || right_light <= 0.f) {
    chance = (left_light > 0.f) ? 1.f : 0.f;
    return true;
  }
  const float nearest_share = (left_nearest == 0.f && right_nearest == 0.f) ? left_light / (left_light + right_light)
                                                                             : LightTreeShare(left_nearest, right_nearest, left_light, right_light);
  chance = 0.5f * (nearest_share + LightTreeShare(left_farthest, right_farthest, left_light, right_light));
  return true;
}

// A torch below the node `root` for `surface` (from the frame's eye) facing `normal` by `random` in [0, 1): its number in the frame's list and the
// `chance` it had, or NO_TREE_LIGHT with chance 0 where the walk ends at nodes that give no light. An unbound tree reads 0 and
// gives none. `normal`: Falcor's caller gives the geometry's own, turned to the ray, and none (0) to a surface that lets light
// through [NV: Source/RenderPasses/PathTracer/PathTracer.slang:563, :724]; a torch behind it is never picked, so the caller's light
// from there has to be 0 as well.
uint LightTreePick(uint root, float3 surface, float3 normal, float random, out float chance) {
  chance = 0.f;
  uint link = light_tree[root].link;
  if ((light_tree[root].power_reach & 0xFFFFu) == 0u) return NO_TREE_LIGHT;
  float walked = 1.f;
  for (uint walk_step = 0u; walk_step < 64u; ++walk_step) {  // a tree has 48 at most
    if ((link & LIGHT_TREE_LEAF) != 0u) {
      chance = walked;
      return link & ~LIGHT_TREE_LEAF;
    }
    const LightTreeNode left = light_tree[link];
    const LightTreeNode right = light_tree[link + 1u];
    float left_chance = 0.f;
    if (!LightTreeLeftChance(surface, normal, left, right, left_chance)) return NO_TREE_LIGHT;
    random = min(random, 0.99999994f);
    const bool goes_left = random < left_chance;
    const float step_chance = goes_left ? left_chance : (1.f - left_chance);
    random = (goes_left ? random : (random - left_chance)) / step_chance;
    link = goes_left ? left.link : right.link;
    walked *= step_chance;
  }
  return NO_TREE_LIGHT;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HLSLI_
