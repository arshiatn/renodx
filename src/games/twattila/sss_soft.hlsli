/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SSS_SOFT_HLSLI_
#define SRC_GAMES_TWATTILA_SSS_SOFT_HLSLI_

// Screen-space shadows' Softer Away from the Caster, the two steps on the sun's disk around a pixel (sss_soft.cs_5_0.hlsl).
// The includer defines first, each at an int2 pixel: SSS_SOFT_DISTANCE(pixel) the surface's distance (X30's
// 1 / (A - depth), A the depth at infinity: in proportion to the view depth), SSS_SOFT_PENUMBRA(pixel) its penumbra radius in
// render pixels (the march's: its caster's distance x tan(half the sun's disk), 0 without a caster) and
// SSS_SOFT_OCCLUSION(pixel) the occlusion. The pattern stays the same every frame.
#ifdef SSS_SOFT_PCSS
// Attila's (sss_soft_pcss.cs_5_0.hlsl): percentage-closer soft shadows in the paper's whole form [REF: R. Fernando,
// "Percentage-Closer Soft Shadows", NVIDIA 2005, section 3: a blocker search averaging the blockers, the penumbra from
// the receiver's depth less that average, a filter that wide, all in the shadow map (the light's space); section 4: 36
// samples for the search, 64 for the filter; the paper's shader (shadow_PCSS.fx): the map in the light's view
// (ShadowViewProjXf, :300-314), a blocker only nearer the light than the receiver (findBlocker :379), no blocker = lit, no
// filter; equal weights; off the map clamped to its edge (its sampler, :250-251). NVIDIA's PCSS whitepaper (K. Myers,
// R. Fernando, L. Bavoil 2008) p.7-10: the samples on Poisson disks, no rotation; its listed shader compares each sample
// with the receiver's own depth (p.10), and its "Ideas for Improvement" (p.8-9) each filter sample with the receiver's
// plane there (its depth along the local gradient, Schuler 2006)]. The disks: test/tw_sss_pcss/poisson_disks.py (the first
// point (0, 0), as the paper's shader's grids hold offset 0).
// On the screen after Bend's march, which has no shadow map: a disk point is an offset across the light in the light's
// view (the map's texel), moved along the light onto the receiver's plane (from the depth, sss_view.hlsli) and drawn on
// the screen; the march at the surface there (t1 the occlusion, t2 its caster's gap as a penumbra) is the map's texel:
// its compare at that surface's own depth (step 3: the whitepaper's plane form, which the march forces), and its caster's
// depth (step 1, compared with the receiver's as the paper's shader does).
// The light's view: a left-handed lookAt (D3DX's: z the light's travel, x = cross(up, z), y = cross(z, x)) of the world
// sun, mapped to view space. [OURS, forced: a sun has no lamp object to give the view its up: world y (Attila's up), world
// z within 2.6 degrees of the zenith, where lookAt is singular.]
// Same surface = NVIDIA's screen-space test: NRD's geometry weight [REF: NVIDIA NRD, Common.hlsli
// GetGeometryWeightParams / ApplyGeometryWeightLast, ComputeNonExponentialWeight: SmoothStep(1, 0, |N.(Xs - X)| / (0.02 x
// the frustum's size at X)), planeDistanceSensitivity 0.02 (NRDSettings.h), frustum size min(W, H) / (0.5 H P11) x z
// (Sigma.cpp)], each tap weighted by it in both steps and the centre's weight 1, as NRD's filters: the screen holds only
// the surfaces facing the eye, so a tap off the receiver's plane is another surface, not the map's texel there.
// The includer also gives ViewPosition / ViewNormal (sss_view.hlsli), SunDirection (sss_sun.hlsli) and camera_VS_PS's
// projection, view_projection and inv_projection.
// [OURS, game-forced: the search reaches the penumbra's most (the march writes none wider). The clamp's effect is NVIDIA
// PCSS+'s fMaxClamp's (GFSDK_ShadowLib PCSSPenumbraParams: the penumbra stops growing; L8 K13: the same as clamping it
// after the blockers' average, at the receiver); its unit is ours: 32 render pixels at the receiver where fMaxClamp is a
// world-space blocker depth (default 1.0), as the march counts its reach in pixels (L8 question 2). A blocker's gap is
// the march's, to its first shadowing sample: a shadow map holds the surface nearest the light (L8 question 3: the
// march's last shadowing sample would be the nearer form). A receiver edge-on to the sun (|normal . light| at most 1e-3)
// keeps the march's value: the move along the light onto its plane divides by normal . light.] A tap whose plane point
// lies off the screen or behind the camera counts nothing (SssSoftPlaneTap: NRD's IsInScreenNearest).
static const int SSS_SOFT_SEARCH_TAPS = 36;
static const int SSS_SOFT_FILTER_TAPS = 64;
static const float2 SSS_SOFT_SEARCH_DISK[SSS_SOFT_SEARCH_TAPS] = {
  float2(0.00000000f, 0.00000000f), float2(-0.83883740f, -0.10162520f), float2(0.39843576f, 0.75307096f), float2(0.51235953f, -0.68246510f),
  float2(-0.31027263f, -0.71631682f), float2(-0.49908384f, 0.63430735f), float2(0.85465739f, 0.05749943f), float2(-0.05446231f, 0.91279497f),
  float2(0.41657421f, 0.26020396f), float2(0.06505459f, -0.45017013f), float2(-0.07239882f, 0.45638583f), float2(-0.43193132f, 0.15637645f),
  float2(-0.72124342f, -0.55140802f), float2(0.46307400f, -0.24884867f), float2(0.08724830f, -0.91854348f), float2(0.79163607f, 0.48068776f),
  float2(-0.85077195f, 0.33425636f), float2(-0.38834541f, -0.27170868f), float2(0.83941302f, -0.40443418f), float2(0.56988151f, 0.02160212f),
  float2(0.24098403f, 0.49636094f), float2(0.23684455f, -0.66465991f), float2(-0.33105114f, 0.85958282f), float2(0.26173964f, -0.05939969f),
  float2(-0.57307084f, -0.07036403f), float2(0.51045948f, 0.50922727f), float2(-0.58188175f, 0.37596595f), float2(-0.11904694f, -0.26062068f),
  float2(0.15051558f, 0.23670132f), float2(-0.04965384f, -0.69617809f), float2(-0.16757040f, 0.21164375f), float2(-0.56085956f, -0.76358144f),
  float2(-0.17353805f, -0.93062104f), float2(0.12867755f, 0.72296425f), float2(-0.25835743f, -0.04172519f), float2(-0.32842427f, 0.44228662f),
};
static const float2 SSS_SOFT_FILTER_DISK[SSS_SOFT_FILTER_TAPS] = {
  float2(0.00000000f, 0.00000000f), float2(0.79331928f, -0.24442152f), float2(-0.74062172f, -0.41611422f), float2(0.28618652f, 0.79394868f),
  float2(-0.56785828f, 0.64553555f), float2(0.14454945f, -0.78061055f), float2(-0.83535490f, 0.13850809f), float2(0.69055250f, 0.38173961f),
  float2(-0.37663171f, -0.81828341f), float2(-0.10113327f, 0.49650628f), float2(-0.28950758f, -0.32422959f), float2(0.36220349f, -0.36233327f),
  float2(-0.20292634f, 0.89888546f), float2(-0.39790364f, 0.20235862f), float2(0.41420774f, 0.07492703f), float2(0.65477126f, -0.66232202f),
  float2(0.25328708f, 0.41642521f), float2(0.90579721f, 0.08016011f), float2(-0.55822054f, -0.10268148f), float2(0.03250139f, -0.44754830f),
  float2(0.59147722f, 0.67888684f), float2(-0.92176834f, -0.16764834f), float2(-0.81108113f, 0.47203661f), float2(-0.65139804f, -0.68315256f),
  float2(0.42191080f, -0.82519890f), float2(-0.11052098f, -0.93140886f), float2(-0.16565129f, -0.64412583f), float2(0.23434344f, -0.11989462f),
  float2(0.02568180f, 0.74386182f), float2(-0.30345938f, -0.05470787f), float2(0.02536672f, 0.26337186f), float2(-0.37416796f, 0.46292782f),
  float2(-0.43732209f, -0.53357928f), float2(0.65540445f, -0.03766763f), float2(-0.60474592f, 0.33919103f), float2(0.59515333f, -0.39682074f),
  float2(0.33187698f, -0.59750430f), float2(0.83020589f, -0.47538253f), float2(-0.44209659f, 0.85174438f), float2(-0.08420066f, -0.21772196f),
  float2(0.11227430f, 0.95000315f), float2(-0.28308349f, 0.68340050f), float2(0.46274578f, 0.31257397f), float2(-0.17421559f, 0.15613171f),
  float2(-0.51590435f, -0.31764877f), float2(0.90926101f, 0.31598767f), float2(0.46461409f, -0.14487347f), float2(0.36901476f, 0.59431016f),
  float2(0.20264818f, 0.12716551f), float2(-0.62747632f, 0.09701789f), float2(0.72871120f, 0.18353542f), float2(0.77191593f, 0.58144955f),
  float2(-0.76002583f, -0.05491205f), float2(0.95605300f, -0.11986839f), float2(0.09349134f, 0.53975058f), float2(0.17603679f, -0.31077773f),
  float2(-0.24600737f, 0.32968297f), float2(0.08489884f, -0.95873495f), float2(0.47895117f, 0.83747201f), float2(-0.68509350f, -0.23611631f),
  float2(0.14542686f, -0.59078329f), float2(-0.15888246f, -0.46168991f), float2(0.52751708f, 0.49019391f), float2(-0.91553683f, 0.32042248f),
};

