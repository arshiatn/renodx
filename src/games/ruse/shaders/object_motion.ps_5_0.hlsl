// R.U.S.E.'s moving units drawn again on the DX11 proxy (bridge_replay.hpp DrawObjectMotion, the motion_*.vs_5_0 vertex
// shaders): their own motion over the camera's in the bridge's motion texture, where theirs is the final depth. Both clip
// positions without the jitter (motion_jitter 0).
#include "../../twattila/motion.hlsli"

Texture2D<float> depth : register(t0);  // the scene's, as the upscaler gets it

float2 main(float4 position : SV_Position, float4 clip : TEXCOORD0, float4 previous_clip : TEXCOORD1) : SV_Target0 {
  if (!MotionDepthMatches(position.z, depth[uint2(position.xy)])) discard;
  return MotionPixels(clip, previous_clip);
}
