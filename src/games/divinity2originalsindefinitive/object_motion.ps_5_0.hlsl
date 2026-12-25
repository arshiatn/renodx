// What moves on its own, drawn again (divinityoriginalsinenhanced/object_motion.hpp; its vertex shaders are the game's own, made
// at run time by dxbc.hpp MotionProgram): its motion over the camera's in the bridge's motion texture, where it is the final depth.
// Both clip positions hold their frame's jitter (motion_jitter).
#include "../twattila/motion.hlsli"

Texture2D<float> depth : register(t0);  // the scene's

float2 main(float4 position : SV_Position, float4 clip : TEXCOORD0, float4 previous_clip : TEXCOORD1) : SV_Target0 {
  if (!MotionDepthMatches(position.z, depth[uint2(position.xy)])) discard;
  return MotionPixels(clip, previous_clip);
}