// The receiver at a pixel: its view position and plane (its normal facing the eye), the light (towards the sun) and the
// light view's two axes across it (the shadow map's plane), all in view space, how it faces the light, the view units a
// render pixel spans there as the march counts its radius (the same at every angle), NRD's geometry weight's parameters
// for its plane and its place on the screen.
struct SssSoftReceiver
{
  int2 pixel;
  float3 position;
  float3 normal;
  float3 light;
  float3 across;
  float3 along;
  float facing;
  float unit;
  float2 plane;
  float2 screen;
};

// A view position on the screen, in render pixels (relative: only differences are used, so the projection's jitter goes).
float2 SssSoftScreen(float3 position)
{
  const float4 clip = mul(float4(position, 1.f), projection);
  return clip.xy / clip.w * float2(0.5f, -0.5f) * g_sss_render_size;
}

// The view units a render pixel spans at a view position (the march's radius over its depth).
float SssSoftUnit(float3 position)
{
  return abs(position.z) / (0.5f * g_sss_render_size.y * projection._m11);
}

// A world direction in view space: sss_setup's light projection taken back (w 0: the inverse projection undoes the
// projection alone).
float3 SssSoftToView(float3 direction)
{
  return normalize(mul(mul(float4(direction, 0.f), view_projection), inv_projection).xyz);
}

