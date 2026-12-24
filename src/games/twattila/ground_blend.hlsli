#ifndef SRC_GAMES_TWATTILA_GROUND_BLEND_HLSLI_
#define SRC_GAMES_TWATTILA_GROUND_BLEND_HLSLI_

// Sharper Ground: a layer box of the ground mixes 4 layers x 2 pictures. The game adds them by plain weights, which blurs stones and
// grass wherever pictures blend. Here the coarse colour keeps the game's weights and the finer a detail is, the more the strongest
// picture has of it.
// [NV: B. Wronski (NVIDIA), "GPU-Friendly Laplacian Texture Blending", JCGT 14-1, 2025: a Laplacian pyramid made while shading,
// out of the pictures' own mips (section 6.1, Listing 1), each level with a mask as soft as the level is coarse (section 4), four
// levels (5.1), the result kept in the pictures' range (8.2).]
// The mask of a level for more than two pictures: every weight to one power, over their sum [B. Burley, "On Histogram-Preserving
// Blending for Randomized Texture Tiling", JCGT 8-4, 2019, Eq. 5], the power halved from level to level down to the game's own
// weights: 16 at the finest, Wronski's Eq. 13 with its 1 / 16.

#define GROUND_LAYERS      4
#define GROUND_BANDS       4     // differences between two levels; level 4 is the rest
#define GROUND_LEAST_LEVEL -14.f  // the largest picture (1200 m) from a few metres lies at about -9

struct GroundLayers {
  float4 weight;                // the game's: over their length, times the box's alpha
  float4 fraction;              // between a layer's two pictures
  float4 slice;                 // of the first one
  float4 size;                  // metres a picture covers
  float2 uv[GROUND_LAYERS];     // the place over the size. Not the game's uv x (weight > 0): that jumps to 0 where a layer ends, and the
                                // pixels round it would ask for the coarsest mip
  float2 uv_ddx[GROUND_LAYERS];
  float2 uv_ddy[GROUND_LAYERS];
  bool is_kept;                 // by both of the game's discards (after a discard a shader may run on)
};

// The game's: x and z in w and y, half a step of 8 bits up; y is the rest.
float3 UnpackGroundNormal(float4 texel) {
  float3 normal;
  normal.xz = (texel.wy + 0.5f / 255.f) * 2.f - 1.f;
  normal.y = sqrt(max(1.f - dot(normal.xz, normal.xz), 0.f));
  return normal;
}

float3 GroundValue(float4 texel, bool is_normal) {
  return (is_normal ? UnpackGroundNormal(texel) : texel.xyz);
}

// The mips that the sampler would take, its own bias in them. Outside every branch: it asks for derivatives.
float4 GroundSamplerLevels(Texture2DArray<float4> pictures, SamplerState picture_sampler, GroundLayers layers) {
  float4 levels;
  [unroll]
  for (uint layer = 0u; layer < GROUND_LAYERS; ++layer) {
    levels[layer] = max(pictures.CalculateLevelOfDetailUnclamped(picture_sampler, layers.uv[layer]), GROUND_LEAST_LEVEL);
  }
  return levels;
}

// A layer's size step: how many levels coarser its details are on the ground than those of the box's smallest picture. The power goes
// by a detail's size in metres (Wronski section 4: the mask is as wide as the detail), not by the picture's mip.
float4 GroundSizeSteps(float4 size) {
  const float4 known = (size > 0.f ? size : 3.402823466e+38f);
  return (size > 0.f ? log2(size / min(min(known.x, known.y), min(known.z, known.w))) : 0.f);
}

