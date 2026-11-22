Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

// The game makes its own output (HDR10 PQ, or SDR with its HDR off) and the Output row only picks presets
// (twattila/output_encoding.hpp game_owned_output): the back buffer (Higher Precision Scene's resource cloning) and frame
// generation's HUD-less picture pass through as the game wrote them, whatever swap_chain_encoding says.
float4 main(float4 vpos: SV_POSITION, float2 uv: TEXCOORD0)
    : SV_TARGET {
  return float4(t0.Sample(s0, uv).xyz, 1.0);
}