SssSoftReceiver SssSoftReceiverAt(int2 pixel)
{
  SssSoftReceiver receiver;
  receiver.pixel = pixel;
  receiver.position = ViewPosition(pixel);
  receiver.normal = ViewNormal(pixel, receiver.position);
  // The light's view in world space (lookAt's axes), then in view space.
  const float3 travel = SunDirection();
  const float3 across = normalize(cross((abs(travel.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(0.f, 0.f, 1.f), travel));
  receiver.light = SssSoftToView(-travel);
  receiver.across = SssSoftToView(across);
  receiver.along = SssSoftToView(cross(travel, across));
  receiver.facing = dot(receiver.normal, receiver.light);
  receiver.unit = SssSoftUnit(receiver.position);
  // GetGeometryWeightParams(0.02, frustum size, X, N): 1 / (0.02 x the frustum's size), less N.X x that.
  receiver.plane.x = 1.f / (0.02f * min(g_sss_render_size.x, g_sss_render_size.y) * receiver.unit);
  receiver.plane.y = -(dot(receiver.normal, receiver.position) * receiver.plane.x);
  receiver.screen = SssSoftScreen(receiver.position);
  return receiver;
}

// A disk point of `radius` view units across the light from the receiver, moved along the light onto its plane: the pixel
// there, the view position of the surface it holds and that surface's NRD weight against the receiver's plane; 0 where
// the plane point lies off the screen or behind the camera (the receiver's own pixel read) [NV: NRD's IsInScreenNearest
// as a tap's weight, REBLUR_HitDistReconstruction.cs.hlsl:107: the screen holds no texel there. Clamped to the screen's
// edge as the paper's map is to its own (shadow_PCSS.fx :250-251) the edge pixel stood in for it and the long taps on a
// grazing sun blurred 1.5-1.7x the truth; SIGMA_Blur's MirrorUv did worse (2.8x); this form 1.03x, the paper's on a real
// map 1.03x (L8 K11 probe, S5 pole 0.5 degrees)].
int2 SssSoftPlaneTap(SssSoftReceiver receiver, int2 size, float2 disk, float radius, out float3 surface, out float weight)
{
  const float3 offset = radius * (disk.x * receiver.across + disk.y * receiver.along);
  const float3 on_plane = receiver.position + offset - receiver.light * (dot(receiver.normal, offset) / receiver.facing);
  // The offset clamped as floats first: no int conversion saturates or wraps past the other edge.
  const float2 moved = clamp(SssSoftScreen(on_plane) - receiver.screen, -float2(size), float2(size));
  const int2 landed = receiver.pixel + int2(round(moved));
  const bool seen = on_plane.z * receiver.position.z > 0.f && all(landed >= 0) && all(landed < size);
  const int2 tap = seen ? landed : receiver.pixel;
  surface = ViewPosition(tap);
  weight = seen ? smoothstep(1.f, 0.f, abs(dot(receiver.normal, surface) * receiver.plane.x + receiver.plane.y)) : 0.f;
  return tap;
}

// Steps 1 and 2: the blockers within the search disk (`most` render pixels at the receiver, across the light) and the
// penumbra their weighted average gives at the receiver, in render pixels there; 0 without a blocker. A tap's caster
// half-width in view units is its march radius x the units a pixel spans at its surface (its gap x tan(half the disk));
// less how much farther from the light that surface lies than the receiver x the tangent, it is (the receiver's depth -
// the blocker's) x the tangent: the paper's penumbra, the sun at infinity. A blocker only where that is above 0 (nearer
// the light than the receiver).
float SssSoftRadius(SssSoftReceiver receiver, int2 size, float most)
{
  float sum = 0.f;
  float weights = 0.f;
  [branch] if (abs(receiver.facing) > 1e-3f)
  {
    [unroll]
    for (int search = 0; search < SSS_SOFT_SEARCH_TAPS; ++search)
    {
      float3 surface;
      float weight;
      const int2 tap = SssSoftPlaneTap(receiver, size, SSS_SOFT_SEARCH_DISK[search], most * receiver.unit, surface, weight);
      const float tap_radius = SSS_SOFT_PENUMBRA(tap);
      const float blocker = tap_radius * SssSoftUnit(surface) - dot(receiver.position - surface, receiver.light) * g_sss_sun_tangent;
      if (tap_radius > 0.f && blocker > 0.f)
      {
        sum += weight * blocker;
        weights += weight;
      }
    }
  }
  return (weights > 0.f) ? sum / weights / receiver.unit : 0.f;
}

// Step 3: the occlusion over the filter disk of `radius` render pixels at the receiver (across the light, on its plane),
// each tap NRD-weighted; radius 0 (no blocker, Softness 0) or edge-on: the march's own (lit without a caster, as the
// paper's early out).
float SssSoftOcclusion(SssSoftReceiver receiver, int2 size, float radius)
{
  float occlusion = SSS_SOFT_OCCLUSION(receiver.pixel);
  [branch] if (radius > 0.f && abs(receiver.facing) > 1e-3f)
  {
    float sum = 0.f;
    float weights = 0.f;
    [unroll]
    for (int filter = 0; filter < SSS_SOFT_FILTER_TAPS; ++filter)
    {
      float3 surface;
      float weight;
      const int2 tap = SssSoftPlaneTap(receiver, size, SSS_SOFT_FILTER_DISK[filter], radius * receiver.unit, surface, weight);
      sum += weight * SSS_SOFT_OCCLUSION(tap);
      weights += weight;
    }
    // The first tap, the pixel itself, weighs 1.
    occlusion = sum / weights;
  }
  return occlusion;
}
#else
// The other add-ons' (they include sss_soft.cs_5_0.hlsl; parked, their bytes kept; Attila's is the form above).
// [REF, adapted: Fernando 2005, Percentage-Closer Soft Shadows, section 3: a search, the penumbra's width, then a filter
// with a kernel in proportion to it; section 4: 36 samples for the search and 64 for the filter there, to be changed with
// the light's size and the wanted quality.] [OURS: here on the screen, after the march, which already gave each shadowed
// pixel its penumbra from its own caster:
// - the search takes the widest penumbra that reaches the pixel, not the blockers' average: a lit pixel beside a shadow has
//   no caster of its own to average;
// - its second ring at half the radius: a ring finds only penumbras wider than its own distance;
// - 16 and 24 taps: pcss.hlsli's counts, not compared with the paper's 36 and 64; the pattern stands still, so fewer taps
//   show as steps, not as noise;
// - the tent, half the weight at the rim: all 24 taps spread as the radius grows along a shadow and the rim's move most, so
//   what they step onto changes the average less;
// - 2%: sss_blur.cs_5_0.hlsl's, so Softness and this stop at the same edges.]
static const int SSS_SOFT_SEARCH_TAPS = 16;  // two rings of 8: at the most radius and half of it
static const int SSS_SOFT_DISC_TAPS = 24;
static const float SSS_SOFT_GOLDEN_ANGLE = 2.39996323f;

// The largest radius whose penumbra reaches `pixel` (at `center_distance`; it may lie in the penumbra of a shadow next to
// it): its own or that of a tap around it, within `most` render pixels.
float SssSoftRadius(int2 pixel, int2 size, float center_distance, float most)
{
  const float same_surface = 0.02f * center_distance;
  float radius = SSS_SOFT_PENUMBRA(pixel);
  [unroll]
  for (int search = 0; search < SSS_SOFT_SEARCH_TAPS; ++search)
  {
    const float angle = (float)search * (6.28318530f / 8.f) + ((search >= 8) ? 0.39269908f : 0.f);
    const float reach = most * ((search >= 8) ? 0.5f : 1.f);
    const int2 tap = clamp(pixel + int2(round(float2(cos(angle), sin(angle)) * reach)), 0, size - 1);
    const float tap_radius = SSS_SOFT_PENUMBRA(tap);
    if (tap_radius > reach && abs(SSS_SOFT_DISTANCE(tap) - center_distance) <= same_surface) radius = max(radius, tap_radius);
  }
  return radius;
}

// The occlusion averaged over a fixed spiral disc of `radius` render pixels, a tent over it; below 1 the pixel's own.
float SssSoftOcclusion(int2 pixel, int2 size, float center_distance, float radius)
{
  const float same_surface = 0.02f * center_distance;
  float sum = SSS_SOFT_OCCLUSION(pixel);
  float total = 1.f;
  [branch] if (radius >= 1.f)
  {
    [unroll]
    for (int disc = 0; disc < SSS_SOFT_DISC_TAPS; ++disc)
    {
      const float share = sqrt(((float)disc + 0.5f) / (float)SSS_SOFT_DISC_TAPS);
      const float angle = (float)disc * SSS_SOFT_GOLDEN_ANGLE;
      const int2 tap = clamp(pixel + int2(round(float2(cos(angle), sin(angle)) * (share * radius))), 0, size - 1);
      const float weight = (abs(SSS_SOFT_DISTANCE(tap) - center_distance) <= same_surface) ? (1.f - 0.5f * share) : 0.f;
      sum += SSS_SOFT_OCCLUSION(tap) * weight;
      total += weight;
    }
  }
  return sum / total;
}
#endif

#endif  // SRC_GAMES_TWATTILA_SSS_SOFT_HLSLI_
