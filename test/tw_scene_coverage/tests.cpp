// twattila/rt_core.hpp's scene_draw hosts' masked draws (SceneCoverage; Tales of Arise's prepass), on the GPU with the real
// rt_core: a masked pixel shader (t0's alpha at a TEXCOORD, discarded below 0.3333, as Tales' masked prepass) bound, its
// coverage as OnInitPipeline classifies it.
// 1. Host::leaf_cutoff: a host with 0.333 gives its masked draws that cut-off (SceneShader::alpha_cutoff: their captures
//    RT_OWN_CUTOFF) and the bridge's rt_leaf_cutoff 0.333, through InstallScene (scene_draw hosts) and
//    InstallReplayedScene (R.U.S.E.). Default (every current host): alpha_cutoff left as scene_draw set it (0, or a value
//    of its own) and the bridge's 0 (the helper's 0.5), as before; listed shaders' own cut-off still taken. CONTROL: the
//    rule before (the listed shaders' largest, 0 for a scene_draw host) gives 0 for the 0.333 host.
// 2. ClassifyCoverage follows each discard to its texture, channel and UV: scaled, moved and turned UVs worked out from their
//    registers (the matrix against the same sum written by hand), other slots and channels, parallax (the UV before the shift), and what makes no mask: a dissolve's noise, a see-through hole, a
//    fade between detail levels, a dither over the screen. CONTROL: a UV scaled by a computed value: left out.
// 3. SceneCoverage: a mask at a moved UV stays out of the scene unless Host::mask_uv_scales; then in, with its transform.
// 4. rt_vertices on the GPU: this add-on's (Tales: RT_VERTICES_UV_SCALES) against the plain build (the include before).
// 5. rt_core's AtlasSlice with a material's constant buffer bound at an offset: each shader's own cut-off at the helper's 0.5, a slice
//    for each; an object's opacity whole; a constant that is not bound: Host::leaf_cutoff. Planted faults it catches: AtlasKey without the
//    limit, BoundConstant without the first constant or with the pixel shader's buffer for a vertex register, `channel` without HAS_LIMIT, the
//    registers copied elsewhere.
// 6. With <dump folder> <masked_ps.tsv> (tools/toa/rt_tests: Tales' masked prepass shaders as 3Dmigoto dumped them, and the
//    scanner's table of their UV registers): each mask's classification against the table.
// 7. With --cards <cards.tsv> (a line a card: its name, a game pixel shader's file, "masked" or "solid"): a card drawn with the
//    game's own shader bytes against the same card as the rays test it: its classification, its mask through this add-on's
//    rt_atlas, its UVs through rt_vertices, cut below 0.5 as the helper does (rt_scene.hlsli). The mask's texture has a hole in the
//    channel the shader is said to cut by and another hole in the other three. A masked card has the game's holes in the rays;
//    a solid one none (what fades casts whole, NVIDIA's form). CONTROLS: the mask's alpha for another channel, the UV as it
//    comes in for a scaled or moved one: other holes. The shader's other tests (dithers, opacities, a switch between two channels) are
//    settled first: the first of a few values for its other inputs and constants at which the whole card shows with a white mask and
//    none of it with one whose channel is black.
// 8. rt_atlas on the GPU with a shader's own cut-off (MaskLimit; part 2 checks what is found): it lies at the helper's 0.5.
// tests.exe <repository> [<dump folder> <masked_ps.tsv> | --cards <cards.tsv>]
#include <DirectXPackedVector.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/rt_core.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "Scene coverage test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
// InstallScene reads the log details key (reshade::get_config_value calls this export unchecked): none set.
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, reshade::api::effect_runtime*, const char*, const char*, char*, size_t*) {
  return false;
}

namespace core = twattila::rt_scene::internal;
using twattila::rt_scene::Host;
using twattila::rt_scene::SceneShader;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

namespace {

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// `source` compiled as the build compiles (O3), bound as the context's pixel shader and classified as OnInitPipeline does.
ComPtr<ID3D11PixelShader> Bind(const char* source, core::PixelCoverage* coverage) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), "test", nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("compile failed: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) return {};
  *coverage = core::ClassifyCoverage({static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()});
  const std::unique_lock lock(core::pixel_coverage_mutex);
  core::pixel_coverage[reinterpret_cast<uint64_t>(shader.Get())] = *coverage;
  context->PSSetShader(shader.Get(), nullptr, 0);
  return shader;
}

bool NoDraw(ID3D11DeviceContext*, SceneShader*) { return false; }

using twattila::rt_scene::MaskLimit;
using twattila::rt_scene::MaskSteps;
using twattila::rt_scene::MaskTransform;

// The value the tests give a constant: another one for each.
float Constant(UINT slot, UINT index, UINT component) {
  return 1.3125f + (0.0625f * static_cast<float>(((slot * 5) + (index * 3) + component) % 11));
}

// Their constants as Capture and AtlasSlice copy them.
std::array<std::array<float, 4>, MaskSteps::MAX_REGISTERS> Registers(const MaskSteps& steps) {
  std::array<std::array<float, 4>, MaskSteps::MAX_REGISTERS> registers = {};
  for (size_t at = 0; at < steps.registers.size(); ++at) {
    for (UINT component = 0; component < 4; ++component) registers[at][component] = Constant(steps.registers[at].slot, steps.registers[at].index, component);
  }
  return registers;
}

template <size_t N>
bool Near(const std::array<float, N>& left, const std::array<float, N>& right) {
  return std::ranges::equal(left, right, [](float a, float b) { return std::abs(a - b) <= 2e-6f * std::max(1.f, std::abs(b)); });
}

// Tales' masked prepass shape: t0's alpha at TEXCOORD0, biased, x a material factor, discarded below 0.3333.
constexpr const char* MASKED = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.SampleBias(s0, uv, -1.f).w * material[9].y - 0.3333f < 0.f) discard;
})";