// reads: the game's own reads (two a layer), made with read_bias on top of the sampler's. levels: GroundSamplerLevels'.
float3 BlendGround(Texture2DArray<float4> pictures, SamplerState picture_sampler, GroundLayers layers, float4 levels, float read_bias,
                   bool is_normal, float3 reads[GROUND_LAYERS * 2]) {
  const float weight_sum = dot(layers.weight, 1.f);
  float3 blended = 0.f;
  [branch]
  if (layers.is_kept && weight_sum > 0.f) {
    // Seen closer than the finest mip, the finest mip is level 0.
    const float4 finest = max(levels + read_bias, 0.f);
    const float4 size_step = GroundSizeSteps(layers.size);
    float4 weights[2] = {layers.weight * (1.f - layers.fraction), layers.weight * layers.fraction};
    const float4 larger = max(weights[0], weights[1]);
    const float largest = max(max(larger.x, larger.y), max(larger.z, larger.w));
    const float4 log_weights[2] = {log2(weights[0] / largest), log2(weights[1] / largest)};
    // All eight weights at each level's power, and their sums: layers of one size share them.
    float4 powers[GROUND_BANDS + 1][2];
    float power_sums[GROUND_BANDS + 1];
    powers[GROUND_BANDS][0] = weights[0] / largest;
    powers[GROUND_BANDS][1] = weights[1] / largest;
    power_sums[GROUND_BANDS] = weight_sum / largest;
    [unroll]
    for (uint empty = 0u; empty < GROUND_BANDS; ++empty) {
      powers[empty][0] = 0.f;
      powers[empty][1] = 0.f;
      power_sums[empty] = 1.f;
    }
    float powers_level = -1.f;

    [unroll]
    for (uint layer = 0u; layer < GROUND_LAYERS; ++layer) {
      [branch]
      if (layers.weight[layer] > 0.f) {
        // On the ground: 0 is the smallest picture's finest mip, 4 and up the game's own weights.
        const float ground_level = finest[layer] + size_step[layer];
        [branch]
        if (ground_level != powers_level) {
          powers_level = ground_level;
          const int last_sharp = (int)ceil(GROUND_BANDS - ground_level) - 1;
          float4 power[2] = {powers[GROUND_BANDS][0], powers[GROUND_BANDS][1]};
          [unroll]
          for (int band = GROUND_BANDS - 1; band >= 0; --band) {
            if (band == last_sharp) {
              const float exponent = exp2(GROUND_BANDS - ground_level - band);
              power[0] = exp2(exponent * log_weights[0]);
              power[1] = exp2(exponent * log_weights[1]);
            } else if (band < last_sharp) {
              power[0] *= power[0];
              power[1] *= power[1];
            }
            powers[band][0] = power[0];
            powers[band][1] = power[1];
            power_sums[band] = dot(power[0], 1.f) + dot(power[1], 1.f);
          }
        }
        [unroll]
        for (uint picture = 0u; picture < 2u; ++picture) {
          [branch]
          if (weights[picture][layer] > 0.f) {
            float3 finer = reads[layer * 2u + picture];
            float finer_level = ground_level;
            [unroll]
            for (uint band = 1u; band <= GROUND_BANDS; ++band) {
              const float level = max(ground_level, min(ground_level + band, GROUND_BANDS));
              float3 coarser = finer;
              [branch]
              if (level > finer_level) {
                // The sampler adds its bias to these derivatives' level too, not read_bias.
                const float scale = exp2(level - size_step[layer] - levels[layer]);
                coarser = GroundValue(pictures.SampleGrad(picture_sampler, float3(layers.uv[layer], layers.slice[layer] + picture),
                                                          layers.uv_ddx[layer] * scale, layers.uv_ddy[layer] * scale),
                                      is_normal);
              }
              blended += (finer - coarser) * (powers[band - 1u][picture][layer] / power_sums[band - 1u]);
              finer = coarser;
              finer_level = level;
            }
            blended += finer * (powers[GROUND_BANDS][picture][layer] / power_sums[GROUND_BANDS]);
          }
        }
      }
    }
    // The boxes' sum is divided by their alphas: the sum of the weights stays in, as in the game's mix.
    blended = weight_sum * clamp(blended, (is_normal ? -1.f : 0.f), 1.f);
  }
  return blended;
}

#endif  // SRC_GAMES_TWATTILA_GROUND_BLEND_HLSLI_
