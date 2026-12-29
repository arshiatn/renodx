/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module's lab kernel (tests only: build.ps1 compiles it with RENODX_TW_PATH_PROBE_BUILD; the
// host's probe frame runs it with RENODX_TW_PT_BRIDGE, rt_d3d12.hpp): RTXDI ReSTIR PT's bridge (rt_rtxdi_pt_bridge.hlsli)
// outside the module's passes (b_u3d_1215 13.16 G-3, G-4), at each bounce texel's render pixel (TexelSurface's, so the
// module's own at a bounce scale of 1). NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License) from build\downloads; this
// software contains source code provided by NVIDIA Corporation.
// The identity shift (-D PT_LAB_IDENTITY, always): one initial path a texel with the scene's light, then
//   RTXDI_ComputeHybridShift of its reservoir onto its own surface, evaluated as the temporal pass does
//   (PT\TemporalResampling.hlsli:228-245, :297-317), and once more as onto a last frame with this frame's eye
//   (isPrevFrame: the same path, so the same bits). The known answer is the stored target and Jacobian 1 (RTXDI_DEBUG's
//   retrace, PT\TemporalResampling.hlsli:270-288) within R-1947's bounds (rt_pt_identity.hlsli), the error scales from the
//   triangles' own corners. The bounce: r the path's bits (below), under 0 where the path is over the bound that rounds its
//   vertex at the points' own size (printed only), g the target's largest relative error over its bound, b |Jacobian - 1|
//   over its bound, a IdentityZeroReason's answer. A lost target (IDENTITY_LOST) is over its bound, so a FAIL, unless its
//   visibility ray alone took it, that ray lies no further from the one the path DREW than the rounding of the vertex turns it
//   (IdentityTurn: about 1e-7 rad to the sky, 1e-5 rad to a point), and the drawn one is open: then g is the target's before
//   that ray. In a few of a million paths an edge lies between the two; RTXDI's FullSample loses such samples too. The drawn
//   ray goes through the same start, mask and reach, so a wrong one of these still fails, and so does a wrong direction.
// Parameters: RTXDI's defaults (spec:rtxdi-lib@b67f61c:Source/ReSTIRPT.cpp; GetDefaultReSTIRPTReconnectionParameters :53-64;
// the hybrid shift's from the initial sampling's :66-73), numInitialSamples 1 (FullSample Medium, UserInterface.cpp:397),
// maxBounceDepth = PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 3) and maxRcVertexLength one more (the bridge's unit rule,
// [OURS] 25; FullSample UserInterface.cpp:396, :2274-2284). Seeds: RTXDI's per-pass seeds
// (Utils\RandomSamplerPerPassSeeds.hlsli:30-31), the texel and the frame (FullSample PT\GenerateInitialSamples.hlsl:62), a
// ray's index on the frame lane.
#define PT_REACH RTXDI_MAX_FLOAT32
#define PT_EYE GlobalPlace(Camera())
#define PT_MINIMUM_THROUGHPUT ((float)((probe_mode >> 27) & 15u) * 0.01f)
#define PT_ROULETTE_CONTINUE (((probe_mode >> 31) != 0u) ? 0.8f : 1.f)
// -D PT_LAB_SKY_ELSEWHERE: something else brings the first surface's sky; what a path's surfaces keep of the sky goes back all the same.
#if defined(PT_LAB_SKY_ELSEWHERE)
#define PT_FIRST_SKY false
#else
#define PT_FIRST_SKY true  // the first ray's sky too goes back onto its own surface
#endif
#define PT_AMBIENT_SKY true
#define PT_SKY_READ true
// -D PT_LAB_SHINE: every surface with F0 0.04; its shine's paths go back onto their own surface too.
#if defined(PT_LAB_SHINE)
#define PT_SHINE_ON true
#else
#define PT_SHINE_ON false
#endif
#define PT_GUIDE_F0(pixel) float3(0.2314f, 0.2314f, 0.2314f)
#define PT_MIRROR_BOUNCES 1u
#define PT_TORCH_TRIES 4u
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_fade_number.hlsli"
#include "Rtxdi/PT/InitialSampling.hlsli"
#include "Rtxdi/PT/HybridShift.hlsli"
#include "./rt_pt_identity.hlsli"