// Tales' scaled masks: the UV times a material register (cb1[1].xy, cb1[11].zz) right before the sample.
constexpr const char* SCALED_XY = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.SampleBias(s0, uv * material[1].xy, -1.f).w * material[9].y - 0.3333f < 0.f) discard;
})";
constexpr const char* SCALED_ZZ = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[15]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.SampleBias(s0, uv * material[11].zz, -1.f).w * material[14].x - 0.3333f < 0.f) discard;
})";
constexpr const char* MOVED = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.SampleBias(s0, uv * material[1].xy + material[2].zw, -1.f).w - 0.3333f < 0.f) discard;
})";
// Moved, then scaled (Expeditions' lit materials); the second UV the other way round (Tales); turned about its middle, then scaled
// (Tales); turned by an angle (Divinity 2); one of ten places by the object's own (Expeditions).
constexpr const char* MOVED_THEN_SCALED = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb0 : register(b0) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (pow(max(t0.Sample(s0, (uv + material[1].xy) * material[2].xy).w, 0.f), material[3].x) * material[3].y - 0.3333f < 0.f) discard;
})";
constexpr const char* OTHER_WAY_ROUND = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float4 uv : TEXCOORD0) {
  if (t0.Sample(s0, uv.wz).w - 0.3333f < 0.f) discard;
})";
constexpr const char* TURNED = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[52]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  const float2 middle = uv - 0.5f;
  const float2 turned = float2(dot(material[1].xy, middle), dot(material[2].xy, middle)) + 0.5f;
  const float noise = t1.Sample(s0, uv * 10.f).x + 0.1f - material[51].w;
  if (noise * t0.Sample(s0, turned * material[3].xy).w - 0.3333f < 0.f) discard;
})";
constexpr const char* TURNED_BY_ANGLE = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb0 : register(b0) { float4 material[4]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  float s, c;
  sincos(material[0].z, s, c);
  const float2 middle = uv * material[0].xy - 0.5f;
  if (t0.Sample(s0, float2(dot(middle, float2(c, s)), dot(middle, float2(-s, c))) + 0.5f).w - 0.3333f < 0.f) discard;
})";
constexpr const char* OBJECTS_PLACE = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 object[6]; }
cbuffer cb3 : register(b3) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  const float2 at = object[5].xy + material[8].x + object[5].z + material[8].x;
  const float2 place = round(frac(at / material[8].x) * 10.f) * float2(material[8].w, material[9].z) + float2(material[8].w, material[9].z);
  if (t0.Sample(s0, uv * material[1].xy + place).w - 0.3333f < 0.f) discard;
})";
// A mask blended with what a vertex says (Expeditions): no threshold.
constexpr const char* BLENDED = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float blend : TEXCOORD1, float4 colour : COLOR0) {
  const float mask = t0.Sample(s0, uv).x;
  if (saturate(lerp(blend, 1.f, mask) * mask * colour.w) - 0.3333f < 0.f) discard;
})";
// The mask in another slot's red, at the second UV of one input, tiled by a number.
constexpr const char* OTHER_CHANNEL = R"(
Texture2D<float4> t2 : register(t2);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float4 uv : TEXCOORD1) {
  if (t2.Sample(s0, uv.zw * 3.f).x - 0.5f < 0.f) discard;
})";
// Parallax: 8 steps along the view through a height map, then the mask there.
constexpr const char* PARALLAX = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float3 view : TEXCOORD1) {
  const float2 dx = ddx(uv), dy = ddy(uv);
  float2 at = uv;
  float height = 1.f;
  [loop] for (int i = 0; i < 8; ++i) {
    if (t1.SampleGrad(s0, at, dx, dy).x >= height) break;
    height -= 0.125f;
    at += view.xy * 0.01f;
  }
  if (t0.Sample(s0, at).w - 0.5f < 0.f) discard;
})";
// No masks: a dissolve (noise against a register), a see-through hole (noise and the distance, behind a switch), a fade between
// detail levels beside a texture never tested, a dither over the screen.
constexpr const char* DISSOLVE = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[50]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.Sample(s0, uv * 10.f).x + 0.1f - material[49].x - 0.3333f < 0.f) discard;
})";
constexpr const char* SEE_THROUGH = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb0 : register(b0) { float4 see_through[4]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float3 world : TEXCOORD1) {
  float opacity = 1.f;
  if (see_through[0].x == 1.f) opacity = saturate((t0.Sample(s0, uv + uv).x * 2.f - 1.f) * 0.5f + distance(world, see_through[1].xyz));
  if (opacity - 0.99f < 0.f) discard;
})";
constexpr const char* DETAIL_FADE = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0, nointerpolation float4 fade : TEXCOORD1) : SV_Target {
  if (frac(dot(position.xy, float2(0.3f, 0.7f))) - fade.z < 0.f) discard;
  return t0.Sample(s0, uv);
})";
constexpr const char* DITHER = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.Sample(s0, position.xy * material[1].xy).w - 0.5f < 0.f) discard;
})";
// A sail (Shogun 2): the mask's place along u by the damage its vertices carry. The shroud over a campaign map (Shogun 2), a depth read
// at the screen's place: neither is a mask.
constexpr const char* SAIL = R"(
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb0 : register(b0) { float4 material[1]; }
void main(float4 position : SV_Position, float4 damage : TEXCOORD0, float4 uv : TEXCOORD1) {
  if (t1.Sample(s0, float2(uv.x * material[0].x + damage.w * material[0].x, uv.y)).x - 0.5f < 0.f) discard;
})";
constexpr const char* SHROUD = R"(
Texture2D<float4> t3 : register(t3);
SamplerState s0 : register(s0);
cbuffer cb0 : register(b0) { float4 map[2]; }
void main(float4 position : SV_Position, float3 world : TEXCOORD0) {
  if (min(t3.SampleLevel(s0, (world.xz - map[1].xy) / (map[1].zw - map[1].xy), 0.f).x, 1.f) - 0.001f < 0.f) discard;
})";
constexpr const char* SCREEN_PLACE = R"(
Texture2D<float4> t9 : register(t9);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float4 clip : TEXCOORD0) {
  if (t9.Sample(s0, float2(clip.x / clip.w, clip.y / -clip.w) * 0.5f + 0.5f).z != 1.f) discard;
})";
// A glow: noise against the opacity its particle carries.
constexpr const char* EFFECT = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 particle : COLOR0) {
  if (saturate((t0.Sample(s0, uv).x - 1.f + particle.w) * 4.f) - 0.3333f < 0.f) discard;
})";
// The cut-off in a register; a mask kept below it; against what a vertex carries: not known.
constexpr const char* REGISTER_LIMIT = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb2 : register(b2) { float4 material[4]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.Sample(s0, uv).w * 2.f < material[3].x) discard;
})";
// A mask times a dissolve with its own noise and an opacity: the mask's cut-off.
constexpr const char* DISSOLVED_MASK = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[50]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 colour : COLOR0) {
  if (min(t0.Sample(s0, uv).w, colour.w) * (t1.Sample(s0, uv * 10.f).x + 0.1f - material[49].x) - 0.4f < 0.f) discard;
})";
// What a number of masks have in common with cut-outs and are none (review of the games' lists): dropped where the texture is high against
// what a vertex carries (Shogun 2's burning panels) or in a colour's sum (Expeditions), a limb a vertex' value cuts off (Shogun 2).
constexpr const char* BURN = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 burn : COLOR0) {
  if (1.f - burn.w - t0.Sample(s0, uv).w < 0.f) discard;
})";
constexpr const char* COLOUR_SUM = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (0.6667f - dot(t0.Sample(s0, uv), material[3]) < 0.f) discard;
})";
constexpr const char* LIMB = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 limb : COLOR0) {
  if (limb.z * limb.w * (t0.Sample(s0, uv).x - 0.5f) < 0.f) discard;
})";
// And cut-outs: a red mask with UE4's dither (its middle: 0.4167), a leaf with snow on it, one of a comparison's 1 or 0.
constexpr const char* DITHERED = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  const uint2 pixel = uint2(position.xy);
  const float noise = t1.Sample(s0, position.xy / 64.f).x + float((pixel.x + (pixel.y * 2u)) % 5u);
  if (noise * 0.166667f + t0.Sample(s0, uv).x - 0.5f - 0.3333f < 0.f) discard;
})";
constexpr const char* SNOW = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 snow : COLOR0) {
  if ((t1.Sample(s0, uv).x + snow.x) * snow.x + t0.Sample(s0, uv).w - 0.1961f < 0.f) discard;
})";
constexpr const char* ONE_OR_ZERO = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if ((t0.Sample(s0, uv).w - 0.251f >= 0.f ? 1.f : 0.f) * (t1.Sample(s0, uv).x * material[2].x - 0.07f >= 0.f ? 1.f : 0.f) - 0.01f < 0.f) discard;
})";
// Dropped wherever its red is not 0 (Rome Remastered).
constexpr const char* NOT_ZERO = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0)
{
  if (t0.Sample(s0, uv).x != 0.f) discard;
})";

// Left out: a channel a constant picks, a UV that flows along a texture's two channels.
constexpr const char* PICKED = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  const float4 mask = t0.Sample(s0, uv);
  if (lerp(mask.y, mask.w, material[2].x) - 0.3333f < 0.f) discard;
})";
constexpr const char* FLOW = R"(
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  const float2 flow = t1.Sample(s0, uv * material[4].xx).yx;
  if (t0.Sample(s0, uv + (flow - uv) * material[5].x).w - 0.3333f < 0.f) discard;
})";
constexpr const char* KEPT_BELOW = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (!(t0.Sample(s0, uv).w <= 0.7f)) discard;
})";
constexpr const char* VERTEX_LIMIT = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 colour : COLOR0) {
  if (t0.Sample(s0, uv).w - colour.w < 0.f) discard;
})";
// CONTROL: a UV scaled by a computed value.
constexpr const char* COMPUTED = R"(
Texture2D<float4> t0 : register(t0);
SamplerState s0 : register(s0);
cbuffer cb1 : register(b1) { float4 material[10]; }
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
  if (t0.SampleBias(s0, uv * frac(material[1].xy * position.xy), -1.f).w - 0.3333f < 0.f) discard;
})";

// A compute pass over a new target, read back.
ComPtr<ID3D11Texture2D> Dispatch(std::span<const uint8_t> shader_code, std::span<ID3D11ShaderResourceView* const> views, ID3D11SamplerState* wrap,
                                 const void* values, UINT bytes, const D3D11_TEXTURE2D_DESC& out_desc, UINT groups) {
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11Texture2D> out;
  ComPtr<ID3D11Texture2D> out_read;
  ComPtr<ID3D11UnorderedAccessView> out_view;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = values};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC array_view = {.Format = out_desc.Format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY, .Texture2DArray = {0, 0, 1}};
  D3D11_TEXTURE2D_DESC read_desc = out_desc;
  read_desc.Usage = D3D11_USAGE_STAGING, read_desc.BindFlags = 0, read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  device->CreateComputeShader(shader_code.data(), shader_code.size(), nullptr, &shader);
  device->CreateBuffer(&desc, &init, &buffer);
  device->CreateTexture2D(&out_desc, nullptr, &out);
  device->CreateTexture2D(&read_desc, nullptr, &out_read);
  device->CreateUnorderedAccessView(out.Get(), wrap != nullptr ? &array_view : nullptr, &out_view);
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->CSSetSamplers(0, 1, &wrap);
  context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, out_view.GetAddressOf(), nullptr);
  context->Dispatch(groups, groups, 1);
  context->ClearState();
  context->CopyResource(out_read.Get(), out.Get());
  return out_read;
}

ComPtr<ID3D11ShaderResourceView> BufferView(const void* data, UINT bytes, DXGI_FORMAT format, UINT count) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data};
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  view_desc.Buffer.NumElements = count;
  ComPtr<ID3D11Buffer> made_buffer;
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateBuffer(&desc, &init, &made_buffer);
  device->CreateShaderResourceView(made_buffer.Get(), &view_desc, &view);
  return view;
}

