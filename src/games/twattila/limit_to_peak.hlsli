#ifndef SRC_TWATTILA_LIMIT_TO_PEAK_HLSLI_
#define SRC_TWATTILA_LIMIT_TO_PEAK_HLSLI_

// Within BT.2020 and Peak: past Peak, desaturate keeping luminance and hue; past it in luminance, Peak white. For what
// runs after a tone mapper and can leave its range again (a gamma, a hue match, the game's grade). `color` and the result
// in BT.709, `peak` over the same white. Include after renodx.hlsl. [OURS: PsychoV30 / V31 / V35 keep their own output
// within Peak, none of them has a form for what comes after it]
float3 LimitToPeak(float3 color, float peak)
{
  float3 color_bt2020 = max(renodx::color::bt2020::from::BT709(color), 0.f);
  const float y = min(renodx::color::y::from::BT2020(color_bt2020), peak);
  const float channel_max = renodx::math::Max(color_bt2020);
  [branch]
  if (channel_max > peak) {
    color_bt2020 = y + (color_bt2020 - y) * saturate((peak - y) / (channel_max - y));
  }
  return renodx::color::bt709::from::BT2020(color_bt2020);
}

#endif  // SRC_TWATTILA_LIMIT_TO_PEAK_HLSLI_
