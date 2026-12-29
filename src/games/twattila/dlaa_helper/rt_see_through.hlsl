/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rays of their own for what the game mixes into its picture leaf by leaf (R-3373): the camera's ray finds the leaves and the grass blades in
// front of the drawn surface one after the other, nearest first; each gets its own light and its own shadow rays, and the exact mix of them all
// is this pixel's answer. The method, its order and its numbers are NVIDIA's version of the Godot engine's (NVIDIA-RTX/godot 49a825d,
// servers\rendering\renderer_rd\shaders\raytracing), written new for our scene:
// [NV: scene_raytracing_raygen.glsl:258-394 the layers of a ray; raytracing_closest_hit_common_inc.glsl:618-640, :843-915 a layer's light and
// mix; raytracing_shadow_query_inc.glsl:34-66 the layers on a light's way].
//
// Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md).
// Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
// following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
// CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
// SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
// Build: as rt_late_path.hlsl, with the hits' materials always (build.ps1 rt_see_through).
#define SEE_THROUGH
#define LATE_SURFACE
#define RT_HIT_MATERIALS
// A layer is a surface that the camera sees: matte and shine, also where the hits of the Light Bounce's paths are plain.
#define SLOT_FORM_ASKED
#include "./rt_path.hlsli"
#include "./rt_late_surface.hlsli"

// Of `see_through_scene`, the leaves and the grass that the game draws blended: this frame's draws (LAYER_DRAWN), and the kept copies out of the picture
// that still throw shade (LAYER_KEPT, none yet: the main scene has them).
Texture2D<float2> see_through_alpha : register(t1, space12);  // the nearest layer's, by the add-on's own draw (see_through_layer.hlsli); y: a draw the rays don't have
RWTexture2D<float4> see_through : register(u0, space12);      // the layers' light, what they let through; -1: no answer, the game's own picture stays
// The nearest layer's own for the denoiser, whatever its alpha; no number of the frame's is in them.
RWTexture2D<float4> see_through_diffuse : register(u1, space12);
RWTexture2D<float4> see_through_specular : register(u2, space12);
RWTexture2D<float4> see_through_normal : register(u3, space12);  // w: the linear roughness, a mirror's 0
RWTexture2D<float> see_through_distance : register(u4, space12);  // metres along its reflection (RrHitDistanceWithoutRay's where none is asked)
static const uint LAYER_DRAWN = 0x01u;
static const uint LAYER_KEPT = 0x02u;

// The layers' numbers stand at path ids of their own (rt_scene.hlsli Random): 64 + the layer. What a light's ray meets on its way: a new number
// for each, 64 a ray and 4 rays a layer, behind DIM_PATH_ROULETTE's paths.
static const uint LAYER_PATHS = 64u;
static const uint DIM_LAYER_SHADE = DIM_PATH_ROULETTE + 2048u;
// The one path that goes on from all of a pixel's layers, and the number that says whether it does.
static const uint MOST_LAYERS = 8u;  // whatever the request says (see_through_layers)
static const uint LAYERS_PATH = LAYER_PATHS + MOST_LAYERS;
static const uint DIM_LAYERS_ROULETTE = DIM_PATH_RELEARN + (LAYERS_PATH + 1u) * 32u;
static const float LAYERS_ROULETTE = 0.1f;  // [NV: scene_raytracing_raygen.glsl:79-81, the first bounce's]

struct Layer {
  SurfacePoint place;
  HitMaterial material;
  uint record_flags;
  float ray_t;
};

Layer ReadLayer(uint instance_index, uint record_index, uint primitive, float2 barycentrics, float3x4 object_to_world, float ray_t, float3 direction, float width) {
  Layer layer;
  layers_asked = true;
  layer.place = HitSurfacePoint(record_index, primitive, barycentrics, object_to_world, direction);
  layer.material = ReadHitMaterial(instance_index, record_index, primitive, barycentrics, (float3x3)object_to_world, layer.place, direction, width, ray_t, false);
  layers_asked = false;
  layer.record_flags = records[record_index].z >> 16;
  layer.ray_t = ray_t;
  return layer;
}
#define READ_CANDIDATE(query, direction, width)                                                                                                    \
  ReadLayer((query).CandidateInstanceIndex(), (query).CandidateInstanceID() + (query).CandidateGeometryIndex(), (query).CandidatePrimitiveIndex(), \
            (query).CandidateTriangleBarycentrics(), (query).CandidateObjectToWorld3x4(), (query).CandidateTriangleRayT(), (direction), (width))

// Whether the game draws the leaf there: its alpha is no 0 [NV: raytracing_closest_hit_common_inc.glsl:1021-1029] and its own cuts leave it. What
// cannot be read (yet) counts as drawn, so that its pixel gets no answer in place of a hole.
bool LayerThere(HitMaterial material) { return !material.layer_known || (material.layer_alpha >= 1.f / 255.f && material.layer_left >= 0.f); }