// The steps' values, worked out on the CPU.
std::vector<float> Values(const MaskSteps& steps) {
  const auto registers = Registers(steps);
  std::vector<float> values;
  for (const MaskTransform::Step& step : steps.steps) {
    const auto left = [&] { return values.at(step.left); };
    const auto right = [&] { return values.at(step.right); };
    switch (step.operation) {
      case MaskTransform::Operation::NUMBER: values.push_back(std::bit_cast<float>(step.number)); break;
      case MaskTransform::Operation::CONSTANT: values.push_back(registers.at(step.left / 4)[step.left % 4]); break;
      case MaskTransform::Operation::ADD: values.push_back(left() + right()); break;
      case MaskTransform::Operation::MULTIPLY: values.push_back(left() * right()); break;
      case MaskTransform::Operation::DIVIDE: values.push_back(left() / right()); break;
      case MaskTransform::Operation::MINIMUM: values.push_back(std::min(left(), right())); break;
      case MaskTransform::Operation::MAXIMUM: values.push_back(std::max(left(), right())); break;
      case MaskTransform::Operation::FRACTION: values.push_back(left() - std::floor(left())); break;
      case MaskTransform::Operation::ROUND_EVEN: values.push_back(std::nearbyint(left())); break;
      case MaskTransform::Operation::ROUND_DOWN: values.push_back(std::floor(left())); break;
      case MaskTransform::Operation::SINE: values.push_back(std::sin(left())); break;
      case MaskTransform::Operation::COSINE: values.push_back(std::cos(left())); break;
    }
  }
  return values;
}

