// The sun from the game's lighting constants (b1), as sss_setup.cs_5_0.hlsl and the soft pass's PCSS form read it: its
// travel direction in world space (towards the light is its negative), the float g_sss_sun_direction (sss.hlsli) names,
// as that sits in lighting_VS_PS differently by game.
cbuffer lighting_VS_PS : register(b1)
{
  float4 lighting_registers[4];
}

float LightingFloat(uint index)
{
  return lighting_registers[index / 4u][index % 4u];
}

float3 SunDirection()
{
  const uint sun_index = (uint)g_sss_sun_direction;
  return float3(LightingFloat(sun_index), LightingFloat(sun_index + 1u), LightingFloat(sun_index + 2u));
}
