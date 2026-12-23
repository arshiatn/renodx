// Ray-traced visibility for the draws after the sun light draws (ray_tracing.hpp WriteIntoGame, after the frame's first one): the
// traced value (t0, render pixels from the top-left, as the sun light draws read it) into the game's own texture (u0: R8).
// Ray-Traced AO into its SSAO target (ssao01's output, whose collect writes the same pixels), for terrain decals, rain skirts,
// burning panels, rivers and terrain tiles; the game's line sweep and collect are left out meanwhile. The traced sun into its
// shadow mask (sss00-02's output), for the lit decals and the game's reflections: with a copy of the mask at t1 the darker of the
// two, as the sun light draws take it with Rays Replace Shadow Maps off; unbound: the traced sun alone.
Texture2D<float> t_traced : register(t0);
Texture2D<float> t_game : register(t1);
RWTexture2D<unorm float> u_game : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 pixel : SV_DispatchThreadID) {
  uint width, height, target_width, target_height, game_width, game_height;
  t_traced.GetDimensions(width, height);
  u_game.GetDimensions(target_width, target_height);
  if (pixel.x >= min(width, target_width) || pixel.y >= min(height, target_height)) return;
  t_game.GetDimensions(game_width, game_height);
  const float traced = t_traced.Load(int3(pixel.xy, 0));
  u_game[pixel.xy] = (game_width != 0u) ? min(traced, t_game.Load(int3(pixel.xy, 0))) : traced;
}
