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
// SSS_SOFT_OCCLUSION(pixel) the occlusion. Only the same surface counts (distance within 2%). The pattern stays the same
// every frame.
#ifdef SSS_SOFT_PCSS
// Attila's (sss_soft_pcss.cs_5_0.hlsl): percentage-closer soft shadows in the paper's whole form [REF: R. Fernando,
// "Percentage-Closer Soft Shadows", NVIDIA 2005, section 3: a blocker search averaging the blockers, the penumbra from
// that average, a filter that wide; section 4: 36 samples for the search, 64 for the filter; the paper's shader
// (shadow_PCSS.fx): no blocker = lit, no filter; equal weights. NVIDIA's PCSS whitepaper (K. Myers, R. Fernando,
// L. Bavoil 2008) p.7-9: the samples on Poisson disks, no rotation]. The disks: test/tw_sss_pcss/poisson_disks.py (the
// first point (0, 0), as the paper's shader's grids hold offset 0).
// [OURS, game-forced: on the screen after Bend's march, which has no shadow map: a tap on the receiver's surface stands for
// the map's texel at the receiver's depth (the paper's parallel planes), so taps on other surfaces count neither as
// blockers nor in the filter; 2% is sss_blur.cs_5_0.hlsl's, so Softness and this stop at the same edges. The search
// reaches the penumbra's most (`most`: the march writes none wider), as NVIDIA's PCSS+ stops a penumbra growing
// (GFSDK_ShadowLib PCSSPenumbraParams fMaxClamp). A blocker's gap is the march's, to its first shadowing sample: a shadow
// map holds the surface nearest the light, the screen's depth only the ones facing the eye (L8 question 3 to ATN, 12-20:
// the march's last shadowing sample would be the nearer form).]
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

// Steps 1 and 2: the blockers' average within `most` render pixels of `pixel` (at `center_distance`) and the penumbra it
// gives there, in render pixels; 0 without a blocker. A tap's penumbra is its caster's gap x tan(half the disk) x the pixels
// a unit spans at its depth, its distance in proportion to that depth: penumbra x distance is the gap's share alone, so
// their average over the receiver's distance is the penumbra of the blockers' average gap at the receiver (the paper's
// parallel planes; the sun at infinity: w = gap x the disk's tangent).
float SssSoftRadius(int2 pixel, int2 size, float center_distance, float most)
{
  const float same_surface = 0.02f * center_distance;
  float gap_sum = 0.f;
  float blockers = 0.f;
  [unroll]
  for (int search = 0; search < SSS_SOFT_SEARCH_TAPS; ++search)
  {
    const int2 tap = clamp(pixel + int2(round(SSS_SOFT_SEARCH_DISK[search] * most)), 0, size - 1);
    const float tap_radius = SSS_SOFT_PENUMBRA(tap);
    const float tap_distance = SSS_SOFT_DISTANCE(tap);
    if (tap_radius > 0.f && abs(tap_distance - center_distance) <= same_surface)
    {
      gap_sum += tap_radius * tap_distance;
      blockers += 1.f;
    }
  }
  return (blockers > 0.f) ? gap_sum / (blockers * center_distance) : 0.f;
}

// Step 3: the occlusion over the filter disk of `radius` render pixels, each tap on the same surface weighed the same.
float SssSoftOcclusion(int2 pixel, int2 size, float center_distance, float radius)
{
  // Below half a pixel every tap rounds to the pixel itself: the filter would give its own value (no blocker: the march's
  // own, lit without a caster, as the paper's early out).
  [branch] if (radius < 0.5f) return SSS_SOFT_OCCLUSION(pixel);
  const float same_surface = 0.02f * center_distance;
  float sum = 0.f;
  float taps = 0.f;
  [unroll]
  for (int filter = 0; filter < SSS_SOFT_FILTER_TAPS; ++filter)
  {
    const int2 tap = clamp(pixel + int2(round(SSS_SOFT_FILTER_DISK[filter] * radius)), 0, size - 1);
    if (abs(SSS_SOFT_DISTANCE(tap) - center_distance) <= same_surface)
    {
      sum += SSS_SOFT_OCCLUSION(tap);
      taps += 1.f;
    }
  }
  // The first tap, the pixel itself, always counts.
  return sum / taps;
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