// A path's bits in r: bits 0-1 its class (0 no path, 1 rcVertexLength 2, 2 rcVertexLength > 2: the replays,
// PT\HybridShift.hlsli:54-57, 3 ending at an NEE light sample, :113-118).
static const uint IDENTITY_SEGMENT = 4u;   // reconnects across a segment recorded from a traced ray; a path of class 3: its light is the picked sky
static const uint IDENTITY_SKY = 8u;       // reconnects to the sky's vertex; a path of class 3: its light is a lamp
// Both, past the first surface: the kept sky has another chance in the map than when it was drawn (its direction fell into the texel beside).
static const uint IDENTITY_SECOND = 16u;   // the shift as onto the last frame gave other bits
static const uint IDENTITY_LOST = 32u;     // its target is 0
static const uint IDENTITY_ZERO = 64u;     // its Jacobian is 0
static const uint IDENTITY_WIDE = 128u;    // a bound over 0.5: that number is not judged
static const uint IDENTITY_TIER = 256u;    // both bounds under 4.8e-4 (what the 2^-10 control must fail)
static const uint IDENTITY_COLOUR = 512u;  // the primary's base colour is under 0.99 in a channel
static const uint IDENTITY_POINT = 1024u;  // over R-1947's version 2.1, whose scales know the points alone (printed only)

// IdentityErrorScale at a surface point: a 2 mm ray finds its triangle, whose corners are read here.
float ErrorScaleAt(float3 position, float3 normal) {
  RayDesc ray;
  ray.Origin = position + normal * 0.001f;
  ray.Direction = -normal;
  ray.TMin = 0.f;
  ray.TMax = 0.002f;
  TRACE_SURFACE(query, ray)
  if (query.CommittedStatus() == COMMITTED_NOTHING || HIT_CARD(query) != NO_CARD) return IdentityExtent(position);
  float3 v0;
  float3 v1;
  float3 v2;
  TriangleCorners(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), v0, v1, v2);
  return IdentityErrorScale(position, v0, v1, v2, (float3x3)query.CommittedObjectToWorld3x4());
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  probe_running = true;  // ProbeKind(): the probe mode's kind (the furnace's, PATH_BOUNCES's reference depth)
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(min(id.xy * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)), false);
  const float3 colour = PtLobeColour(surface);
  if (!RAB_IsSurfaceValid(surface) || !any(colour > 0.f)) {
    bounce[id.xy] = 0.f;
    return;
  }
  RTXDI_PTInitialSamplingParameters initial = (RTXDI_PTInitialSamplingParameters)0;
  initial.numInitialSamples = 1u;
  initial.maxBounceDepth = PT_MAX_BOUNCE_DEPTH;
  initial.maxRcVertexLength = initial.maxBounceDepth + 1u;
  RTXDI_PTReconnectionParameters reconnection = (RTXDI_PTReconnectionParameters)0;
  reconnection.minConnectionFootprint = 0.02f;
  reconnection.minConnectionFootprintSigma = 0.2f;
  reconnection.minPdfRoughness = 0.1f;
  reconnection.minPdfRoughnessSigma = 0.01f;
  reconnection.roughnessThreshold = 0.1f;
  reconnection.distanceThreshold = 0.f;
  reconnection.reconnectionMode = RTXDI_RESTIRPT_RECONNECTION_MODE_FOOTPRINT;
  RTXDI_PTInitialSamplingRuntimeParameters runtime = RTXDI_EmptyPTInitialSamplingRuntimeParameters();
  runtime.cameraPos = PT_EYE;
  runtime.prevCameraPos = PT_EYE;
  runtime.prevPrevCameraPos = PT_EYE;
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  const RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
      id.xy, frame, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
  RTXDI_PTReservoir reservoir = GenerateInitialSamples(initial, runtime, reconnection, random, surface, user_data);
  if (!(reservoir.weightSum > 0.f) || !any(reservoir.targetFunction > 0.f)) {
    bounce[id.xy] = 0.f;
    return;
  }
#if defined(MUTANT_IDENT_1E3)
  reservoir.partialJacobian *= 1.f + 1.f / 1024.f;