std::array<float, 6> Matrix(const MaskTransform& transform) {
  if (transform.steps.empty()) return {1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  const auto values = Values(transform);
  std::array<float, 6> matrix = {};
  for (size_t entry = 0; entry < matrix.size(); ++entry) matrix[entry] = values.at(transform.matrix[entry]);
  return matrix;
}

// Its factor and offset: dropped where factor x mask + offset is below 0. None: 0, 0.
std::array<float, 2> Line(const MaskLimit& limit) {
  if (limit.steps.empty()) return {};
  const auto values = Values(limit);
  return {values.at(limit.factor), values.at(limit.offset)};
}

// A mask's channel as the atlas holds it (rt_atlas), `limit` as AtlasSlice hands it on.
ComPtr<ID3D11Texture2D> Atlas(ID3D11ShaderResourceView* mask, ID3D11SamplerState* wrap, UINT channel, const MaskLimit* limit) {
  constexpr UINT ATLAS = twattila::dlaa_bridge::RT_ATLAS_SIZE;
  struct {
    core::AtlasLimit limit;
    std::array<std::array<float, 4>, MaskSteps::MAX_REGISTERS> registers;
  } limits = {};
  const bool limited = limit != nullptr && !limit->steps.empty();
  if (limited) {
    limits = {.limit = {.counts = {static_cast<uint32_t>(limit->steps.size()), limit->factor, limit->offset, std::bit_cast<uint32_t>(0.5f)}, .steps = core::PackSteps(*limit)},
              .registers = Registers(*limit)};
  }
  const auto limit_view = BufferView(&limits, sizeof(limits), DXGI_FORMAT_R32G32B32A32_UINT, sizeof(limits) / 16);
  const std::array<uint32_t, 4> constants = {0, 0, ATLAS, channel | (limited ? 4u : 0u)};
  const D3D11_TEXTURE2D_DESC desc = {ATLAS, ATLAS, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
  const std::array<ID3D11ShaderResourceView*, 2> views = {mask, limit_view.Get()};
  return Dispatch(__rt_atlas, views, wrap, constants.data(), sizeof(constants), desc, ATLAS / 8);
}

std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A game's pixel shader drawn over 256 x 256 pixels and the same card in the rays; false: something did not work.
bool Card(const std::string& name, const std::vector<uint8_t>& code, bool expected_masked) {
  constexpr UINT SIZE = 256;
  constexpr UINT MASK_SIZE = 256;
  namespace dxbc = twattila::dxbc;
  const core::PixelCoverage coverage = core::ClassifyCoverage(code);
  const bool masked = coverage.coverage == core::Coverage::MASKED;
  std::printf("part 7: %-34s %s", name.c_str(), masked ? "masked" : (coverage.coverage == core::Coverage::SOLID ? "solid " : "left out"));
  if (masked != expected_masked || coverage.coverage == core::Coverage::LEFT_OUT) {
    std::printf(" NOT AS EXPECTED\n");
    return false;
  }

  // The vertex shader: a triangle over the target, the mask's UV at its input, `other` everywhere else.
  const dxbc::Program program = dxbc::Read(code);
  std::vector<dxbc::internal::Element> elements;
  if (!dxbc::internal::ReadElements(code, program, dxbc::internal::FindChunk(code, program, "ISGN"), &elements)) return false;
  std::string outputs;
  std::string body;
  for (size_t index = 0; index < elements.size(); ++index) {
    const auto& element = elements[index];
    if (element.system_value > 1) continue;  // made by the rasterizer
    const int components = std::popcount(element.mask);
    const bool whole = element.component_type != 3;
    outputs += std::format("  {}{}{} o{} : {}{};\n", whole ? "nointerpolation " : "", whole ? "uint" : "float", components, index, element.name, element.index);
    if (element.system_value == 1) {
      body += std::format("  o.o{} = float4(uv.x * 2 - 1, 1 - uv.y * 2, 0.5, 1);\n", index);
    } else {
      body += std::format("  o.o{} = {};\n", index, whole ? "0" : "other");
      if (masked && element.name == coverage.uv_semantic && element.index == coverage.uv_index) {
        body += std::format("  o.o{}.{} = uv;\n", index, std::string_view("xyzw").substr(coverage.uv_component, 2));
      }
    }
  }
  const std::string source = "cbuffer inputs : register(b0) { float4 other; }\nstruct Out {\n" + outputs + "};\nOut main(uint id : SV_VertexID) {\n  float2 uv = float2(id == 1 ? 2 : 0, id == 2 ? 2 : 0);\n  Out o;\n"
                             + body + "  return o;\n}\n";
  ComPtr<ID3DBlob> vertex_code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), "card", nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex_code, &errors))) {
    std::printf(" vertex shader: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return false;
  }
  // Each input where the pixel shader has it.
  const std::span<const uint8_t> made(static_cast<const uint8_t*>(vertex_code->GetBufferPointer()), vertex_code->GetBufferSize());
  const dxbc::Program made_program = dxbc::Read(made);
  std::vector<dxbc::internal::Element> made_elements;
  if (!dxbc::internal::ReadElements(made, made_program, dxbc::internal::FindChunk(made, made_program, "OSGN"), &made_elements)) return false;
  for (const auto& element : elements) {
    if (element.system_value > 1) continue;
    const auto found = std::ranges::find_if(made_elements, [&](const auto& other) { return other.name == element.name && other.index == element.index; });
    if (found == made_elements.end() || found->reg != element.reg || found->mask != element.mask) {
      std::printf(" %s%u lies elsewhere\n", element.name.c_str(), element.index);
      return false;
    }
  }
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  if (FAILED(device->CreateVertexShader(made.data(), made.size(), nullptr, &vertex_shader))
      || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader))) {
    return false;
  }

  // The UV's and the cut-off's constants are Constant(). What a fade by a dither is switched on by ("0.001 < |constant|").
  std::array<std::vector<std::array<float, 4>>, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants;
  const auto& transform = coverage.transform;
  const auto registers = Registers(transform);
  std::vector<std::array<uint32_t, 3>> dithers;
  for (size_t at = 2; at < program.tokens.size();) {
    const size_t length = dxbc::Length(program.tokens, at);
    if (length == 0) return false;
    if ((program.tokens[at] & 0x7FF) == dxbc::OP_LT) {
      std::vector<dxbc::Operand> operands;
      for (size_t next = dxbc::internal::FirstOperand(program.tokens, at); next < at + length;) {
        dxbc::Operand operand;
        if (dxbc::ParseOperand(program.tokens, next, at + length, &operand) == 0) return false;
        next += operand.length;
        operands.push_back(operand);
      }
      constexpr uint32_t CONSTANT_BUFFER = 8;
      if (operands.size() == 3 && operands[1].type == dxbc::OPERAND_IMMEDIATE && std::bit_cast<float>(operands[1].values[0]) == 0.001f
          && operands[2].type == CONSTANT_BUFFER && !operands[2].relative) {
        dithers.push_back({operands[2].index[0], operands[2].index[1], operands[2].select & 3});
      }
    }
    at += length;
  }
  // The mask: a hole in its channel, another in the rest, both 0.2 wide where the shader cuts (a slope through its cut-off; not known: a
  // step); every other flat texture white.
  const auto [factor, offset] = Line(coverage.limit);
  const float cutoff = (factor != 0.f && -offset / factor > 0.f && -offset / factor < 1.f) ? (-offset / factor) : 0.5f;
  const float slope = coverage.limit.steps.empty() ? 1000.f : 3.f;
  const auto texture = [](UINT size, const std::vector<std::array<uint8_t, 4>>& texels) {
    const D3D11_TEXTURE2D_DESC desc = {size, size, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {.pSysMem = texels.data(), .SysMemPitch = size * 4};
    ComPtr<ID3D11Texture2D> flat;
    ComPtr<ID3D11ShaderResourceView> view;
    if (SUCCEEDED(device->CreateTexture2D(&desc, &init, &flat))) {
      device->CreateShaderResourceView(flat.Get(), nullptr, &view);
    }
    return view;
  };
  std::vector<std::array<uint8_t, 4>> texels(size_t{MASK_SIZE} * MASK_SIZE);
  for (UINT y = 0; y < MASK_SIZE; ++y) {
    for (UINT x = 0; x < MASK_SIZE; ++x) {
      const auto outside = [&](float centre_x, float centre_y) -> uint8_t {
        const float away = std::hypot((static_cast<float>(x) / MASK_SIZE) - centre_x, (static_cast<float>(y) / MASK_SIZE) - centre_y);
        return static_cast<uint8_t>(std::clamp(cutoff + ((away - 0.2f) * slope), 0.f, 1.f) * 255.f);
      };
      for (UINT channel = 0; channel < 4; ++channel) {
        texels[(size_t{y} * MASK_SIZE) + x][channel] = (channel == coverage.mask_channel) ? outside(0.3f, 0.4f) : outside(0.7f, 0.65f);
      }
    }
  }
  const auto mask = texture(MASK_SIZE, texels);
  const auto white = texture(1, {{255, 255, 255, 255}});
  std::array<bool, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> flat = {};
  for (size_t at = 2; at < program.tokens.size(); at += dxbc::Length(program.tokens, at)) {
    if ((program.tokens[at] & 0x7FF) == dxbc::OP_DCL_RESOURCE && ((program.tokens[at] >> 11) & 0x1F) == 3) {
      flat.at(program.tokens[at + 2]) = true;
    }
  }
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  if (FAILED(device->CreateSamplerState(&sampler_desc, &sampler))) return false;

  // What the game keeps: its depth.
  const D3D11_TEXTURE2D_DESC depth_desc = {SIZE, SIZE, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  D3D11_TEXTURE2D_DESC depth_read_desc = depth_desc;
  depth_read_desc.Usage = D3D11_USAGE_STAGING, depth_read_desc.BindFlags = 0, depth_read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11Texture2D> depth_read;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11RasterizerState> rasterizer;
  if (FAILED(device->CreateTexture2D(&depth_desc, nullptr, &depth)) || FAILED(device->CreateTexture2D(&depth_read_desc, nullptr, &depth_read))
      || FAILED(device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view)) || FAILED(device->CreateRasterizerState(&rasterizer_desc, &rasterizer))) {
    return false;
  }
  const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
  std::vector<uint8_t> kept(size_t{SIZE} * SIZE);
  // The card with this in the mask's place: how many pixels show.
  const auto draw = [&](ID3D11ShaderResourceView* in_mask, const std::array<float, 4>& other, float others) {
    context->ClearState();
    constants.fill(std::vector<std::array<float, 4>>(D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT, {others, others, others, others}));
    for (const auto& [slot, index, component] : dithers) constants[slot][index][component] = 0.f;
    for (const MaskSteps* steps : {static_cast<const MaskSteps*>(&transform), static_cast<const MaskSteps*>(&coverage.limit)}) {
      const auto values = Registers(*steps);
      for (size_t at = 0; at < steps->registers.size(); ++at) constants[steps->registers[at].slot][steps->registers[at].index] = values[at];
    }
    const auto constant_buffer = [](const void* data, size_t bytes) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      device->CreateBuffer(&desc, &init, &buffer);
      return buffer;
    };
    for (UINT slot = 0; slot < constants.size(); ++slot) {
      context->PSSetConstantBuffers(slot, 1, constant_buffer(constants[slot].data(), constants[slot].size() * 16).GetAddressOf());
    }
    context->VSSetConstantBuffers(0, 1, constant_buffer(other.data(), sizeof(other)).GetAddressOf());
    for (UINT slot = 0; slot < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; ++slot) {
      if (flat[slot]) {
        context->PSSetShaderResources(slot, 1, (masked && slot == coverage.mask_slot) ? &in_mask : white.GetAddressOf());
      }
    }
    for (UINT slot = 0; slot < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++slot) context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
    context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    context->OMSetRenderTargets(0, nullptr, depth_view.Get());
    context->RSSetViewports(1, &viewport);
    context->RSSetState(rasterizer.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->Draw(3, 0);
    context->ClearState();
    context->CopyResource(depth_read.Get(), depth.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(depth_read.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    for (UINT y = 0; y < SIZE; ++y) {
      const auto* row = reinterpret_cast<const float*>(static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (UINT x = 0; x < SIZE; ++x) kept[(size_t{y} * SIZE) + x] = row[x] != 1.f ? 1 : 0;
    }
    context->Unmap(depth_read.Get(), 0);
    return std::ranges::count(kept, 1);
  };
  std::vector<std::array<uint8_t, 4>> without_channel = {{255, 255, 255, 255}};
  without_channel[0][coverage.mask_channel] = 0;
  const auto black = texture(1, without_channel);
  std::array<float, 4> inputs = {};
  float others = 0.f;
  bool whole = false;
  bool settled = false;
  for (const std::array<float, 4>& some_inputs :
       {std::array{0.5f, 0.5f, 0.5f, 0.5f}, std::array{0.5f, 0.5f, 0.f, 0.5f}, std::array{0.f, 0.f, 0.f, 0.f}, std::array{1.f, 1.f, 1.f, 1.f},
        std::array{0.f, 0.f, 0.f, 1.f}, std::array{1.f, 1.f, 1.f, 0.f}, std::array{2.f, 2.f, 2.f, 2.f}}) {
    for (const float some_others : {1.f, 0.f, 0.5f, 2.f, 0.1f, 10.f}) {
      if (settled) continue;
      const bool shows = draw(white.Get(), some_inputs, some_others) == kept.size();
      settled = shows && (!masked || draw(black.Get(), some_inputs, some_others) == 0);
      if (settled || (shows && !whole)) {
        inputs = some_inputs, others = some_others;
      }
      whole = whole || shows;
    }
  }
  if (!settled) {
    std::printf(" %s\n", whole ? "whole, but not gone with a black mask: NOT SETTLED" : "whole at none of the inputs and constants tried: NOT SETTLED");
    return !masked;
  }
  const auto shown = draw(mask.Get(), inputs, others);
  if (!masked) {
    std::printf(" the rays' card whole; the game's too with its inputs %g %g %g %g, its constants %g\n", inputs[0], inputs[1], inputs[2],
                inputs[3], others);
    return true;
  }

  // The same card in the rays: the mask's channel in the atlas, the triangle's UVs from rt_vertices.
  constexpr UINT ATLAS = twattila::dlaa_bridge::RT_ATLAS_SIZE;
  // The share of pixels where the rays' card and the game's agree.
  const auto agreement = [&](UINT channel, bool transformed, bool limited) {
    const auto atlas = Atlas(mask.Get(), sampler.Get(), channel, limited ? &coverage.limit : nullptr);
    const std::array<std::array<float, 4>, 3> positions = {{{-1.f, 1.f, 0.5f, 1.f}, {3.f, 1.f, 0.5f, 1.f}, {-1.f, -3.f, 0.5f, 1.f}}};
    const std::array<std::array<float, 2>, 3> uvs = {{{0.f, 0.f}, {2.f, 0.f}, {0.f, 2.f}}};
    const core::Runtime::UvScale range(transform, 0, 3);
    const auto position_view = BufferView(positions.data(), sizeof(positions), DXGI_FORMAT_R32G32B32A32_FLOAT, 3);
    const auto uv_view = BufferView(uvs.data(), sizeof(uvs), DXGI_FORMAT_R32G32_FLOAT, 3);
    const auto range_view = BufferView(&range, sizeof(range), DXGI_FORMAT_R32G32B32A32_UINT, sizeof(range) / 16);
    const auto register_view = BufferView(registers.data(), sizeof(registers), DXGI_FORMAT_R32G32B32A32_UINT, static_cast<UINT>(registers.size()));
    const std::array<ID3D11ShaderResourceView*, 4> views = {position_view.Get(), uv_view.Get(), range_view.Get(), register_view.Get()};
    struct VertexConstants {
      std::array<uint32_t, 4> counts;
      std::array<float, 16> inverse_view_projection;
      std::array<uint32_t, 4> world_part;
    };
    const VertexConstants vertex_constants = {.counts = {3u, 4u, 1u, 0u},
                                              .inverse_view_projection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                              .world_part = {0u, (transformed && !transform.steps.empty()) ? 1u : 0u, 0u, 0u}};
    const D3D11_TEXTURE2D_DESC vertices_desc = {4, 1, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    const auto vertices = Dispatch(__rt_vertices, views, nullptr, &vertex_constants, sizeof(vertex_constants), vertices_desc, 1);

    std::array<DirectX::XMFLOAT2, 3> corners = {};
    D3D11_MAPPED_SUBRESOURCE read = {};
    context->Map(vertices.Get(), 0, D3D11_MAP_READ, 0, &read);
    for (size_t corner = 0; corner < 3; ++corner) {
      const uint32_t packed = std::bit_cast<uint32_t>(static_cast<const float*>(read.pData)[(corner * 4) + 3]);
      corners[corner] = {DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(packed)),
                         DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(packed >> 16))};
    }
    context->Unmap(vertices.Get(), 0);
    context->Map(atlas.Get(), 0, D3D11_MAP_READ, 0, &read);
    size_t same = 0;
    for (UINT y = 0; y < SIZE; ++y) {
      for (UINT x = 0; x < SIZE; ++x) {
        const float b = (static_cast<float>(x) + 0.5f) / SIZE / 2.f;
        const float c = (static_cast<float>(y) + 0.5f) / SIZE / 2.f;
        const float u = (corners[0].x * (1.f - b - c)) + (corners[1].x * b) + (corners[2].x * c);
        const float v = (corners[0].y * (1.f - b - c)) + (corners[1].y * b) + (corners[2].y * c);
        const auto texel = [](float at) { return std::min(static_cast<UINT>((at - std::floor(at)) * ATLAS), ATLAS - 1); };
        const bool in_rays = static_cast<const uint8_t*>(read.pData)[(size_t{texel(v)} * read.RowPitch) + texel(u)] >= 128;
        same += (in_rays == (kept[(size_t{y} * SIZE) + x] != 0)) ? 1 : 0;
      }
    }
    context->Unmap(atlas.Get(), 0);
    return static_cast<double>(same) / (SIZE * SIZE);
  };
  const double agree = agreement(coverage.mask_channel, true, true);
  const double other_channel = agreement((coverage.mask_channel == 3) ? 0 : 3, true, true);
  const double as_it_comes = transform.steps.empty() ? 0. : agreement(coverage.mask_channel, false, true);
  const double at_half = agreement(coverage.mask_channel, true, false);
  const double holes = 100. - (100. * static_cast<double>(shown) / (SIZE * SIZE));
  const bool good = holes > 1. && holes < 99. && agree > 0.97 && other_channel < agree - 0.01 && as_it_comes < agree - 0.01;
  std::printf(" t%u.%c: %.1f %% holes, the rays' card agrees at %.2f %% (CONTROLS: another channel %.1f %%, the UV as it comes %s), cut at %s, at 0.5 %.2f %%%s\n", coverage.mask_slot,
              "xyzw"[coverage.mask_channel], holes, 100. * agree, 100. * other_channel,
              as_it_comes == 0. ? "is the UV" : std::format("{:.1f} %", 100. * as_it_comes).c_str(),
              coverage.limit.steps.empty() ? "no limit known" : std::format("{:.4f}", -offset / factor).c_str(), 100. * at_half, good ? "" : " FAIL");
  return good;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2 && argc != 4) {
    std::printf("usage: tests.exe <repository> [<dump folder> <masked_ps.tsv> | --cards <cards.tsv>]\n");
    return 2;
  }
  const std::string repository = argv[1];
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  if (argc == 4 && std::string_view(argv[2]) == "--cards") {
    std::ifstream list(argv[3]);
    size_t cards = 0;
    size_t bad = 0;
    for (std::string line; std::getline(list, line);) {
      const size_t path = line.find('\t') + 1;
      const size_t kind = line.rfind('\t') + 1;
      if (path == 0 || kind <= path) continue;
      const auto code = ReadFile(line.substr(path, kind - 1 - path));
      ++cards;
      bad += (!code.empty() && Card(line.substr(0, path - 1), code, line.compare(kind, 6, "masked") == 0)) ? 0 : 1;
    }
    std::printf("part 7: %zu cards, %zu not as expected\n", cards, bad);
    CHECK(cards > 0 && bad == 0);
    std::printf("PASS\n");
    return 0;
  }
  core::PixelCoverage coverage;
  const auto masked = Bind(VERTEX_LIMIT, &coverage);
  CHECK(masked && coverage.coverage == core::Coverage::MASKED && coverage.uv_semantic == "TEXCOORD" && coverage.uv_index == 0);

  // 1. Host::leaf_cutoff.
  const std::array<SceneShader, 2> listed = {SceneShader{.hash = 1, .alpha_cutoff = 0.01f}, SceneShader{.hash = 2}};
  for (const bool replayed : {false, true}) {
    const auto install = [replayed](const Host& host, std::span<const SceneShader> shaders) {
      if (replayed) {
        twattila::rt_scene::InstallReplayedScene(host);
      } else {
        twattila::rt_scene::InstallScene(shaders, host);
      }
    };
    install(Host{.scene_draw = NoDraw, .leaf_cutoff = 0.333f}, {});
    SceneShader shader;
    CHECK(twattila::rt_scene::SceneCoverage(context.Get(), &shader));
    CHECK(shader.foliage && shader.mask_limit == nullptr && shader.alpha_cutoff == 0.333f && core::leaf_cutoff == 0.333f);
    // CONTROL: the rule before for this host (no listed shaders: 0).
    const float before = 0.f;
    CHECK(before != core::leaf_cutoff);
    // Default: as before.
    install(Host{.scene_draw = NoDraw}, {});
    SceneShader plain;
    SceneShader own = {.alpha_cutoff = 0.01f};
    CHECK(twattila::rt_scene::SceneCoverage(context.Get(), &plain) && twattila::rt_scene::SceneCoverage(context.Get(), &own));
    CHECK(plain.foliage && plain.alpha_cutoff == 0.f && own.alpha_cutoff == 0.01f && core::leaf_cutoff == 0.f);
    std::printf("part 1 (%s): host 0.333: draw %.3f, bridge %.3f (CONTROL the rule before: %.3f); default: draw %.3f / own %.3f kept, bridge %.3f\n",
                replayed ? "InstallReplayedScene" : "InstallScene", shader.alpha_cutoff, 0.333f, before, plain.alpha_cutoff, own.alpha_cutoff,
                core::leaf_cutoff);
  }
  // Listed shaders (the TW games: no scene_draw): their largest cut-off, as before.
  twattila::rt_scene::InstallScene(listed, Host{});
  CHECK(core::leaf_cutoff == 0.01f);
  twattila::rt_scene::InstallScene(listed, Host{.leaf_cutoff = 0.333f});
  CHECK(core::leaf_cutoff == 0.333f);
  std::printf("part 1: listed shaders 0.01 -> bridge %.3f as before; with the host's 0.333 the larger\n", 0.01f);

  // 2. ClassifyCoverage.
  struct Shape {
    const char* name;
    const char* source;
    core::Coverage coverage;
    UINT slot = 0;
    UINT channel = 3;
    UINT uv_index = 0;
    UINT uv_component = 0;
    std::array<float, 6> matrix = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
    std::array<float, 2> line = {1.f, -0.3333f};  // its cut-off, Line's; 0, 0: not known
  };
  constexpr auto SOLID = core::Coverage::SOLID, LEFT_OUT = core::Coverage::LEFT_OUT;
  const auto place = [](UINT component, UINT step_slot, UINT step) {
    const float at = Constant(1, 5, component) + Constant(3, 8, 0) + Constant(1, 5, 2) + Constant(3, 8, 0);
    const float share = at / Constant(3, 8, 0);
    const float size = Constant(3, step_slot, step);
    return (std::nearbyint((share - std::floor(share)) * 10.f) * size) + size;
  };
  const float sine = std::sin(Constant(0, 0, 2)), cosine = std::cos(Constant(0, 0, 2));
  const std::array<Shape, 34> shapes = {{
      {"unscaled", MASKED, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {Constant(1, 9, 1), -0.3333f}},
      {"x cb1[1].xy", SCALED_XY, core::Coverage::MASKED, 0, 3, 0, 0, {Constant(1, 1, 0), 0.f, 0.f, 0.f, Constant(1, 1, 1), 0.f}, {Constant(1, 9, 1), -0.3333f}},
      {"x cb1[11].zz", SCALED_ZZ, core::Coverage::MASKED, 0, 3, 0, 0, {Constant(1, 11, 2), 0.f, 0.f, 0.f, Constant(1, 11, 2), 0.f}, {Constant(1, 14, 0), -0.3333f}},
      {"x cb1[1].xy + cb1[2].zw", MOVED, core::Coverage::MASKED, 0, 3, 0, 0,
       {Constant(1, 1, 0), 0.f, Constant(1, 2, 2), 0.f, Constant(1, 1, 1), Constant(1, 2, 3)}},
      {"t2's red at zw x 3", OTHER_CHANNEL, core::Coverage::MASKED, 2, 0, 1, 2, {3.f, 0.f, 0.f, 0.f, 3.f, 0.f}, {1.f, -0.5f}},
      {"parallax", PARALLAX, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {1.f, -0.5f}},
      {"moved, then scaled", MOVED_THEN_SCALED, core::Coverage::MASKED, 0, 3, 0, 0,
       {Constant(0, 2, 0), 0.f, Constant(0, 1, 0) * Constant(0, 2, 0), 0.f, Constant(0, 2, 1), Constant(0, 1, 1) * Constant(0, 2, 1)}, {}},
      {"at wz", OTHER_WAY_ROUND, core::Coverage::MASKED, 0, 3, 0, 2, {0.f, 1.f, 0.f, 1.f, 0.f, 0.f}},
      {"turned", TURNED, core::Coverage::MASKED, 0, 3, 0, 0,
       {Constant(1, 3, 0) * Constant(1, 1, 0), Constant(1, 3, 0) * Constant(1, 1, 1),
        Constant(1, 3, 0) * (0.5f - (0.5f * (Constant(1, 1, 0) + Constant(1, 1, 1)))), Constant(1, 3, 1) * Constant(1, 2, 0),
        Constant(1, 3, 1) * Constant(1, 2, 1), Constant(1, 3, 1) * (0.5f - (0.5f * (Constant(1, 2, 0) + Constant(1, 2, 1))))}, {1.f, -0.3333f}},
      {"turned by an angle", TURNED_BY_ANGLE, core::Coverage::MASKED, 0, 3, 0, 0,
       {Constant(0, 0, 0) * cosine, Constant(0, 0, 1) * sine, 0.5f - (0.5f * (cosine + sine)), -Constant(0, 0, 0) * sine, Constant(0, 0, 1) * cosine,
        0.5f - (0.5f * (cosine - sine))}},
      {"one of ten places", OBJECTS_PLACE, core::Coverage::MASKED, 0, 3, 0, 0, {Constant(3, 1, 0), 0.f, place(0, 8, 3), 0.f, Constant(3, 1, 1), place(1, 9, 2)}},
      {"blended by a vertex", BLENDED, core::Coverage::MASKED, 0, 0, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {}},
      {"a sail", SAIL, core::Coverage::MASKED, 1, 0, 1, 0, {Constant(0, 0, 0), 0.f, 0.f, 0.f, 1.f, 0.f}, {1.f, -0.5f}},
      {"cut at a register", REGISTER_LIMIT, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {2.f, -Constant(2, 3, 0)}},
      {"a mask in a dissolve", DISSOLVED_MASK, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {1.f, -0.4f}},
      {"with UE4's dither", DITHERED, core::Coverage::MASKED, 0, 0, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {1.f, (0.166667f * 2.5f) - 0.8333f}},
      {"a leaf with snow", SNOW, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {1.f, -0.1961f}},
      {"a comparison's 1 or 0", ONE_OR_ZERO, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {1.f, -0.251f}},
      {"dropped where not 0", NOT_ZERO, core::Coverage::MASKED, 0, 0, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {-1.f, 0.5f / 255.f}},
      {"a burning panel", BURN, SOLID},
      {"a colour's sum", COLOUR_SUM, SOLID},
      {"a limb cut off", LIMB, SOLID},
      {"a picked channel", PICKED, LEFT_OUT},
      {"a flowing UV", FLOW, LEFT_OUT},
      {"kept below 0.7", KEPT_BELOW, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {-1.f, 0.7f}},
      {"cut at a vertex' value", VERTEX_LIMIT, core::Coverage::MASKED, 0, 3, 0, 0, {1.f, 0.f, 0.f, 0.f, 1.f, 0.f}, {}},
      {"a shroud over the map", SHROUD, SOLID},
      {"at the screen's place", SCREEN_PLACE, SOLID},
      {"a dissolve", DISSOLVE, SOLID},
      {"a see-through hole", SEE_THROUGH, SOLID},
      {"a detail level's fade", DETAIL_FADE, SOLID},
      {"a dither over the screen", DITHER, SOLID},
      {"a glow", EFFECT, LEFT_OUT},
      {"CONTROL x frac(computed)", COMPUTED, LEFT_OUT},
  }};
  std::array<ComPtr<ID3D11PixelShader>, shapes.size()> bound;
  std::array<core::PixelCoverage, shapes.size()> coverages;
  bool all_as_expected = true;
  for (size_t i = 0; i < shapes.size(); ++i) {
    const Shape& expected = shapes[i];
    core::PixelCoverage& found = coverages[i];
    bound[i] = Bind(expected.source, &found);
    CHECK(bound[i]);
    const bool same = found.coverage == expected.coverage
                      && (found.coverage != core::Coverage::MASKED
                          || (found.mask_slot == expected.slot && found.mask_channel == expected.channel && found.uv_semantic == "TEXCOORD"
                              && found.uv_index == expected.uv_index && found.uv_component == expected.uv_component && Near(Matrix(found.transform), expected.matrix)
                              && Near(Line(found.limit), expected.line)));
    all_as_expected = all_as_expected && same;
    const auto [factor, offset] = Line(found.limit);
    std::printf("part 2: %-26s %s, %zu registers, %zu steps, dropped where %g x mask + %g < 0 %s\n", expected.name,
                found.coverage == core::Coverage::MASKED ? "masked" : (found.coverage == LEFT_OUT ? "left out" : "solid"), found.transform.registers.size(),
                found.transform.steps.size(), factor, offset, same ? "" : "NOT AS EXPECTED");
  }
  CHECK(all_as_expected);

  // 3. SceneCoverage: a mask at a moved UV stays out unless the host moves UVs; then in, with its transform.
  context->PSSetShader(bound[3].Get(), nullptr, 0);
  twattila::rt_scene::InstallReplayedScene(Host{.scene_draw = NoDraw, .leaf_cutoff = 0.333f});
  SceneShader out;
  CHECK(!twattila::rt_scene::SceneCoverage(context.Get(), &out));
  twattila::rt_scene::InstallReplayedScene(Host{.scene_draw = NoDraw, .leaf_cutoff = 0.333f, .mask_uv_scales = true});
  SceneShader in;
  CHECK(twattila::rt_scene::SceneCoverage(context.Get(), &in));
  CHECK(in.foliage && in.mask_transform != nullptr && *in.mask_transform == coverages[3].transform);
  // Its own cut-off, not the host's.
  CHECK(in.mask_limit != nullptr && *in.mask_limit == coverages[3].limit && in.alpha_cutoff == 0.f);
  context->PSSetShader(bound[4].Get(), nullptr, 0);
  SceneShader other;
  CHECK(twattila::rt_scene::SceneCoverage(context.Get(), &other) && other.mask_slot == 2 && other.mask_channel == 0 && other.uv_component == 2);
  context->PSSetShader(bound[0].Get(), nullptr, 0);
  SceneShader unscaled;
  CHECK(twattila::rt_scene::SceneCoverage(context.Get(), &unscaled) && unscaled.mask_transform == nullptr && unscaled.mask_channel == 3);
  std::printf("part 3: scaled mask: left out by default, in with Host::mask_uv_scales; slot, channel and UV handed on\n");

  // 4. rt_vertices on the GPU, this add-on's (RT_VERTICES_UV_SCALES) against the plain build (the include before): 4096
  //    clip-space vertices (identity camera), UVs 0.1 .. 1.1; ranges [100, 400), [1000, 1003), [4000, 4096) and more with part 2's
  //    transforms. Expected: the plain build's output with those UVs moved on the CPU, the packed halves at most one step apart (the
  //    card's sums and sines are not the CPU's). No ranges: the plain build's bits. CONTROL: the plain build with the ranges bound
  //    leaves them.
  {
    constexpr UINT VERTICES = 4096;
    constexpr UINT WIDTH = 1024;
    std::vector<std::array<float, 4>> positions(VERTICES);
    std::vector<std::array<float, 2>> uvs(VERTICES);
    for (UINT i = 0; i < VERTICES; ++i) {
      positions[i] = {(i % 64) / 32.f - 1.f, (i / 64) / 32.f - 1.f, 0.5f, 1.f};
      uvs[i] = {0.1f + (0.001f * static_cast<float>(i % 1000)), 1.1f - (0.0007f * static_cast<float>(i % 1300))};
    }
    std::vector<core::Runtime::UvScale> ranges;
    std::vector<std::array<float, 4>> registers;
    std::vector<std::array<float, 2>> scaled_uvs = uvs;
    uint32_t moved_vertices = 0;
    for (const auto& [shape, first, count] : {std::array<uint32_t, 3>{1, 100, 300}, {4, 1000, 3}, {8, 1500, 256}, {9, 2000, 30}, {10, 3001, 513}, {7, 4000, 96}}) {
      const MaskTransform& transform = coverages[shape].transform;
      ranges.emplace_back(transform, first, count);
      std::ranges::copy(Registers(transform), std::back_inserter(registers));
      const auto matrix = Matrix(transform);
      moved_vertices += count;
      for (uint32_t i = first; i < first + count; ++i) {
        const auto [u, v] = uvs[i];
        scaled_uvs[i] = {(matrix[0] * u) + (matrix[1] * v) + matrix[2], (matrix[3] * u) + (matrix[4] * v) + matrix[5]};
      }
    }
    const auto captured = BufferView(positions.data(), VERTICES * 16, DXGI_FORMAT_R32G32B32A32_FLOAT, VERTICES);
    const auto captured_uv = BufferView(uvs.data(), VERTICES * 8, DXGI_FORMAT_R32G32_FLOAT, VERTICES);
    const auto scaled_uv = BufferView(scaled_uvs.data(), VERTICES * 8, DXGI_FORMAT_R32G32_FLOAT, VERTICES);
    const auto range_view = BufferView(ranges.data(), static_cast<UINT>(ranges.size() * sizeof(ranges[0])), DXGI_FORMAT_R32G32B32A32_UINT,
                                   static_cast<UINT>(ranges.size() * sizeof(ranges[0]) / 16));
    const auto register_view = BufferView(registers.data(), static_cast<UINT>(registers.size() * 16), DXGI_FORMAT_R32G32B32A32_UINT,
                                      static_cast<UINT>(registers.size()));
    const D3D11_TEXTURE2D_DESC out_desc = {WIDTH, VERTICES / WIDTH, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    ComPtr<ID3D11Texture2D> out;
    ComPtr<ID3D11UnorderedAccessView> out_uav;
    CHECK(SUCCEEDED(device->CreateTexture2D(&out_desc, nullptr, &out)) && SUCCEEDED(device->CreateUnorderedAccessView(out.Get(), nullptr, &out_uav)));
    D3D11_TEXTURE2D_DESC read_desc = out_desc;
    read_desc.Usage = D3D11_USAGE_STAGING, read_desc.BindFlags = 0, read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> read;
    CHECK(SUCCEEDED(device->CreateTexture2D(&read_desc, nullptr, &read)));
    // rt_core's VertexConstants: counts (w: all are clip-space ones), the inverse view-projection (identity), world_part (y the ranges).
    struct VertexConstants {
      std::array<uint32_t, 4> counts;
      std::array<float, 16> inverse_view_projection;
      std::array<uint32_t, 4> world_part;
    };
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(VertexConstants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> constants;
    CHECK(SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, &constants)));
    const auto run = [&](ID3D11ComputeShader* shader, ID3D11ShaderResourceView* uv, uint32_t range_count) {
      const VertexConstants values = {.counts = {VERTICES, WIDTH, 1u, VERTICES},
                                      .inverse_view_projection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                      .world_part = {0u, range_count, 0u, 0u}};
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      const std::array<ID3D11ShaderResourceView*, 4> views = {captured.Get(), uv, range_view.Get(), register_view.Get()};
      context->CSSetShader(shader, nullptr, 0);
      context->CSSetShaderResources(0, 4, views.data());
      context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, out_uav.GetAddressOf(), nullptr);
      context->Dispatch((VERTICES + 255) / 256, 1, 1);
      context->ClearState();
      context->CopyResource(read.Get(), out.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped);
      std::vector<uint32_t> words(size_t{VERTICES} * 4);
      for (UINT y = 0; y < VERTICES / WIDTH; ++y) {
        std::memcpy(words.data() + (size_t{y} * WIDTH * 4), static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH * 16);
      }
      context->Unmap(read.Get(), 0);
      return words;
    };
    ComPtr<ID3D11ComputeShader> built;
    CHECK(SUCCEEDED(device->CreateComputeShader(__rt_vertices.data(), __rt_vertices.size(), nullptr, &built)));
    // The plain build: the shared source without RT_VERTICES_UV_SCALES, as the build compiles it.
    const std::wstring source = std::wstring(repository.begin(), repository.end()) + L"\\src\\games\\twattila\\rt_vertices.cs_5_0.hlsl";
    const std::array<D3D_SHADER_MACRO, 3> macros = {{{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}}};
    ComPtr<ID3DBlob> plain_code;
    ComPtr<ID3DBlob> errors;
    CHECK(SUCCEEDED(D3DCompileFromFile(source.c_str(), macros.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                                       D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &plain_code, &errors)));
    ComPtr<ID3D11ComputeShader> plain;
    CHECK(SUCCEEDED(device->CreateComputeShader(plain_code->GetBufferPointer(), plain_code->GetBufferSize(), nullptr, &plain)));
    const auto differing = [](const std::vector<uint32_t>& left, const std::vector<uint32_t>& right) {
      size_t count = 0;
      for (size_t i = 0; i < left.size(); ++i) count += left[i] != right[i] ? 1 : 0;
      return count;
    };
    // The same but for the UVs' halves, one step apart at most.
    const auto far_apart = [](const std::vector<uint32_t>& left, const std::vector<uint32_t>& right) {
      size_t count = 0;
      for (size_t i = 0; i < left.size(); ++i) {
        const auto half_apart = [&](uint32_t shift) { return std::abs(static_cast<int>((left[i] >> shift) & 0xFFFF) - static_cast<int>((right[i] >> shift) & 0xFFFF)); };
        // Next to 0 the steps are finer than the sums' own error.
        const auto value_apart = [&](uint32_t shift) {
          return std::abs(DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(left[i] >> shift))
                          - DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(right[i] >> shift)));
        };
        const bool uv_near = i % 4 == 3 && (half_apart(0) <= 1 || value_apart(0) < 1e-5f) && (half_apart(16) <= 1 || value_apart(16) < 1e-5f);
        count += (left[i] != right[i] && !uv_near) ? 1 : 0;
      }
      return count;
    };
    const auto expected = run(plain.Get(), scaled_uv.Get(), 0);
    const auto none = run(built.Get(), captured_uv.Get(), 0);
    const auto plain_none = run(plain.Get(), captured_uv.Get(), 0);
    const auto scaled = run(built.Get(), captured_uv.Get(), static_cast<uint32_t>(ranges.size()));
    const auto control = run(plain.Get(), captured_uv.Get(), static_cast<uint32_t>(ranges.size()));
    const size_t none_apart = differing(none, plain_none);
    const size_t scaled_apart = far_apart(scaled, expected);
    const size_t control_apart = far_apart(control, expected);
    std::printf("part 4: rt_vertices, no ranges: %zu of %u values apart from the plain build; %zu ranges: %zu apart from the CPU's sums "
                "(CONTROL the plain build with them: %zu apart, %u vertices moved)\n",
                none_apart, VERTICES * 4, ranges.size(), scaled_apart, control_apart, moved_vertices);
    CHECK(none_apart == 0 && scaled_apart == 0 && control_apart > moved_vertices / 2);
  }

  // 5. AtlasSlice itself, with a game's shaders as ClassifyCoverage reads them and their material's constant buffer bound at an offset
  //    (PSSetConstantBuffers1): a ramp from 0 to 1 in alpha, from 1 to 0 in red, kept at the helper's 0.5 from each shader's own
  //    cut-off on, a slice for each. An object's opacity below 1 leaves the mask whole; a constant that is not bound gives the
  //    host's one cut-off. BoundConstant is what Capture copies a moved UV's registers by.
  {
    constexpr UINT SIZE = 1024;
    constexpr UINT ATLAS = twattila::dlaa_bridge::RT_ATLAS_SIZE;
    constexpr UINT FIRST = 16;
    constexpr UINT COUNT = 16;
    std::vector<std::array<uint16_t, 4>> ramp(size_t{SIZE} * SIZE);
    for (size_t i = 0; i < ramp.size(); ++i) {
      const auto value = static_cast<uint16_t>(i % SIZE * 65535 / (SIZE - 1));
      ramp[i] = {static_cast<uint16_t>(65535 - value), 0, 65535, value};
    }
    const D3D11_TEXTURE2D_DESC desc = {SIZE, SIZE, 1, 1, DXGI_FORMAT_R16G16B16A16_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {.pSysMem = ramp.data(), .SysMemPitch = SIZE * 8};
    const D3D11_TEXTURE2D_DESC atlas_desc = {ATLAS, ATLAS, 1, 16, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_TEXTURE2D_DESC read_desc = {ATLAS, ATLAS, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
    auto& bridge = twattila::dlaa_bridge::bridge;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11Texture2D> read;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11DeviceContext1> context1;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &init, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))
          && SUCCEEDED(device->CreateTexture2D(&read_desc, nullptr, &read)) && SUCCEEDED(context.As(&context1))
          && SUCCEEDED(device->CreateTexture2D(&atlas_desc, nullptr, &bridge.rt_atlas.texture))
          && SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_atlas.texture.Get(), nullptr, &bridge.rt_atlas.uav)));
    ++bridge.rt_atlas_generation;
    twattila::rt_scene::InstallReplayedScene(Host{.scene_draw = NoDraw, .leaf_cutoff = 0.3333f, .mask_uv_scales = true});
    CHECK(core::PrepareDevice(device.Get()));

    std::array<std::array<float, 4>, 64> material;
    material.fill({0.9f, 0.9f, 0.9f, 0.9f});
    material[FIRST + 3] = {0.55f, 0.3f, 0.f, 0.f};
    material[FIRST + 5] = {0.f, 0.f, 0.5f, 0.f};
    const D3D11_BUFFER_DESC material_desc = {.ByteWidth = sizeof(material), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                                             .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    const D3D11_SUBRESOURCE_DATA material_data = {.pSysMem = material.data()};
    ComPtr<ID3D11Buffer> material_buffer;
    CHECK(SUCCEEDED(device->CreateBuffer(&material_desc, &material_data, &material_buffer)));

    struct Cut {
      const char* name;
      const char* clip;
      float kept_from;
      bool bound = true;
      bool vertex = false;  // its register the vertex shader's (Ryse's PBAlphaTest)
    };
    constexpr std::array<Cut, 10> CUTS = {{
        {"alpha - c[3].y", "clip(t.Sample(s, uv).a - c[3].y);", 0.3f},
        {"alpha - c[3].y x c[5].z", "clip(t.Sample(s, uv).a - c[3].y * c[5].z);", 0.15f},
        {"alpha - 0.7", "clip(t.Sample(s, uv).a - 0.7);", 0.7f},
        {"red - 0.2 (kept up to 0.8)", "clip(t.Sample(s, uv).r - 0.2);", 0.f},
        {"alpha x an opacity of 0.55", "clip(t.Sample(s, uv).a * c[3].x - 0.5);", 0.5f},
        {"(alpha - 0.6) x 0.55", "clip((t.Sample(s, uv).a - 0.6) * c[3].x);", 0.6f},
        {"alpha below 1 dropped", "if (t.Sample(s, uv).a < 1) discard;", 1.f},
        {"alpha - c[4].w, not bound", "clip(t.Sample(s, uv).a - c[4].w);", 0.3333f, false},
        {"alpha - c[4].x + c[3].y, not bound", "clip(t.Sample(s, uv).a - c[4].x + c[3].y);", 0.3333f, false},
        {"alpha - the vertex shader's c[5].z", "clip(t.Sample(s, uv).a - c[5].z);", 0.5f, false, true},
    }};
    std::array<core::PixelCoverage, CUTS.size()> found;
    std::vector<uint32_t> slices;
    // The value the ramp's `slice` is kept from.
    const auto kept_from = [&](uint32_t slice) {
      context->CopySubresourceRegion(read.Get(), 0, 0, 0, 0, bridge.rt_atlas.texture.Get(), slice, nullptr);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return -1.f;
      // Between the ramp's ends, whose filter wraps.
      const std::span row(static_cast<const uint8_t*>(mapped.pData) + (ATLAS / 128), ATLAS - (ATLAS / 64));
      const auto first = std::ranges::find_if(row, [](uint8_t texel) { return texel >= 128; }) - row.begin();
      context->Unmap(read.Get(), 0);
      return ((static_cast<float>(first) + 0.5f) / ATLAS) + (1.f / 128);
    };
    bool all_there = true;
    for (size_t i = 0; i < CUTS.size(); ++i) {
      const Cut& cut = CUTS[i];
      const std::string source = std::format("Texture2D t : register(t0); SamplerState s; cbuffer m : register(b2) {{ float4 c[8]; }}\n"
                                             "void main(float4 p : SV_Position, float2 uv : TEXCOORD0) {{ {} }}", cut.clip);
      CHECK(Bind(source.c_str(), &found[i]) && found[i].coverage == core::Coverage::MASKED && !found[i].limit.steps.empty());
      ID3D11Buffer* const none = nullptr;
      context1->PSSetConstantBuffers1(2, 1, cut.bound ? material_buffer.GetAddressOf() : &none, &FIRST, &COUNT);
      context1->VSSetConstantBuffers1(2, 1, cut.vertex ? material_buffer.GetAddressOf() : &none, &FIRST, &COUNT);
      if (cut.vertex) {
        for (auto& constant : found[i].limit.registers) constant.vertex = true;
        found[i].limit.key = twattila::rt_scene::LimitKey(found[i].limit);
      }
      uint32_t slice = 0;
      CHECK(core::AtlasSlice(context.Get(), view.Get(), {.hash = 1, .mask_channel = found[i].mask_channel}, &found[i].limit, &slice));
      slices.push_back(slice);
      const float from = kept_from(slice);
      const bool there = std::abs(from - std::clamp(cut.kept_from, 1.f / 128, 1.f - (1.f / 128))) < 0.01f;
      all_there = all_there && there;
      std::printf("part 5: %-34s slice %u, kept from %.4f (%.4f)%s\n", cut.name, slice, from, cut.kept_from, there ? "" : " NOT AS EXPECTED");
    }
    // A material's own cut-off (PixelMask::limit) wins over its row's (0.7 here): the sprite soldiers', 96 / 255.
    uint32_t sprite_slice = 0;
    CHECK(core::AtlasSlice(context.Get(), view.Get(), {.hash = 1, .mask_limit = &found[2].limit}, &twattila::rt_scene::SPRITE_SOLDIER_LIMIT, &sprite_slice));
    slices.push_back(sprite_slice);
    const float sprite_from = kept_from(sprite_slice);
    std::printf("part 5: the sprite soldiers' own cut-off slice %u, kept from %.4f (0.3765)\n", sprite_slice, sprite_from);
    CHECK(std::abs(sprite_from - 0.3765f) < 0.01f);
    std::ranges::sort(slices);
    CHECK(all_there && std::ranges::adjacent_find(slices) == slices.end());
    context->ClearState();
  }

  // 8. rt_atlas with a shader's own cut-off (AtlasLimit): a ramp from 0 to 1, kept at the helper's 0.5 where the shader keeps it, for
  //    every part 2 mask with one and for a few numbers (LimitAt: a table's). CONTROLS: the ramp without the cut-off is cut at 0.5; a
  //    cut-off that would drop everything (a constant not set yet) is AtlasLimit's own, 0.5 here.
  {
    constexpr UINT SIZE = 256;
    constexpr UINT ATLAS = twattila::dlaa_bridge::RT_ATLAS_SIZE;
    std::vector<uint16_t> ramp(size_t{SIZE} * SIZE);
    for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = static_cast<uint16_t>(i % SIZE * 257);
    const D3D11_TEXTURE2D_DESC desc = {SIZE, SIZE, 1, 1, DXGI_FORMAT_R16_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {.pSysMem = ramp.data(), .SysMemPitch = SIZE * 2};
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11SamplerState> sampler;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &init, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))
          && SUCCEEDED(device->CreateSamplerState(&sampler_desc, &sampler)));
    // The first and the last kept texel of a row (between the ramp's ends, whose filter wraps).
    const auto kept = [&](const MaskLimit* limit) {
      const auto atlas = Atlas(view.Get(), sampler.Get(), 0, limit);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      context->Map(atlas.Get(), 0, D3D11_MAP_READ, 0, &mapped);
      const std::span row(static_cast<const uint8_t*>(mapped.pData), ATLAS);
      std::array<float, 2> ends = {1.f, 0.f};
      for (UINT x = ATLAS / 128; x < ATLAS - (ATLAS / 128); ++x) {
        if (row[x] < 128) continue;
        const float at = (((static_cast<float>(x) + 0.5f) / ATLAS * SIZE) - 0.5f) / (SIZE - 1);
        ends = {std::min(ends[0], at), std::max(ends[1], at)};
      }
      context->Unmap(atlas.Get(), 0);
      return ends;
    };
    std::vector<MaskLimit> limits;
    for (const core::PixelCoverage& found : coverages) {
      if (!found.limit.steps.empty()) limits.push_back(found.limit);
    }
    for (const float at : {0.0039f, 0.05f, 0.18f, 0.7f, 0.95f}) limits.push_back(twattila::rt_scene::LimitAt(at));
    const auto plain = kept(nullptr);
    const auto unset = kept(std::array{twattila::rt_scene::LimitAt(1.5f)}.data());
    float worst = 0.f;
    float worst_plain = 0.f;
    for (const MaskLimit& limit : limits) {
      const auto [factor, offset] = Line(limit);
      const float at = -offset / factor;
      const auto [first, last] = kept(&limit);
      const float apart = std::abs(((factor > 0.f) ? first : last) - std::clamp(at, 1.f / 128, 1.f - (1.f / 128)));
      worst = std::max(worst, apart);
      worst_plain = std::max(worst_plain, std::abs(plain[0] - at));
      std::printf("part 8: %g x mask + %g: kept from %.4f to %.4f, its cut-off %.4f\n", factor, offset, first, last, at);
    }
    std::printf("part 8: %zu cut-offs, the atlas' at most %.4f away (CONTROLS: without one kept from %.4f on, up to %.4f away; one of 1.5: from %.4f on)\n",
                limits.size(), worst, plain[0], worst_plain, unset[0]);
    CHECK(worst < 0.01f && std::abs(plain[0] - 0.5f) < 0.01f && worst_plain > 0.4f && unset == plain);
  }

  // 6. Tales' dumped masks against the scanner's table (its scale: (slot, register, 'uv components') or None).
  if (argc == 4) {
    std::ifstream table(argv[3]);
    std::string line;
    int masks = 0, scaled_table = 0, scaled_found = 0, unscaled_kept = 0, left_out = 0, wrong = 0;
    while (std::getline(table, line)) {
      std::vector<std::string> fields;
      std::stringstream row(line);
      for (std::string field; std::getline(row, field, '\t');) fields.push_back(field);
      if (fields.size() < 5 || fields[4] != "mask") continue;
      const auto code = ReadFile(std::string(argv[2]) + "\\0x" + fields[0] + ".ps_5_0.cso");
      if (code.empty()) continue;
      ++masks;
      const core::PixelCoverage found = core::ClassifyCoverage(code);
      std::array<float, 6> expected = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
      if (fields[2] != "None") {
        ++scaled_table;
        unsigned table_slot = 0, table_register = 0;
        char u = 'x', v = 'y';
        std::sscanf(fields[2].c_str(), "(%u, %u, '%c%c')", &table_slot, &table_register, &u, &v);
        const auto component = [](char c) { return static_cast<UINT>(c == 'w' ? 3 : c - 'x'); };
        expected[0] = Constant(table_slot, table_register, component(u));
        expected[4] = Constant(table_slot, table_register, component(v));
      }
      if (found.coverage != core::Coverage::MASKED) {
        ++left_out;
        std::printf("part 6: %s left out (table: %s)\n", fields[0].c_str(), fields[2].c_str());
        continue;
      }
      if (!Near(Matrix(found.transform), expected)) {
        ++wrong;
        std::printf("part 6: %s: %zu registers, the table's %s\n", fields[0].c_str(), found.transform.registers.size(), fields[2].c_str());
      } else if (fields[2] != "None") {
        ++scaled_found;
      } else {
        ++unscaled_kept;
      }
    }
    std::printf("part 6: %d dumped masks: %d of the table's %d scaled ones masked at its register (left out before), %d unscaled masked as before, "
                "%d left out, %d at another register\n",
                masks, scaled_found, scaled_table, unscaled_kept, left_out, wrong);
    CHECK(masks > 0 && scaled_found > 0 && wrong == 0);
  }
  std::printf("PASS\n");
  return 0;
}