// The nearest layer from `start` to `end` on the camera's ray. Every candidate is asked; its instance says which of its sides the game draws, as the
// game's rasterizer (rt_layer_scene.hpp Build) [NV: godot_nvidia 49a825d render_raytracing.cpp:5024-5038].
bool NextLayer(float3 camera, float3 direction, float start, float end, float cone, out Layer nearest) {
  nearest = (Layer)0;
  RayDesc ray;
  ray.Origin = camera;
  ray.Direction = direction;
  ray.TMin = start;
  ray.TMax = end;
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(see_through_scene, RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN, ray);
  while (query.Proceed()) {
    const Layer layer = READ_CANDIDATE(query, direction, cone * query.CandidateTriangleRayT());
    // Grass that is seen edge-on: the game's cut for its camera alone.
    if (!LayerThere(layer.material) || layer.material.layer_edge < 0.f) continue;
    nearest = layer;
    query.CommitNonOpaqueTriangleHit();
  }
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

static uint2 layer_pixel;
static uint layer_number;
static uint layer_ray;

// rt_path.hlsli's NEE_OCCLUDED here. The rays of a layer's light ask the scene without its blended leaves, then the layers' own scene for them:
// each stops the light with a chance of its alpha, else it tints it (`layers_left`) [NV: raytracing_shadow_query_inc.glsl:34-66, whose one scene
// holds both; ours is the last frame's until the frame's end].
bool LayerOccluded(float3 origin, float3 direction, float range, uint instances, float t_min) {
  layers_left = 1.f;
  if (!layer_lit) return Occluded(origin, direction, range, instances, t_min);
  const uint own_flags = scene_ray_flags;
  scene_ray_flags = RAY_FLAG_FORCE_NON_OPAQUE;  // a micromap would answer for a leaf that is to be passed over
  blended_passed = true;
  const bool blocked = Occluded(origin, direction, range, instances, t_min);
  blended_passed = false;
  scene_ray_flags = own_flags;
  if (blocked) return true;
  const uint first = DIM_LAYER_SHADE + layer_number * 256u + min(layer_ray++, 3u) * 64u;
  uint met = 0u;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  // Grass has each blade twice, a copy for each side: from any direction one of them faces the ray.
  query.TraceRayInline(see_through_scene, RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN | LAYER_KEPT, ray);
  while (query.Proceed()) {
    const Layer layer = READ_CANDIDATE(query, direction, 0.f);  // the finest mip, as hers
    if (!layer.material.layer_known || !LayerThere(layer.material)) continue;  // no shadow of what cannot be read [NV: :45-49]
    const float alpha = saturate(layer.material.layer_alpha);
    if (Random(uint4(layer_pixel, frame, first + min(met++, 63u))) < alpha) {
      query.CommitNonOpaqueTriangleHit();
    } else {
      layers_left *= lerp(1.f, layer.material.surface.base_colour, alpha);
    }
  }
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// The way on that a layer offers; one of all is kept, each by its weight's share [NV: scene_raytracing_raygen.glsl:48-77].
struct LayerWay {
  float3 weight;    // what the picture keeps of the light that comes by it
  float strength;   // the weight's strongest channel; 0: no way yet
  float3 position;  // the layer's
  float3 origin;
  float3 direction;
  float3 sky;  // the sky's share there (SkyCalibration)
  PathCone cone;
};

// How far the reflection of a layer goes that the denoiser must follow, as the other surfaces' guide [NV: vk_gltf_renderer gltf_pathtrace.slang:420-425,
// :553-558]: 65504 into the sky, 0 where it would go into the layer's own triangle.
float MirroredDistance(float3 origin, float3 direction, float3 face) {
  if (dot(direction, face) <= 0.f) return 0.f;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  TRACE_SURFACE(query, ray)
  return (query.CommittedStatus() != COMMITTED_NOTHING) ? query.CommittedRayT() : SKY_HIT_DISTANCE;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float2 drawn = see_through_alpha[id.xy];
  if (drawn.x == 0.f || drawn.y != 0.f) {
    see_through[id.xy] = -1.f;
    return;
  }
  fade_pixel = id.xy;
  layer_pixel = id.xy;
  slot_unified = true;
  const float3 camera = Camera();
  const float2 at = float2(id.xy) + 0.5f;
  const float depth = late_depth[id.xy];
  const float3 direction = normalize(LatePlace(at, 0.5f) - camera);
  const float end = (depth <= 0.f || depth >= 1.f) ? 1.0e4f : length(LatePlace(at, depth) - camera);
  float3 light = 0.f;
  float through = 1.f;
  float start = 0.001f;
  uint layers = 0u;
  LayerWay way = (LayerWay)0;
  float strengths = 0.f;
  [loop]
  while (layers < min(see_through_layers, MOST_LAYERS) && through > 1.f / 256.f && start < end) {
    PathCone cone = CameraCone();
    Layer layer;
    if (!NextLayer(camera, direction, start, end, cone.angle, layer)) break;
    if (!layer.material.layer_known) {
      see_through[id.xy] = -1.f;
      return;
    }
    ConeReaches(layer.ray_t, cone);
#if defined(PATH_FIREFLY)
    path_place.pixel = id.xy;
    path_place.cone = cone;
#endif
    const float alpha = saturate(layer.material.layer_alpha);
    BendHitNormal(layer.material, -direction);
    const MaterialSlot slot = SlotOf(layer.material, layer.record_flags, -direction);
    const float3 surface = LeavingOrigin(layer.place.position, layer.place.face_normal, layer.place.error_scale);
    const float3 behind = LeavingOrigin(layer.place.position, -layer.place.face_normal, layer.place.error_scale);
    layer_lit = true;
    layer_number = layers;
    layer_ray = 0u;
    float3 lit = UnseenLight(surface, behind, slot, -direction, uint4(id.xy, frame, DIM_PATH_LIGHTS + (LAYER_PATHS + layers) * 32u));
    layer_lit = false;
    // Where the paths bring no sky the ground has the game's ambient light, and so has a layer.
    if ((path_flags & PATH_AMBIENT) == 0u) lit += slot.front * AmbientAt(slot.normal) + slot.back * AmbientAt(-slot.normal);
    light += through * alpha * ThroughFog(lit, camera, layer.place.position);
    if (layers == 0u) {
      const float3 specular = RrSpecularAlbedo(slot.f0, slot.roughness, dot(slot.normal, direction));
      see_through_diffuse[id.xy] = float4(RrDiffuseAlbedo(slot.base, specular), 1.f);
      see_through_specular[id.xy] = float4(specular, 1.f);
      see_through_normal[id.xy] = float4(slot.normal, slot.mirror ? 0.f : slot.roughness);
      see_through_distance[id.xy] =
          (slot.roughness < 0.25f) ? MirroredDistance(surface, reflect(direction, slot.normal), layer.place.face_normal) : RrHitDistanceWithoutRay(slot.roughness);
    }
    // A layer sends the path on with a chance of its alpha, so its weight has none [NV: raytracing_closest_hit_common_inc.glsl:907-912].
    const uint numbers = (LAYER_PATHS + layers) * 32u;
    if ((path_flags & PATH_TRACING) != 0u && Random(uint4(id.xy, frame, DIM_PATH_RELEARN + numbers)) < alpha) {
      const float3 random = float3(Random(uint4(id.xy, frame, DIM_PATH_THROUGH + numbers)), Random(uint4(id.xy, frame, DIM_PATH_DIRECTION + numbers)),
                                   Random(uint4(id.xy, frame, DIM_PATH_DIRECTION + numbers + 1u)));
      float3 next;
      float density;
      float side_share;
      bool mirrored;
      const float3 kept = SlotDraw(slot, -direction, random, next, density, side_share, mirrored);
      const float3 weight = through * FogBetween(camera, layer.place.position, true).left * kept;
      const float strength = max(weight.x, max(weight.y, weight.z));
      if (strength > 1.0e-6f) {
        strengths += strength;
        if (way.strength == 0.f || Random(uint4(id.xy, frame, DIM_PATH_RELEARN + numbers + 1u)) < strength / strengths) {
          way.weight = weight;
          way.strength = strength;
          way.position = layer.place.position;
          way.origin = SlotBehind(slot.kind, slot.normal, slot.face, next) ? behind : surface;
          way.direction = next;
          way.sky = mirrored ? 1.f : SkyCalibration((dot(next, slot.normal) < 0.f) ? -slot.normal : slot.normal);
          way.cone = ScatteredCone(cone, mirrored ? 1.0e30f : density, (random.x >= slot.matte) ? slot.roughness : 1.f, side_share);
        }
      }
    }
    through *= 1.f - alpha;
    start = asfloat(asuint(layer.ray_t) + 1u);
    ++layers;
  }
  if (way.strength > 0.f) {
    // [NV: scene_raytracing_raygen.glsl:79-96, :340-394]
    way.weight *= strengths / way.strength;
    const float survival = strengths / LAYERS_ROULETTE;
    if (survival >= 1.f || Random(uint4(id.xy, frame, DIM_LAYERS_ROULETTE)) < survival) {
      way.weight /= min(survival, 1.f);
      slot_unified = false;  // the hits of the Light Bounce's paths
      path_start = way.cone;
      float first_distance;
      float3 first_normal;
      const float3 arriving = PathRadiance(way.origin, way.direction, 1.0e4f, 0.f, way.sky, id.xy, LAYERS_PATH, true, SHORT_GO_ON(true) first_distance, first_normal);
      light += way.weight * ((first_distance < 1.0e29f) ? ThroughFog(arriving, way.position, way.position + way.direction * first_distance) : arriving);
    }
  }
  see_through[id.xy] = (layers == 0u) ? -1.f : float4(light, through);
}
