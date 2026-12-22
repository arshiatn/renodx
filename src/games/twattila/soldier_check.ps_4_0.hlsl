// The self-check of NVIDIA's fast geometry shader (fast_geometry_shader.hpp): dxbc::AddDrawNumbersToPixel adds the record and the triangle's number, as
// it does to the game's pixel shaders. Nothing is bound at its own target.
float4 main(float4 position : SV_Position) : SV_Target0 {
  return 0.0;
}