#endif
  RTXDI_PTHybridShiftPerFrameParameters per_frame = (RTXDI_PTHybridShiftPerFrameParameters)0;
  per_frame.maxBounceDepth = initial.maxBounceDepth;
  per_frame.maxRcVertexLength = initial.maxRcVertexLength;
  RTXDI_PTHybridShiftRuntimeParameters shift_runtime = (RTXDI_PTHybridShiftRuntimeParameters)0;
  shift_runtime.cameraPos = PT_EYE;
  shift_runtime.prevCameraPos = PT_EYE;
  shift_runtime.prevPrevCameraPos = PT_EYE;
  const bool to_light = RTXDI_ConnectsToNeeLight(reservoir);
  const bool reconnects = !(reservoir.rcVertexLength > reservoir.pathLength) && !to_light;
  RAB_Surface receiver = surface;  // the first shift's: the surface the path reconnects from
  float3 targets[2];
  float jacobians[2];
  bool blocked = false;     // the visibility ray alone took the first shift's target
  float3 unblocked = 0.f;   // that target before the ray
  float3 shift_ray = 0.f;   // the ray's direction
  [unroll]
  for (uint pass = 0u; pass < 2u; ++pass) {
    RAB_Surface shifted = surface;
    RTXDI_PTReservoir neighbour = reservoir;
    shift_runtime.isPrevFrame = pass == 1u;
    RAB_PathTracerUserDataSetPathType(user_data, RTXDI_PTPathTraceInvocationType_Temporal);
    RTXDI_ComputeHybridShift(shifted, neighbour, per_frame, shift_runtime, reconnection, targets[pass], jacobians[pass], user_data);
    if (reconnects) {
      precise const float3 shifted_target = targets[pass] * RAB_GetPTSampleTargetPdfForSurface(neighbour.translatedWorldPosition, neighbour.radiance, shifted);
      targets[pass] = shifted_target;
      if (any(targets[pass] > 0.f)) targets[pass] *= PtVertexVisible(shifted, neighbour.translatedWorldPosition, neighbour.worldNormal) ? 1.f : 0.f;
#if defined(MUTANT_VERTEX_RAY_LOST)
      targets[pass] = 0.f;  // tests only: every vertex ray said blocked
#endif
      if (pass == 0u) {
        blocked = any(shifted_target > 0.f) && !any(targets[pass] > 0.f);
        unblocked = shifted_target;
        shift_ray = pt_asked_direction;
      }
    }
    if (pass == 0u) receiver = shifted;
  }
#if defined(MUTANT_IDENT_1E3)
  targets[0] *= 1.f + 1.f / 1024.f;
  targets[1] *= 1.f + 1.f / 1024.f;
#endif
  uint bits = to_light ? 3u : ((reservoir.rcVertexLength > 2u) ? 2u : 1u);
  // The bound that counts, the two printed beside it (the vertex rounded at the points' size; R-1947's version 2.1), and
  // the shift's four tests.
  IdentityBound bound = {IDENTITY_PLAIN, IDENTITY_PLAIN};
  IdentityBound narrow_bound = bound;
  IdentityBound point_bound = bound;
  float zero_reason = (jacobians[0] == 0.f) ? 1000.f : 0.f;
  bool drawn_open = false;
#if defined(PT_LAB_IDENTITY_RAW)
  float raw_cosine = 0.f;
