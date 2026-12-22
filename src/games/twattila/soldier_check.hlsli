// What the self-check of NVIDIA's fast geometry shader (fast_geometry_shader.hpp) hands from its vertex shader to its pixel shader: the soldiers' vertex
// shaders' outputs (weighted_skin 0x5F9CD405 and the seven others: names, types, registers), so that dxbc.hpp makes the same geometry shader behind it
// as behind theirs.
#ifndef SRC_GAMES_TWATTILA_SOLDIER_CHECK_HLSLI_
#define SRC_GAMES_TWATTILA_SOLDIER_CHECK_HLSLI_

struct SoldierCheck {
  float4 position : SV_Position;
  float4 texcoord0 : TEXCOORD0;
  float4 texcoord1 : TEXCOORD1;
  float4 texcoord2 : TEXCOORD2;
  float4 texcoord3 : TEXCOORD3;
  float3 texcoord4 : TEXCOORD4;
  float4 texcoord5 : TEXCOORD5;
  float4 texcoord6 : TEXCOORD6;
  float4 texcoord7 : TEXCOORD7;
  float3 texcoord8 : TEXCOORD8;
  nointerpolation float2 texcoord9 : TEXCOORD9;  // so that fxc puts the uint beside it into register 10, as in the game's
  uint position2 : POSITION2;
  float4 position1 : POSITION1;
};

#endif  // SRC_GAMES_TWATTILA_SOLDIER_CHECK_HLSLI_