#endif
  if (reconnects) {
    const float3 to_vertex = reservoir.translatedWorldPosition - RAB_GetSurfaceWorldPos(receiver);
    const float segment = length(to_vertex);
    const float3 direction = to_vertex / segment;
    const float cosine_vertex = saturate(-dot(reservoir.worldNormal, direction));
    const float cosine_receiver = abs(dot(receiver.normal, direction));
#if defined(PT_LAB_IDENTITY_RAW)
    raw_cosine = cosine_receiver;
#endif
    const float extent = IdentityExtent(receiver.position);
    const float start_scale = ErrorScaleAt(receiver.position, receiver.normal);
    // The library keeps places global (GlobalPlace), the scene lies around the eye: rounded at the one, traced at the other.
    const float vertex_scale = max(max(extent, IdentityExtent(reservoir.translatedWorldPosition)), ErrorScaleAt(EyePlace(reservoir.translatedWorldPosition), reservoir.worldNormal));
    if (segment >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE) {
      bits |= IDENTITY_SKY;
      bound = IdentitySkyBound(cosine_receiver);
    } else if (reservoir.rcVertexLength > 2u) {
      bits |= IDENTITY_SEGMENT;
      const float farthest = max(extent, IdentityExtent(reservoir.translatedWorldPosition));
      bound = IdentitySegmentBound(segment, cosine_receiver, cosine_vertex, start_scale, vertex_scale);
      narrow_bound = IdentitySegmentBound(segment, cosine_receiver, cosine_vertex, start_scale, farthest);
      point_bound = IdentitySegmentBound(segment, cosine_receiver, cosine_vertex, extent, farthest);
    }
    // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/HybridShift.hlsli:31-78 (the threshold and the replay's term from the
    // library's own context, in a third evaluation), :151-153 and :184-226 (the tests).
    RTXDI_PathTracerRandomContext replay = (RTXDI_PathTracerRandomContext)0;
    replay.replayRandomSamplerState = RTXDI_CreateRandomSamplerFromDirectSeed(reservoir.randomSeed, reservoir.randomIndex);
    shift_runtime.isPrevFrame = false;
    RTXDI_PathTracerContext<RTXDI_HybridShiftPathTracerContext> context =
        InitializePathTracerContext(per_frame, shift_runtime, reconnection, reservoir, surface, replay);
    RAB_Surface replayed = surface;
    float3 prefix = 1.f;
    if (reservoir.rcVertexLength > 2u) RandomReplay(context, reservoir, replayed, replay, prefix, user_data);
    if (blocked) {
      // As the initial path kept it: drawn again from the replay's sampler it is a last digit off, enough for some of these.
      pt_drawn_direction = pt_drawn_rays[min((uint)reservoir.rcVertexLength, 15u)];
      drawn_open = length(shift_ray - pt_drawn_direction) <= IdentityTurn(segment, start_scale, vertex_scale)
                   && PtVertexVisible(replayed, reservoir.translatedWorldPosition, reservoir.worldNormal);
    }
    const float scatter_pdf = RAB_SurfaceEvaluateBrdfPdf(receiver, direction);
    const float before_term = context.GetCheckPreRcInverseGeoTerm();
    const bool3 live = bool3(true, before_term > 0.f, reservoir.rcVertexLength < reservoir.pathLength);
    const float3 ratios = float3(segment * segment / (abs(dot(reservoir.worldNormal, direction)) * scatter_pdf), before_term / scatter_pdf,
                                 segment * segment / (cosine_receiver * reservoir.rcWiPdf)) / context.GetFootprintThreshold();
    zero_reason = IdentityZeroReason(jacobians[0], ratios, live, (live.z && scatter_pdf > context.GetPdfThreshold()) || cosine_vertex == 0.f,
                                     cosine_receiver, cosine_vertex, bound);
  }
  if (any(asuint(targets[0]) != asuint(targets[1])) || asuint(jacobians[0]) != asuint(jacobians[1])) bits |= IDENTITY_SECOND;
  if (!any(targets[0] > 0.f)) bits |= IDENTITY_LOST;
  if (jacobians[0] == 0.f) bits |= IDENTITY_ZERO;
  if (!(max(bound.target, bound.jacobian) <= 0.5f)) bits |= IDENTITY_WIDE;
  if (max(bound.target, bound.jacobian) < 4.8e-4f) bits |= IDENTITY_TIER;
  if (any(colour < 0.99f)) bits |= IDENTITY_COLOUR;
  const float3 relative = abs((drawn_open ? unblocked : targets[0]) - reservoir.targetFunction) / max(reservoir.targetFunction, 1e-30f);
  const float2 error = float2(max(relative.r, max(relative.g, relative.b)), abs(jacobians[0] - 1.f));
  const bool segment_judged = (bits & (IDENTITY_SEGMENT | IDENTITY_ZERO)) == IDENTITY_SEGMENT;
  if (segment_judged && any(error > float2(point_bound.target, point_bound.jacobian))) bits |= IDENTITY_POINT;
  const bool over_narrow = segment_judged && any(error > float2(narrow_bound.target, narrow_bound.jacobian));
  if (to_light) {
    const uint light = RTXDI_SampledLightData_GetLightIndex(RTXDI_GetSampledLightData(reservoir));
    if (light != PT_SUN_LIGHT) bits |= (light == PT_PICKED_SKY) ? IDENTITY_SEGMENT : IDENTITY_SKY;
  } else if (reservoir.rcVertexLength > 2u && (bits & IDENTITY_SKY) != 0u
             && PtSkyChance(PtSkyVertexDirection(reservoir.translatedWorldPosition, receiver)) != pt_drawn_chance) {
    bits |= IDENTITY_SEGMENT;
  }
  bounce[id.xy] = float4(over_narrow ? -(float)bits : (float)bits,
                         min(float3(error / float2(bound.target, bound.jacobian), zero_reason), 6.0e4f));
#if defined(PT_LAB_IDENTITY_RAW)
  bounce[id.xy] = float4((float)bits, error, raw_cosine);  // test\tw_rt_pt, part sky: the errors themselves
#endif
}
