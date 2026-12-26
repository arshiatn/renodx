// Pharaoh's (src/games/twpharaohdynasties) shadow-map table and ray-traced captures against the game's own bytes.
// tests.exe <the game's dumped csos> <the add-on's built csos (build\twpharaohdynasties.include\embed)> [Pharaoh.exe]
// 1. The campaign's trees (rigidcampaigntrees vs40_main 16D14106, Troy's 07321725 line for line): the capture
//    (rt_capture_campaign_trees, Troy's) from random instanced vertices: its world the game's TEXCOORD0, its UV TEXCOORD0's
//    (o3.xy) as halves; CONTROL an instance row a metre off. Their shadow pass 81696642 through Troy's outside-view geometry
//    shader (RT_WORLD_UV + RT_COLOUR) with every triangle outside the main view: each corner its TEXCOORD0 world and the UV;
//    CONTROL Warhammer II's RT_WORLD_UV (no COLOR0 member) on the same vertex shader differs.
//    The palms (1C4B8681, one vertex shader for both passes) through Warhammer II's: outside the view each corner its TEXCOORD0 world and its
//    UV, in the view every triangle on its first corner; the scene's table has that row. CONTROL Troy's (with a COLOR0) differs.
// 2. Three Shadow Cascades Under Rays (shadow_map.hpp) over the shadow setup's table as Pharaoh.exe ships it (read from disk,
//    its sections mapped by hand; no relocation in these bytes), in a page of ours as the found rows: the patterns once; the
//    setup stores a row's first field at +0x168 and the cascade getter reads the same table's first field (the count); off,
//    Set writes Shadow Map Size's bytes alone; on, the three rows above Medium (qualities 3-5, 4 cascades each) take Medium's
//    count (3), nothing else; off again and the game's size: the game's bytes; CONTROL: a Medium of 4 or of 0, none written.
//    Printed: the last split of the battle's and the campaign's highest quality (the shadow distance) with 4 and with 3.
// 3. The placed ropes (rope vs40_main_rigid 655AB38D): the capture (rt_capture_rope_rigid, make_wind_motion_vs.py :world_view)
//    from random ropes near the camera: its world through the camera's view_projection is the game's SV_Position within 1e-4
//    of w; CONTROL: the rope's middle (the game's TEXCOORD5, before its camera-facing offset) misses that tolerance, every one.
// 4. The campaign's vegetation (rigidcampaignvegetation vs40_main E7792B60, Troy's 04C7C807 with its wind constants at other
//    offsets): the capture (rt_capture_campaign_vegetation) from 256 random vertices with the camera and a blowing wind: its
//    world x the view-projection is the game's SV_Position (to the float rounding of its terms), its w the UV (POSITION0.w,
//    NORMAL0.w) as two halves; CONTROL the capture a second later differs (the wind is in play).
// 5. The fur-clad units (weighted4_fur_alpha vs40_main_4_bones_fur 621E86DD): the capture (rt_capture_unit_4_bones_fur) from
//    random skinned vertices is the game's TEXCOORD0 (the skinned position plus the fur's sway); CONTROL 4A716936's capture
//    (no sway) differs.
// 6. The 8-bone models (weightedcommon vs40_main_8_bones F81881EB): from random 8-bone vertices (bone bytes 0-5, some weights
//    under 1/256) the capture (rt_capture_unit_8_bones) is the game's TEXCOORD0 and the motion shader's
//    (motion_unit_weightedcommon_f818) SV_Position the game's; CONTROL the game's with every bone byte 0 differs.
// 7. Dead Unit Detail (dead_units.hpp) over Pharaoh.exe as it ships (read from disk): its pattern once, in a code section;
//    at TEST_OFFSET the game's comiss xmm0, xmm10 and jb (the 6 bytes Detours takes); the stub's jnz, mulss and slot jump
//    land where its offsets say. amd64: the Detours path on a copy of the code around the match in executable memory:
//    Install changes those 6 bytes alone, its jump reaches the stub, the stub's slot holds a trampoline of the game's
//    comiss, its jb to the sprite path and a jump back after the jb; the slider's scale lands in the stub; Uninstall puts
//    the bytes back. CONTROL: the comiss made a ucomiss: the pattern finds none in the file, Install patches nothing.
// 8. Every engine value has one option: no name of the Graphics sliders (addon.cpp) in more_tests.h's rows.
// 9. VFX and Fire Brightness (vfx_brightness.hpp) on all of its shaders: the game's program and one mad at its place; drawn with
//    random inputs the game's bits at 1, with nothing at cb7 and with the other slider; at 2 a light exactly twice the game's.
// 10. Fog Strength (fog_strength.hpp) on all of its shaders: the game's bits at 1; else the opacity x the strength, at most 1, the
//    fog's own colour kept; CONTROL: values where x the strength alone (the older form) goes past that colour.
// 11. Fog Shadows' copies (battlefog00, 04, 05) for the fog pass at each shadow setting: with the rays' sun open everywhere (t43 1)
//    the game's picture with its shadow march off (bar: at most 0.1 % of the values more than 0.1 % off).
// 12. The feathered helmets, horse armour and chariots (2C5A6427, 5CE17813, 72BD9CFD, 15389925, DB1EC9BA, F8FFE639): the captures'
//    world position and the cut-out versions' UV against the game's own vertex shaders'. CONTROL: without its wind and sway it's elsewhere.
// 13. rigid_default (1ACBD907) with 6A599241's motion shader and recorded rows: the game's clip and world positions. CONTROL: the
//    rows in another order are off.
// 14. The campaign's palms and sky cylinder (1C4B8681 3EF23291, Troy's 54D2CFBD EF212374), the standards (281A331A, 2C00FCA9, AF88E0A3), the siege cloth, what else the time moves (513D52B1,
//    the oceans 1FEF98F9 5C5A5D8A E383E0D4 D23C2625, the flames 2455E363 80AFAC64) and the campaign's mountains (58733DB8, the
//    height map whole and in slices): the motion shaders' clip and the captures' world positions. CONTROL: without their own
//    movement (or the height map) they're elsewhere.
// 15. In-game Shadows Off (Pharaoh's 6 sun shaders without a shadow map, Troy's 6): the rays' and Bend's shadow at t49 takes the sun's
//    light, unshadowed the game's picture. CONTROL: without the mark no patch (the add-ons before).
// 16. The baked map's sampler replaced: in-game Shadows 1 (the baked map alone, 6 shaders of each game) and each game's 12 with the
//    per-frame atlas, each as the campaign compares the map (g_vBakedShadowmapParams.x below 0: 5 places through the directions' map) and as a
//    battle does (5 others): under the rays the baked shadow is gone. CONTROL: the game's sampler. PLANTED FAULT: the campaign's 5 left
//    at the game's sampler: seen as the campaign draws it, not as a battle does.
// 17. Every made vertex shader of both games (made_shaders.py's list: the motion versions, the rays' captures, as the add-ons wire them)
//    against the game's own: where it puts each vertex this frame and last frame, in metres, over 12 seeds of random vertices, maps and
//    constants with the time running. The rows that differ on purpose are named with the reason. CONTROL: 1 cm on the vertex's place is seen.
// 18. What Troy draws into its campaign map's baked far shadow map (six shadow shaders, trace_02's sun, camera and time; made-up tiles,
//    props and plants in, across and out of the view) against the same meshes through the rays' captures: the main pass's twin and the
//    out-of-view geometry shader. Bar: no texel of a 2048 x 2048 piece more than 1 step of D16 off. PLANTED FAULTS: a mesh out of the
//    view missing (seen, and in its own shadow alone); the main pass's captures alone; the cut-out ones without their holes. Not
//    covered: where the game puts the instances' rows, a hill drawn coarser in the main pass, the far trees' cards.
// 19. The far trees' cards in the rays lean and come forward toward the sun as the game's do toward its camera (97C53219, CE5AA8D1, Troy's
//    E25688ED, DF8EAF69; the shadow pass EB2A56A1, B320F789): the game's own shaders with the camera 100 km toward the sun, at 15, 45 and 75
//    degrees and 4 headings, the campaign cards' start distance at two of them and the shroud over some of their feet; the battle cards' picture
//    is the nearest of the game's two views. CONTROL: the upright card (the captures before), rt_sun with its sign turned and, for the
//    picture, turned by 90 degrees are off.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twpharaohdynasties/dead_units.hpp"
#include "../../src/games/twpharaohdynasties/fog_strength.hpp"
#include "../../src/games/twpharaohdynasties/more_tests.h"
#include "../../src/games/twpharaohdynasties/shadow_map.hpp"
#include "../../src/games/twpharaohdynasties/vfx_brightness.hpp"
#include "../../src/games/twattila/screen_space_shadows.hpp"
#include "../../src/games/twtroy/rt_outside_view_colour_world_uv_gs.h"
#include "../../src/games/twwarhammer2/rt_outside_view_world_uv_gs.h"

extern "C" __declspec(dllexport) const char* const NAME = "Pharaoh test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

using Microsoft::WRL::ComPtr;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11SamplerState> wrap_sampler;  // Run's vertex stage samplers (null: none)
static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

// The camera (b0, 784 bytes) of a fog draw in Troy's tools\tw\troy\runs\ATN_session3_030818\trace_04_031153.txt: Pharaoh's camera
// buffer has the same layout (camera_position c0, view c1, projection c5, view_projection c9, inv_view c13).
constexpr std::array<float, 196> CAMERA = {
    625.85455f, 126.21127f, -607.9252f, 6.6291106e-10f, 0.6160624f, 5.1151194e-09f, 0.7876973f, 93.29556f,
    -0.27021432f, 0.9393195f, 0.21133609f, 179.0387f, -0.7398995f, -0.34304333f, 0.5786795f, 858.15924f, 0.f, 0.f,
    0.f, 1.f, 0.88294804f, 0.f, 0.00022786458f, 0.f, 0.f, 1.5696855f, 0.00033150436f, 0.f, 0.f, 0.f, 1.000077f,
    -1.000077f, 0.f, 0.f, 1.f, 0.f, 0.5437825f, -7.8162906e-05f, 0.6956276f, 82.57068f, -0.42439675f, 1.4743224f,
    0.33192304f, 281.3189f, -0.7399565f, -0.34306973f, 0.5787241f, 857.2253f, -0.7398995f, -0.34304333f, 0.5786795f,
    858.15924f, 0.6160624f, -0.27021432f, -0.7398995f, 625.85455f, 5.1151208e-09f, 0.93931973f, -0.34304342f,
    126.21129f, 0.7876973f, 0.21133609f, 0.5786795f, -607.9252f, 0.f, 0.f, 0.f, 1.f, 1.1325696f, 0.f, 0.f,
    -0.00025807245f, 0.f, 0.63707036f, 0.f, -0.00021119158f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, -0.99992305f, 1.f,
    0.6977302f, -0.17213511f, -625.8183f, 625.12665f, 1.1008985e-05f, 0.59840715f, -126.20397f, 125.870476f,
    0.89212406f, 0.13463713f, 607.8901f, -607.35846f, 5.375481e-09f, 1.0750962e-08f, -0.9999423f, 1.0000193f, 1.f,
    13000.f, 7.6929e-05f, 7.6929e-05f, 24.614f, 1.1325694f, 0.6370703f, 1.134464f, 3840.f, 2160.f, 0.00026041668f,
    0.00046296295f, 0.f, 6.26474e-10f, 2.6254088e-06f, 2.5607402e-12f, 1920.f, 1080.f, 0.00052083336f, 0.0009259259f,
    0.f, 0.f, 6.4094063e-10f, 6.8242946e-07f, 3840.f, 2160.f, 0.00026041668f, 0.00046296295f, 0.f, 0.f, 0.f, 0.f, 0.f,
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, -1.f, -1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 1e-45f, 1.f, 3.4444333e-12f,
    7.0366745e+22f, 6.8192746e-10f, 0.f, 0.f, 0.f, 0.f, 624.589f, 125.269806f, -608.3733f, 6.8192746e-10f, 625.9845f,
    125.26984f, -606.589f, 1.0313943e-08f, 625.64026f, 126.46669f, -606.3197f, 6.8192746e-10f, 624.24475f, 126.46666f,
    -608.104f, 1.06222515e-05f, -15825.483f, -12112.719f, -6432.9443f, 6.8192746e-10f, 2315.5881f, -12112.719f,
    16762.225f, 1.6691486e-07f, -2160.1956f, 3446.0122f, 20262.76f, 6.8192746e-10f, -20301.268f, 3446.0122f,
    -2932.4094f, 0.f, 0.f, 0.f, 1.3f, 0.f, 0.f, 0.f, 0.f, 0.f,
};

static std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static ComPtr<ID3D11Buffer> ConstantBuffer(const void* data, UINT size) {
  std::vector<char> padded((size + 15) & ~15u, 0);
  std::memcpy(padded.data(), data, size);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, &buffer);
  return buffer;
}

static float HalfToFloat(uint32_t bits) {
  const uint32_t exponent = (bits >> 10) & 0x1Fu;
  const uint32_t value = (exponent == 0) ? ((bits & 0x8000u) << 16) : (((bits & 0x8000u) << 16) | ((exponent + 112u) << 23) | ((bits & 0x3FFu) << 13));
  float result;
  std::memcpy(&result, &value, 4);
  return result;
}

// The vertex shader's inputs (its signature's, system values aside) each 4 floats of `vertices` in order, from one buffer.
static ComPtr<ID3D11InputLayout> InputLayout(const std::vector<char>& code, UINT* stride) {
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection));
  if (reflection == nullptr) return nullptr;
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (UINT parameter = 0; parameter < shader_desc.InputParameters; ++parameter) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(parameter, &input);
    if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const DXGI_FORMAT format = (input.ComponentType == D3D_REGISTER_COMPONENT_UINT32) ? DXGI_FORMAT_R32G32B32A32_UINT
                               : (input.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? DXGI_FORMAT_R32G32B32A32_SINT
                                                                                         : DXGI_FORMAT_R32G32B32A32_FLOAT;
    elements.push_back({input.SemanticName, input.SemanticIndex, format, 0, static_cast<UINT>(16 * elements.size()), D3D11_INPUT_PER_VERTEX_DATA, 0});
  }
  ComPtr<ID3D11InputLayout> layout;
  device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &layout);
  *stride = static_cast<UINT>(16 * elements.size());
  return layout;
}

// What `geometry` streams out (4 floats a vertex) of `vertices` drawn as `topology` with the vertex shader `vertex_code` and
// `constants` at the vertex stage's b0.., `textures` at its t0..; `geometry_constant` at the geometry stage's b0.
static std::vector<float> Run(const std::vector<char>& vertex_code, ID3D11GeometryShader* geometry, D3D11_PRIMITIVE_TOPOLOGY topology,
                              const std::vector<float>& vertices, std::span<const ComPtr<ID3D11Buffer>> constants,
                              ID3D11Buffer* geometry_constant, std::span<const ComPtr<ID3D11ShaderResourceView>> textures = {}) {
  ComPtr<ID3D11VertexShader> shader;
  device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, &shader);
  UINT input_stride = 0;
  const ComPtr<ID3D11InputLayout> layout = InputLayout(vertex_code, &input_stride);
  CHECK(shader != nullptr && geometry != nullptr && layout != nullptr, "stream output: the shaders");
  if (shader == nullptr || geometry == nullptr || layout == nullptr) return {};
  const UINT count = static_cast<UINT>(vertices.size() * 4 / input_stride);
  const D3D11_BUFFER_DESC input_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * 4), .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA input_data = {.pSysMem = vertices.data()};
  ComPtr<ID3D11Buffer> input;
  device->CreateBuffer(&input_desc, &input_data, &input);
  const UINT stride = 16;
  const D3D11_BUFFER_DESC out_desc = {.ByteWidth = count * stride, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> out;
  device->CreateBuffer(&out_desc, nullptr, &out);
  context->ClearState();
  context->IASetInputLayout(layout.Get());
  const UINT offset = 0;
  context->IASetVertexBuffers(0, 1, input.GetAddressOf(), &input_stride, &offset);
  context->IASetPrimitiveTopology(topology);
  for (UINT slot = 0; slot < constants.size(); ++slot) context->VSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  for (UINT slot = 0; slot < textures.size(); ++slot) context->VSSetShaderResources(slot, 1, textures[slot].GetAddressOf());
  if (wrap_sampler) {
    for (UINT slot = 0; slot < 8; ++slot) context->VSSetSamplers(slot, 1, wrap_sampler.GetAddressOf());
  }
  if (geometry_constant != nullptr) context->GSSetConstantBuffers(0, 1, &geometry_constant);
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->GSSetShader(geometry, nullptr, 0);
  context->SOSetTargets(1, out.GetAddressOf(), &offset);
  context->Draw(count, 0);
  ID3D11Buffer* no_target = nullptr;
  context->SOSetTargets(1, &no_target, &offset);
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = count * stride, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), out.Get());
  std::vector<float> values(count * 4, 0.f);
  D3D11_MAPPED_SUBRESOURCE mapped;
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(values.data(), mapped.pData, values.size() * 4);
    context->Unmap(staging.Get(), 0);
  }
  return values;
}

// A vertex shader's output `semantic` (`semantic_index`, its first `components`) for each point of `vertices`, 4 floats a point, streamed
// out through a geometry shader made from its own bytes; `textures` at t0...
static std::vector<float> StreamOut(const std::vector<char>& code, const char* semantic, const std::vector<float>& vertices,
                                    std::span<const ComPtr<ID3D11Buffer>> constants, UINT semantic_index = 0,
                                    std::span<const ComPtr<ID3D11ShaderResourceView>> textures = {}, UINT components = 4) {
  // The second entry, without a name, is the gap up to 4 floats.
  const std::array<D3D11_SO_DECLARATION_ENTRY, 2> entries = {{
      {.SemanticName = semantic, .SemanticIndex = semantic_index, .ComponentCount = static_cast<BYTE>(components)},
      {.ComponentCount = static_cast<BYTE>(4 - components)},
  }};
  const UINT stride = 16;
  ComPtr<ID3D11GeometryShader> stream;
  device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), (components < 4) ? 2 : 1, &stride, 1,
                                               D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &stream);
  return Run(code, stream.Get(), D3D11_PRIMITIVE_TOPOLOGY_POINTLIST, vertices, constants, nullptr, textures);
}

// Each triangle corner's SV_Position out of the geometry shader `geometry_code` over `vertices` drawn with `vertex_code`;
// `main_view` at the geometry stage's b0, `textures` at the vertex stage's t0...
static std::vector<float> StreamOutThrough(const std::vector<char>& vertex_code, std::span<const uint8_t> geometry_code,
                                           const std::vector<float>& vertices, std::span<const ComPtr<ID3D11Buffer>> constants,
                                           ID3D11Buffer* main_view, std::span<const ComPtr<ID3D11ShaderResourceView>> textures = {}) {
  const D3D11_SO_DECLARATION_ENTRY entry = {.SemanticName = "SV_Position", .ComponentCount = 4};
  const UINT stride = 16;
  ComPtr<ID3D11GeometryShader> geometry;
  device->CreateGeometryShaderWithStreamOutput(geometry_code.data(), geometry_code.size(), &entry, 1, &stride, 1,
                                               D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &geometry);
  return Run(vertex_code, geometry.Get(), D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, vertices, constants, main_view, textures);
}

// A pattern's one place in `file` (nullptr: none or more than one).
static const uint8_t* PatternOnce(std::string_view file, std::string_view pattern) {
  const uint8_t* found = tw::engine_tweaks::FindPattern({file}, pattern);
  if (found == nullptr) return nullptr;
  const auto after = static_cast<size_t>(found - reinterpret_cast<const uint8_t*>(file.data())) + 1;
  return (tw::engine_tweaks::FindPattern({file.substr(after)}, pattern) == nullptr) ? found : nullptr;
}

static void TestShadowCascades(const std::string& exe_path) {
  namespace shadow = twpharaohdynasties::shadow_map::internal;
  std::ifstream stream(exe_path, std::ios::binary);
  CHECK(stream.good(), "shadow cascades: %s", exe_path.c_str());
  const std::string file((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  if (file.size() < 4096) return;
  const auto* base = reinterpret_cast<const uint8_t*>(file.data());
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
  const auto* sections = reinterpret_cast<const IMAGE_SECTION_HEADER*>(
      reinterpret_cast<const uint8_t*>(&nt->OptionalHeader) + nt->FileHeader.SizeOfOptionalHeader);
  const std::span<const IMAGE_SECTION_HEADER> section_list(sections, nt->FileHeader.NumberOfSections);
  // File offset <-> RVA through the section headers (0 / SIZE_MAX outside them).
  const auto rva_of = [&](const uint8_t* at) -> uint32_t {
    const auto offset = static_cast<uint32_t>(at - base);
    for (const auto& section : section_list) {
      if (offset >= section.PointerToRawData && offset < section.PointerToRawData + section.SizeOfRawData) {
        return section.VirtualAddress + (offset - section.PointerToRawData);
      }
    }
    return 0;
  };
  const auto at_rva = [&](uint32_t rva) -> const uint8_t* {
    for (const auto& section : section_list) {
      if (rva >= section.VirtualAddress && rva < section.VirtualAddress + section.SizeOfRawData) {
        return base + section.PointerToRawData + (rva - section.VirtualAddress);
      }
    }
    return nullptr;
  };
  const auto once = [&](std::string_view pattern) { return PatternOnce(file, pattern); };
  const auto lea_target = [&](const uint8_t* lea) {
    int32_t displacement;
    std::memcpy(&displacement, lea + 3, sizeof(displacement));
    return rva_of(lea) + 7 + displacement;
  };
  const uint8_t* read = once(shadow::TABLE_READ);
  const uint8_t* extreme = once(shadow::EXTREME);
  CHECK(read != nullptr && extreme != nullptr, "shadow cascades: the setup's patterns once each");
  if (read == nullptr || extreme == nullptr) return;
  const uint32_t table = lea_target(read);
  // The setup: mov eax, [rdx] (the row's first field); mov [rbx + 0x168], eax, right after the size's and the tile's.
  constexpr std::array<uint8_t, 8> COUNT_STORE = {0x8B, 0x02, 0x89, 0x83, 0x68, 0x01, 0x00, 0x00};
  CHECK(std::memcmp(read + 0x2B, COUNT_STORE.data(), COUNT_STORE.size()) == 0, "shadow cascades: the count's store at +0x168");
  // The cascade getter: movsxd rax, ecx; xorps; add rax, rax; lea rcx, [table]; mov eax, [rcx + rax * 8]; cvtsi2ss; ret.
  const uint8_t* getter = once("48 63 C1 0F 57 C0 48 03 C0 48 8D 0D ?? ?? ?? ?? 8B 04 C1 F3 48 0F 2A C0 C3");
  CHECK(getter != nullptr && lea_target(getter + 9) == table, "shadow cascades: the getter reads the same table's first field");
  // The shadow distance: mov r8d, [rcx + 0x168]; mov rbx, rcx; mov edx, [rcx + 0x148]; dec r8d (the last cascade's split).
  CHECK(once("44 8B 81 68 01 00 00 48 8B D9 8B 91 48 01 00 00 41 FF C8") != nullptr, "shadow cascades: the distance's read");
  const uint8_t* rows = at_rva(table + static_cast<uint32_t>(shadow::MEDIUM_ROW * shadow::ROW_SIZE));
  CHECK(rows != nullptr, "shadow cascades: the table in the file");
  if (rows == nullptr) return;
  const std::vector<uint8_t> game(rows, rows + shadow::ROWS_SIZE);
  const auto count = [](const uint8_t* row_bytes, size_t row) {
    int32_t value;
    std::memcpy(&value, row_bytes + ((row - shadow::MEDIUM_ROW) * shadow::ROW_SIZE), sizeof(value));
    return value;
  };
  CHECK(count(game.data(), 2) == 3 && count(game.data(), 3) == 4 && count(game.data(), 4) == 4 && count(game.data(), 5) == 4,
        "shadow cascades: the game's counts (Medium 3, the rest 4): %d %d %d %d", count(game.data(), 2), count(game.data(), 3),
        count(game.data(), 4), count(game.data(), 5));
  // The splits after the table (6 qualities x 7 floats, battle then campaign; the split function's lea).
  const auto split = [&](int map, int quality, int cascade) {
    float value;
    std::memcpy(&value, at_rva(table + 0x60) + (((map * 6 + quality) * 7 + cascade) * 4), sizeof(value));
    return value;
  };
  auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  CHECK(page != nullptr, "shadow cascades: a page");
  if (page == nullptr) return;
  std::memcpy(page, game.data(), game.size());
  std::memcpy(page + 128, extreme, shadow::EXTREME_SIZE);
  const std::vector<uint8_t> game_extreme(extreme, extreme + shadow::EXTREME_SIZE);
  shadow::rows = page;
  shadow::extreme = page + 128;
  std::memcpy(shadow::original_rows.data(), page, shadow::ROWS_SIZE);
  std::memcpy(shadow::original_extreme.data(), page + 128, shadow::EXTREME_SIZE);
  const auto differing = [&](const std::vector<uint8_t>& expected_rows) {
    std::vector<size_t> at;
    for (size_t index = 0; index < shadow::ROWS_SIZE; ++index) {
      if (page[index] != expected_rows[index]) at.push_back(index);
    }
    return at;
  };
  const auto field = [](std::vector<uint8_t>* bytes, size_t row, size_t offset, uint32_t value) {
    std::memcpy(bytes->data() + ((row - shadow::MEDIUM_ROW) * shadow::ROW_SIZE) + offset, &value, sizeof(value));
  };
  // Off: Shadow Map Size alone (16384: rows 4 and 5's size and tile; the immediates' floats and tile).
  std::vector<uint8_t> sized = game;
  for (const size_t row : shadow::SIZE_ROWS) {
    field(&sized, row, shadow::SIZE_FIELD, 16384);
    field(&sized, row, shadow::TILE_FIELD, 8192);
  }
  twpharaohdynasties::shadow_map::Set(0, false);
  CHECK(differing(game).empty(), "shadow cascades: the game's size, off: the game's bytes");
  twpharaohdynasties::shadow_map::Set(16384, false);
  CHECK(differing(sized).empty(), "shadow cascades: 16384, off: Shadow Map Size's bytes alone");
  float extreme_size;
  std::memcpy(&extreme_size, page + 128 + shadow::EXTREME_FLOATS[0], sizeof(extreme_size));
  CHECK(extreme_size == 16384.f, "shadow cascades: 16384 at the immediates (%g)", extreme_size);
  // On: the three cascade counts above Medium become Medium's, nothing else.
  twpharaohdynasties::shadow_map::Set(16384, true);
  std::vector<uint8_t> three = sized;
  for (const size_t row : shadow::CASCADE_ROWS) field(&three, row, shadow::CASCADES_FIELD, 3);
  CHECK(differing(three).empty(), "shadow cascades: on: Medium's count in rows 3-5");
  const auto changed = differing(sized);
  CHECK(changed.size() == 3, "shadow cascades: on: %zu bytes differ from off (3 expected)", changed.size());
  for (const size_t index : changed) {
    CHECK(std::ranges::any_of(shadow::CASCADE_ROWS, [&](size_t row) { return index == (row - shadow::MEDIUM_ROW) * shadow::ROW_SIZE; }),
          "shadow cascades: on: byte %zu outside the cascade counts", index);
  }
  twpharaohdynasties::shadow_map::Set(0, true);
  std::vector<uint8_t> three_game = game;
  for (const size_t row : shadow::CASCADE_ROWS) field(&three_game, row, shadow::CASCADES_FIELD, 3);
  CHECK(differing(three_game).empty(), "shadow cascades: the game's size, on: the counts alone");
  CHECK(std::memcmp(page + 128, game_extreme.data(), shadow::EXTREME_SIZE) == 0, "shadow cascades: the game's immediates");
  // Off again, and Uninstall: the game's bytes.
  twpharaohdynasties::shadow_map::Set(0, false);
  CHECK(differing(game).empty(), "shadow cascades: off again: the game's bytes");
  twpharaohdynasties::shadow_map::Set(8192, true);
  twpharaohdynasties::shadow_map::Uninstall();
  CHECK(differing(game).empty() && std::memcmp(page + 128, game_extreme.data(), shadow::EXTREME_SIZE) == 0,
        "shadow cascades: Uninstall: the game's bytes");
  // CONTROL: a Medium of 4 (as the rows above it) or of 0 (no cascades): on writes no count.
  for (const uint32_t medium : {4u, 0u}) {
    std::vector<uint8_t> other = game;
    field(&other, 2, shadow::CASCADES_FIELD, medium);
    std::memcpy(page, other.data(), other.size());
    std::memcpy(shadow::original_rows.data(), other.data(), other.size());
    twpharaohdynasties::shadow_map::Set(0, true);
    CHECK(differing(other).empty(), "shadow cascades: CONTROL Medium %u: a count written", medium);
    twpharaohdynasties::shadow_map::Set(0, false);
  }
  shadow::rows = nullptr;
  shadow::extreme = nullptr;
  VirtualFree(page, 0, MEM_RELEASE);
  std::printf("2 shadow cascades: patterns once in Pharaoh.exe (table +%#x, the getter and the distance's read too); counts "
              "Medium 3, High / Ultra / Extreme 4; off: Shadow Map Size's bytes alone; on: %zu bytes differ (rows 3-5's counts "
              "to 3); back: the game's bytes; CONTROL Medium 4 / 0: none written. Shadow distance at the highest quality: battle "
              "%g m -> %g m, campaign %g -> %g\n",
              table, changed.size(), split(0, 5, 3), split(0, 5, 2), split(1, 5, 3), split(1, 5, 2));
}

// 7. Dead Unit Detail's pattern over Pharaoh.exe, the stub's offsets, the patch's 6 bytes; CONTROL: a ucomiss finds none.
static void TestDeadUnits(const std::string& exe_path) {
  namespace dead = twpharaohdynasties::dead_units::internal;
  std::ifstream stream(exe_path, std::ios::binary);
  const std::string file((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  CHECK(file.size() >= 4096, "dead units: %s", exe_path.c_str());
  if (file.size() < 4096) return;
  const auto* base = reinterpret_cast<const uint8_t*>(file.data());
  const uint8_t* match = PatternOnce(file, dead::PATTERN);
  CHECK(match != nullptr, "dead units: the pattern once in Pharaoh.exe");
  if (match == nullptr) return;
  const auto offset = static_cast<uint32_t>(match - base + dead::TEST_OFFSET);
  // Its section a code one, as Install searches (ModuleSections' code).
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
  uint32_t rva = 0;
  bool code = false;
  for (WORD index = 0; index < nt->FileHeader.NumberOfSections; ++index, ++section) {
    if (offset >= section->PointerToRawData && offset < section->PointerToRawData + section->SizeOfRawData) {
      rva = section->VirtualAddress + (offset - section->PointerToRawData);
      code = (section->Characteristics & IMAGE_SCN_CNT_CODE) != 0;
    }
  }
  CHECK(code, "dead units: the match in a code section");
  const uint8_t* game_test = base + offset;
  constexpr std::array<uint8_t, 5> COMPARE = {0x41, 0x0F, 0x2F, 0xC2, 0x72};  // comiss xmm0, xmm10; jb rel8
  CHECK(std::memcmp(game_test, COMPARE.data(), COMPARE.size()) == 0, "dead units: comiss xmm0, xmm10; jb at TEST_OFFSET");
  constexpr size_t TEST_SIZE = 6;  // comiss xmm0, xmm10 (4) + jb rel8 (2): the bytes Detours' jump takes
  const int sprite = static_cast<int8_t>(game_test[TEST_SIZE - 1]);
  // The stub: jnz (from 10) past the mulss to its tail jmp qword ptr [rip] at 18, whose slot is TRAMPOLINE_OFFSET; mulss's
  // rip-relative scale (from 18) at SCALE_OFFSET, after the slot.
  int32_t scale_displacement = 0;
  std::memcpy(&scale_displacement, &dead::STUB[14], sizeof(scale_displacement));
  int32_t slot_displacement = 0;
  std::memcpy(&slot_displacement, &dead::STUB[20], sizeof(slot_displacement));
  CHECK(10 + dead::STUB[9] == 18 && dead::STUB[18] == 0xFF && dead::STUB[19] == 0x25
            && 24 + slot_displacement == static_cast<int32_t>(dead::TRAMPOLINE_OFFSET) && dead::TRAMPOLINE_OFFSET == dead::STUB.size(),
        "dead units: the stub's jnz lands on its jmp through the trampoline slot");
  CHECK(18 + scale_displacement == static_cast<int32_t>(dead::SCALE_OFFSET) && dead::SCALE_OFFSET >= dead::TRAMPOLINE_OFFSET + 8,
        "dead units: the stub's mulss reads the scale after its slot (%d)", 18 + scale_displacement);
  // CONTROL: the comiss made a ucomiss.
  std::string control = file;
  control[offset + 2] = static_cast<char>(0x2E);
  const bool control_found = tw::engine_tweaks::FindPattern({control}, dead::PATTERN) != nullptr;
  CHECK(!control_found, "dead units: CONTROL the comiss made a ucomiss: the pattern still found");
  std::printf("7 dead units: the pattern once in Pharaoh.exe (the comiss at +%#x, a code section; jb %+d to +%#x); the stub's jnz, "
              "mulss (scale at %zu) and slot jump where its offsets say; CONTROL a ucomiss: %s\n",
              rva, sprite, rva + static_cast<uint32_t>(TEST_SIZE + sprite), dead::SCALE_OFFSET, control_found ? "FOUND" : "none found");
#if defined(_M_X64)
  // The Detours path (255a1db44) on a copy of the game's code around the match in executable memory of ours: Install as the
  // add-on runs it (its pattern, the stub within jump bounds, renodx::utils::detour's transaction), then Uninstall.
  constexpr size_t WINDOW = 0x1000;
  const size_t window_start = (offset > WINDOW) ? offset - WINDOW : 0;
  const size_t window_size = std::min<size_t>(file.size() - window_start, 2 * WINDOW);
  const std::string_view original(file.data() + window_start, window_size);
  auto* code_copy = static_cast<uint8_t*>(VirtualAlloc(nullptr, window_size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  CHECK(code_copy != nullptr, "dead units: no executable memory for the code copy");
  if (code_copy == nullptr) return;
  const tw::engine_tweaks::Sections sections = {.code = {std::string_view(reinterpret_cast<const char*>(code_copy), window_size)}};
  uint8_t* target = code_copy + (offset - window_start);
  // A jmp rel32 or jmp qword ptr [rip + disp32]'s destination (Detours' jumps on x64), nullptr for anything else.
  const auto destination = [](const uint8_t* jump) -> const uint8_t* {
    int32_t displacement = 0;
    if (jump[0] == 0xE9) {
      std::memcpy(&displacement, jump + 1, sizeof(displacement));
      return jump + 5 + displacement;
    }
    if (jump[0] != 0xFF || jump[1] != 0x25) return nullptr;
    std::memcpy(&displacement, jump + 2, sizeof(displacement));
    const uint8_t* slot_value = nullptr;
    std::memcpy(&slot_value, jump + 6 + displacement, sizeof(slot_value));
    return slot_value;
  };

  std::memcpy(code_copy, original.data(), window_size);
  const std::string result = dead::Install(sections);
  CHECK(result == "dead units patched" && dead::stub != nullptr && dead::scale != nullptr, "dead units: Install: %s", result.c_str());
  if (dead::stub == nullptr) {
    VirtualFree(code_copy, 0, MEM_RELEASE);
    return;
  }
  size_t changed = 0;
  size_t outside = 0;
  for (size_t index = 0; index < window_size; ++index) {
    if (code_copy[index] == static_cast<uint8_t>(original[index])) continue;
    ++changed;
    if (code_copy + index < target || code_copy + index >= target + TEST_SIZE) ++outside;
  }
  // The game's jump to the stub: E9 straight there or through Detours' jmp [rip] beside the trampoline.
  bool reaches_stub = false;
  const uint8_t* hop_target = target;
  for (int hop = 0; hop < 3 && hop_target != nullptr && !reaches_stub; ++hop) {
    hop_target = destination(hop_target);
    reaches_stub = (hop_target == dead::stub);
  }
  CHECK(changed > 0 && outside == 0 && target[0] == 0xE9 && reaches_stub,
        "dead units: Detours' jump to the stub: %zu bytes changed, %zu outside the 6", changed, outside);
  // The trampoline (the stub's slot after the commit): the game's comiss, its jb to the sprite path, a jump back after the jb.
  const uint8_t* trampoline = nullptr;
  std::memcpy(&trampoline, dead::stub + dead::TRAMPOLINE_OFFSET, sizeof(trampoline));
  CHECK(trampoline != nullptr && trampoline != target, "dead units: the stub's slot not moved to a trampoline");
  if (trampoline == nullptr || trampoline == target) {
    twpharaohdynasties::dead_units::Uninstall();
    VirtualFree(code_copy, 0, MEM_RELEASE);
    return;
  }
  const bool trampoline_comiss = std::memcmp(trampoline, COMPARE.data(), 4) == 0;
  PVOID jb_target = nullptr;
  const auto* jb = static_cast<const uint8_t*>(DetourCopyInstruction(nullptr, nullptr, const_cast<uint8_t*>(trampoline), nullptr, nullptr));
  const auto* back = static_cast<const uint8_t*>(DetourCopyInstruction(nullptr, nullptr, const_cast<uint8_t*>(jb), &jb_target, nullptr));
  CHECK(trampoline_comiss && jb_target == target + TEST_SIZE + sprite && destination(back) == target + TEST_SIZE,
        "dead units: the trampoline: comiss %d, jb to %+lld (game %+d), back to %+lld (game +6)", trampoline_comiss,
        static_cast<long long>(static_cast<const uint8_t*>(jb_target) - target), static_cast<int>(TEST_SIZE) + sprite,
        static_cast<long long>(destination(back) - target));
  dead::scale->store(2.5f, std::memory_order_relaxed);
  float stub_scale = 0.f;
  std::memcpy(&stub_scale, dead::stub + dead::SCALE_OFFSET, sizeof(stub_scale));
  CHECK(stub_scale == 2.5f, "dead units: the slider's scale in the stub's mulss operand (%g)", stub_scale);
  twpharaohdynasties::dead_units::Uninstall();
  const bool restored = std::memcmp(code_copy, original.data(), window_size) == 0;
  CHECK(restored && dead::stub == nullptr, "dead units: Uninstall put the game's bytes back");
  // CONTROL: the copy with the comiss made a ucomiss: Install finds nothing and patches nothing.
  std::string control_original(original);
  control_original[offset - window_start + 2] = static_cast<char>(0x2E);
  std::memcpy(code_copy, control_original.data(), window_size);
  const std::string control_result = dead::Install(sections);
  const bool control_untouched = std::memcmp(code_copy, control_original.data(), window_size) == 0;
  CHECK(control_result == "dead units: the game's code was not found" && dead::stub == nullptr && control_untouched,
        "dead units: CONTROL a ucomiss through Install: %s (code %s)", control_result.c_str(),
        control_untouched ? "untouched" : "CHANGED");
  VirtualFree(code_copy, 0, MEM_RELEASE);
  std::printf("7 dead units, the Detours path on a copy: %zu bytes changed, all in the 6, the jump reaches the stub; the trampoline's "
              "comiss, jb %+lld and jump back after the jb; scale 2.5 in the stub; Uninstall %s; CONTROL a ucomiss: %s\n",
              changed, static_cast<long long>(static_cast<const uint8_t*>(jb_target) - target), restored ? "restored" : "NOT restored",
              control_result.c_str());
#else
  std::printf("7 dead units: the Detours path only on amd64 (Pharaoh.exe's code is x64)\n");
#endif
}

// The campaign's trees: the capture against the game's 16D14106 from random instanced vertices, their shadow pass 81696642
// through Troy's RT_WORLD_UV + RT_COLOUR geometry shader with every triangle outside the main view.
static void TestCampaignTrees(const std::string& game_folder, const std::string& built_folder) {
  const auto game = ReadFile(game_folder + "\\0x16D14106.vs_5_0.cso");
  const auto shadow = ReadFile(game_folder + "\\0x81696642.vs_5_0.cso");
  const auto capture = ReadFile(built_folder + "\\rt_capture_campaign_trees.cso");
  CHECK(!game.empty() && !shadow.empty() && !capture.empty(), "campaign trees: the csos");
  if (game.empty() || shadow.empty() || capture.empty()) return;
  uint32_t seed = 777;
  const auto random = [&seed](float low, float high) {
    seed = seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
  };
  // 13 inputs x 4 floats: POSITION0 the model's point (w 1), TEXCOORD0 its UV, the normals, colour, the instance's rows in
  // POSITION1-3 (a turn and scale, the place near the camera in w), the rest random. 85 triangles.
  constexpr int VERTICES = 255;
  std::vector<float> vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    const float turn = random(0.f, 6.28f);
    const float scale = random(0.6f, 1.4f);
    for (int input = 0; input < 13; ++input) {
      std::array<float, 4> value = {random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f), random(0.f, 1.f)};
      if (input == 0) value = {random(-4.f, 4.f), random(0.f, 12.f), random(-4.f, 4.f), 1.f};
      if (input == 1) value = {random(0.f, 1.f), random(0.f, 1.f), 0.f, 0.f};
      if (input == 7) value = {scale * std::cos(turn), 0.f, scale * std::sin(turn), CAMERA[0] + random(-300.f, 300.f)};
      if (input == 8) value = {0.f, scale, 0.f, CAMERA[1] - random(20.f, 200.f)};
      if (input == 9) value = {-scale * std::sin(turn), 0.f, scale * std::cos(turn), CAMERA[2] + random(-300.f, 300.f)};
      vertices.insert(vertices.end(), value.begin(), value.end());
    }
  }
  const std::array<ComPtr<ID3D11Buffer>, 1> constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA))};
  const auto reference = StreamOut(game, "TEXCOORD", vertices, constants);
  const auto worlds = StreamOut(capture, "TEXCOORD", vertices, constants);
  auto moved = vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) moved[vertex * 52 + 7 * 4 + 3] += 1.f;
  const auto moved_worlds = StreamOut(capture, "TEXCOORD", moved, constants);
  const auto shadow_worlds = StreamOut(shadow, "TEXCOORD", vertices, constants);
  // Every triangle outside the main view (w -1 everywhere).
  std::array<float, 56> main_view = {};
  main_view[13 * 4 + 3] = -1.f;
  const auto view = ConstantBuffer(main_view.data(), sizeof(main_view));
  const auto kept = StreamOutThrough(shadow, std::span<const uint8_t>(__rt_outside_view_colour_world_uv, sizeof(__rt_outside_view_colour_world_uv)),
                                     vertices, constants, view.Get());
  const auto kept_control = StreamOutThrough(shadow, std::span<const uint8_t>(__rt_outside_view_world_uv, sizeof(__rt_outside_view_world_uv)),
                                             vertices, constants, view.Get());
  if (reference.size() != VERTICES * 4 || worlds.size() != VERTICES * 4 || moved_worlds.size() != VERTICES * 4
      || shadow_worlds.size() != VERTICES * 4 || kept.size() != VERTICES * 4 || kept_control.size() != VERTICES * 4) {
    CHECK(false, "campaign trees: stream output sizes");
    return;
  }
  // The world against `expected` (x / w), relative to the size; the UV halves in w against TEXCOORD0.
  const auto errors = [&vertices](const std::vector<float>& world, const std::vector<float>& expected) {
    double place = 0.0;
    double uv = 0.0;
    for (int vertex = 0; vertex < VERTICES; ++vertex) {
      for (int axis = 0; axis < 3; ++axis) {
        const double want = static_cast<double>(expected[vertex * 4 + axis]) / expected[vertex * 4 + 3];
        place = std::max(place, std::abs(world[vertex * 4 + axis] - want) / std::max(1.0, std::abs(want)));
      }
      uint32_t bits;
      std::memcpy(&bits, &world[vertex * 4 + 3], 4);
      uv = std::max(uv, static_cast<double>(std::abs(HalfToFloat(bits & 0xFFFFu) - vertices[vertex * 52 + 4])));
      uv = std::max(uv, static_cast<double>(std::abs(HalfToFloat(bits >> 16) - vertices[vertex * 52 + 5])));
    }
    return std::array<double, 2>{place, uv};
  };
  const auto capture_errors = errors(worlds, reference);
  const auto moved_errors = errors(moved_worlds, reference);
  const auto kept_errors = errors(kept, shadow_worlds);
  const auto control_errors = errors(kept_control, shadow_worlds);
  CHECK(capture_errors[0] < 1e-6 && capture_errors[1] < 1e-3, "campaign trees: the capture %g off the game's world, its UV %g",
        capture_errors[0], capture_errors[1]);
  CHECK(moved_errors[0] > 1e-3, "campaign trees: CONTROL an instance row a metre off = the game's (%g)", moved_errors[0]);
  CHECK(kept_errors[0] < 1e-6 && kept_errors[1] < 1e-3, "campaign trees' shadow pass: kept corners %g off its world, the UV %g",
        kept_errors[0], kept_errors[1]);
  CHECK(control_errors[0] > 1e-3, "campaign trees' shadow pass: CONTROL without COLOR0 = its world (%g)", control_errors[0]);
  std::printf("1 16D14106: the capture's world within %.2g of the game's, its UV within %.2g; CONTROL a row a metre off %.2g. "
              "81696642 kept outside the view: its world within %.2g, the UV within %.2g; CONTROL without COLOR0 %.2g\n",
              capture_errors[0], capture_errors[1], moved_errors[0], kept_errors[0], kept_errors[1], control_errors[0]);
}

// The campaign's palms out of view: the game's 1C4B8681 as the shadow pass draws it, through the geometry shader their second row in
// addon.cpp's SCENE_SHADERS names.
static void TestPalmsOutOfView(const std::string& game_folder) {
  const auto game = ReadFile(game_folder + "\\0x1C4B8681.vs_5_0.cso");
  const auto addon = ReadFile(std::string(__FILE__) + "\\..\\..\\..\\src\\games\\twpharaohdynasties\\addon.cpp");
  CHECK(!game.empty() && !addon.empty(), "palms out of view: the cso or addon.cpp");
  if (game.empty() || addon.empty()) return;
  CHECK(std::string_view(addon.data(), addon.size()).find("{.hash = 0x1C4B8681, .dynamic = true, .foliage = true, .cascade_keep = __rt_outside_view_world_uv}")
            != std::string_view::npos,
        "palms out of view: their row in SCENE_SHADERS");
  uint32_t seed = 3036;
  const auto random = [&seed](float low, float high) {
    seed = seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
  };
  // 13 inputs x 4 floats: POSITION0 the model's point, TEXCOORD0 its UV, NORMAL0-2, COLOR0 (w: how far it sways), the instance's rows in
  // POSITION1-3 (a turn and scale, the place near the camera in w), POSITION4-7. 85 triangles.
  constexpr int VERTICES = 255;
  constexpr int INPUTS = 13;
  std::vector<float> vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    const float turn = random(0.f, 6.28f);
    const float scale = random(0.6f, 1.4f);
    for (int input = 0; input < INPUTS; ++input) {
      std::array<float, 4> value = {random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f), random(0.f, 1.f)};
      if (input == 0) value = {random(-4.f, 4.f), random(0.f, 12.f), random(-4.f, 4.f), 1.f};
      if (input == 1) value = {random(0.f, 1.f), random(0.f, 1.f), 0.f, 0.f};
      if (input == 6) value = {scale * std::cos(turn), 0.f, scale * std::sin(turn), CAMERA[0] + random(-300.f, 300.f)};
      if (input == 7) value = {0.f, scale, 0.f, CAMERA[1] - random(20.f, 200.f)};
      if (input == 8) value = {-scale * std::sin(turn), 0.f, scale * std::cos(turn), CAMERA[2] + random(-300.f, 300.f)};
      vertices.insert(vertices.end(), value.begin(), value.end());
    }
  }
  std::array<float, 80> wind = {};
  wind[0] = 0.7f;  // g_wind_direction
  wind[1] = 0.7f;
  wind[7] = 1.f;  // g_wind_vegetation_multiplier
  const std::array<float, 80> still = {};
  const std::array<ComPtr<ID3D11Buffer>, 3> constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA)), ConstantBuffer(wind.data(), sizeof(wind)),
                                                         ConstantBuffer(still.data(), sizeof(still))};
  const auto worlds = StreamOut(game, "TEXCOORD", vertices, constants);
  // Every triangle outside the main view (w -1 everywhere), then every one in it (the view's middle, w 1).
  std::array<float, 56> main_view = {};
  main_view[13 * 4 + 3] = -1.f;
  const auto outside = ConstantBuffer(main_view.data(), sizeof(main_view));
  main_view[13 * 4 + 3] = 1.f;
  const auto inside = ConstantBuffer(main_view.data(), sizeof(main_view));
  const std::span<const uint8_t> world_uv(__rt_outside_view_world_uv, sizeof(__rt_outside_view_world_uv));
  const auto kept = StreamOutThrough(game, world_uv, vertices, constants, outside.Get());
  const auto collapsed = StreamOutThrough(game, world_uv, vertices, constants, inside.Get());
  const auto control = StreamOutThrough(game, std::span<const uint8_t>(__rt_outside_view_colour_world_uv, sizeof(__rt_outside_view_colour_world_uv)),
                                        vertices, constants, outside.Get());
  for (const std::vector<float>* const corners : {&worlds, &kept, &collapsed, &control}) {
    CHECK(corners->size() == VERTICES * 4, "palms out of view: stream output sizes");
    if (corners->size() != VERTICES * 4) return;
  }
  // Each corner against the game's world and its own UV; `first`: against its triangle's first corner.
  const auto errors = [&](const std::vector<float>& corners, bool first) {
    std::array<double, 2> worst = {};
    for (int vertex = 0; vertex < VERTICES; ++vertex) {
      const int from = first ? vertex - (vertex % 3) : vertex;
      for (int axis = 0; axis < 3; ++axis) {
        const double want = worlds[(from * 4) + axis];
        worst[0] = std::max(worst[0], std::abs(corners[(vertex * 4) + axis] - want) / std::max(1.0, std::abs(want)));
      }
      uint32_t bits;
      std::memcpy(&bits, &corners[(vertex * 4) + 3], 4);
      worst[1] = std::max(worst[1], static_cast<double>(std::abs(HalfToFloat(bits & 0xFFFFu) - vertices[(from * INPUTS * 4) + 4])));
      worst[1] = std::max(worst[1], static_cast<double>(std::abs(HalfToFloat(bits >> 16) - vertices[(from * INPUTS * 4) + 5])));
    }
    return worst;
  };
  const auto kept_errors = errors(kept, false);
  const auto collapsed_errors = errors(collapsed, true);
  const auto control_errors = errors(control, false);
  CHECK(kept_errors[0] < 1e-6 && kept_errors[1] < 1e-3, "palms out of view: kept corners %g off the game's world, the UV %g", kept_errors[0], kept_errors[1]);
  CHECK(collapsed_errors[0] < 1e-6 && errors(collapsed, false)[0] > 1e-6, "palms in view: %g off their first corners", collapsed_errors[0]);
  CHECK(!(control_errors[0] < 1e-3), "palms out of view: CONTROL Troy's geometry shader = the game's world (%g)", control_errors[0]);
  std::printf("1 1C4B8681 kept outside the view: its world within %.2g of the game's, the UV within %.2g; in it on the first corner within %.2g; "
              "CONTROL Troy's geometry shader %.2g\n",
              kept_errors[0], kept_errors[1], collapsed_errors[0], control_errors[0]);
}

// The placed ropes: the capture against the game's 655AB38D from random ropes 10-60 m from the camera.
static void TestPlacedRopes(const std::string& game_folder, const std::string& built_folder) {
  const auto game = ReadFile(game_folder + "\\0x655AB38D.vs_5_0.cso");
  const auto capture = ReadFile(built_folder + "\\rt_capture_rope_rigid.cso");
  CHECK(!game.empty() && !capture.empty(), "placed ropes: the csos");
  if (game.empty() || capture.empty()) return;
  uint32_t seed = 4242;
  const auto random = [&seed](float low, float high) {
    seed = seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
  };
  // 11 inputs x 4 floats (POSITION0, NORMAL0, TEXCOORD0-2, POSITION1-6): the rope's point and direction, its UV, its width
  // (TEXCOORD1.x), the instance's rows (a turn and scale, the place 10-60 m in front of the camera) in POSITION1-3.
  constexpr int VERTICES = 300;
  const std::array<float, 3> forward = {CAMERA[12], CAMERA[13], CAMERA[14]};  // view's third row: the camera's axis (sign either way)
  std::vector<float> vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    const float turn = random(0.f, 6.28f);
    const float scale = random(0.8f, 1.2f);
    const float distance = -random(10.f, 60.f);
    for (int input = 0; input < 11; ++input) {
      std::array<float, 4> value = {random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f), random(0.f, 1.f)};
      if (input == 0) value = {random(-2.f, 2.f), random(0.f, 6.f), random(-2.f, 2.f), 1.f};
      if (input == 3) value = {random(0.05f, 0.3f), random(0.f, 1.f), 0.f, 0.f};
      if (input == 5) value = {scale * std::cos(turn), 0.f, scale * std::sin(turn), CAMERA[0] + forward[0] * distance};
      if (input == 6) value = {0.f, scale, 0.f, CAMERA[1] + forward[1] * distance};
      if (input == 7) value = {-scale * std::sin(turn), 0.f, scale * std::cos(turn), CAMERA[2] + forward[2] * distance};
      vertices.insert(vertices.end(), value.begin(), value.end());
    }
  }
  const std::array<ComPtr<ID3D11Buffer>, 1> constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA))};
  const auto clips = StreamOut(game, "SV_Position", vertices, constants);
  const auto middles = StreamOut(game, "TEXCOORD", vertices, constants, 5);
  const auto worlds = StreamOut(capture, "TEXCOORD", vertices, constants);
  if (clips.size() != VERTICES * 4 || middles.size() != VERTICES * 4 || worlds.size() != VERTICES * 4) {
    CHECK(false, "placed ropes: stream output sizes");
    return;
  }
  // `world` through view_projection (c9-12, rows acting on column vectors) against the game's clip position, over |w|.
  const auto off = [&](const std::vector<float>& world, int vertex) {
    double worst = 0.0;
    for (int axis = 0; axis < 4; ++axis) {
      double clip = 0.0;
      for (int component = 0; component < 4; ++component) {
        const double value = (component == 3) ? 1.0 : world[vertex * 4 + component];
        clip += value * CAMERA[(9 + axis) * 4 + component];
      }
      worst = std::max(worst, std::abs(clip - clips[vertex * 4 + axis]) / std::abs(clips[vertex * 4 + 3]));
    }
    return worst;
  };
  double capture_worst = 0.0;
  int middles_missing = 0;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    capture_worst = std::max(capture_worst, off(worlds, vertex));
    if (off(middles, vertex) > 1e-4) ++middles_missing;  // outside the tolerance the capture passes
  }
  CHECK(capture_worst < 1e-4, "placed ropes: the capture's world %g of w off the game's clip position", capture_worst);
  CHECK(middles_missing == VERTICES, "placed ropes: CONTROL the rope's middle: only %d of %d miss", middles_missing, VERTICES);
  std::printf("3 655AB38D: the capture's world through view_projection within %.2g of w of the game's SV_Position (%d ropes' "
              "points 10-60 m away); CONTROL the rope's middle: %d of %d miss\n",
              capture_worst, VERTICES, middles_missing, VERTICES);
}

// The campaign's vegetation: the capture against the game's E7792B60 from random trees and plants around the camera.
static void TestCampaignVegetation(const std::string& game_folder, const std::string& built_folder) {
  const auto game = ReadFile(game_folder + "\\0xE7792B60.vs_5_0.cso");
  const auto capture = ReadFile(built_folder + "\\rt_capture_campaign_vegetation.cso");
  CHECK(!game.empty() && !capture.empty(), "vegetation: the csos");
  if (game.empty() || capture.empty()) return;
  uint32_t seed = 12345;
  const auto random = [&seed](float low, float high) {
    seed = seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
  };
  // Each vertex 20 floats: POSITION0 the local offset with the UV's u in w, NORMAL0 with v in w, COLOR0 with the wind weight
  // in w, POSITION1 the place's x / z, POSITION2 its height, turn, scale, fade.
  constexpr int VERTICES = 256;
  std::vector<float> vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    const float values[20] = {random(-3.f, 3.f), random(0.f, 8.f), random(-3.f, 3.f), random(0.f, 1.f),
                              random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f), random(0.f, 1.f),
                              random(0.f, 1.f), random(0.f, 1.f), random(0.f, 1.f), random(0.7f, 1.f),
                              CAMERA[0] + random(-150.f, 150.f), CAMERA[2] + random(-150.f, 150.f), 0.f, 0.f,
                              CAMERA[1] - random(20.f, 120.f), random(0.f, 6.28f), random(0.6f, 1.4f), random(0.f, 1.f)};
    vertices.insert(vertices.end(), std::begin(values), std::end(values));
  }
  // Pharaoh's cb_environment: the wind's direction (c0.xy), vector (c0.zw), main vector (c1.xy), gust start (c1.z),
  // multiplier (c1.w), horizontal and vertical strength (c2.xy); the cube map's sun scale (c5.w), the tint scale (c6.x).
  std::array<float, 28> wind = {0.8f, 0.6f, 1.f, 0.5f, 1.f, 0.5f, 0.f, 1.f, 1.3f, 0.9f};
  wind[23] = 1.f;
  wind[24] = 1.f;
  auto camera = CAMERA;
  const std::array<ComPtr<ID3D11Buffer>, 2> now = {ConstantBuffer(camera.data(), sizeof(camera)), ConstantBuffer(wind.data(), sizeof(wind))};
  const auto positions = StreamOut(game, "SV_Position", vertices, now);
  const auto worlds = StreamOut(capture, "TEXCOORD", vertices, now);
  camera[104] += 1.f;  // time_in_sec (c26.x)
  const std::array<ComPtr<ID3D11Buffer>, 2> later = {ConstantBuffer(camera.data(), sizeof(camera)), ConstantBuffer(wind.data(), sizeof(wind))};
  const auto worlds_later = StreamOut(capture, "TEXCOORD", vertices, later);
  if (positions.size() != VERTICES * 4 || worlds.size() != VERTICES * 4 || worlds_later.size() != VERTICES * 4) {
    CHECK(false, "vegetation: stream output sizes");
    return;
  }
  // SV_Position = dot(world, c9 .. c12) in double from the capture's world; the error over the sum of the dot's terms' sizes.
  const auto place_error = [&positions](const std::vector<float>& world) {
    double worst = 0.0;
    for (int vertex = 0; vertex < VERTICES; ++vertex) {
      for (int row = 0; row < 4; ++row) {
        double clip = 0.0;
        double size = 0.0;
        for (int column = 0; column < 4; ++column) {
          const double term = ((column == 3) ? 1.0 : static_cast<double>(world[vertex * 4 + column])) * CAMERA[36 + row * 4 + column];
          clip += term;
          size += std::abs(term);
        }
        worst = std::max(worst, std::abs(clip - positions[vertex * 4 + row]) / std::max(size, 1e-6));
      }
    }
    return worst;
  };
  const double now_error = place_error(worlds);
  const double later_error = place_error(worlds_later);
  double uv_error = 0.0;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    uint32_t bits;
    std::memcpy(&bits, &worlds[vertex * 4 + 3], 4);
    uv_error = std::max(uv_error, static_cast<double>(std::abs(HalfToFloat(bits & 0xFFFFu) - vertices[vertex * 20 + 3])));
    uv_error = std::max(uv_error, static_cast<double>(std::abs(HalfToFloat(bits >> 16) - vertices[vertex * 20 + 7])));
  }
  CHECK(now_error < 1e-6, "vegetation: the capture's world x the camera %g off the game's SV_Position (over its terms' size)", now_error);
  CHECK(uv_error < 1e-3, "vegetation: the UV off by %g", uv_error);
  CHECK(later_error > 1e-4, "vegetation: CONTROL a second later = now (%g): the wind not in play", later_error);
  std::printf("4 E7792B60: the capture's world x the camera within %.2g of the game's SV_Position (over its terms' size), its UV "
              "within %.2g; CONTROL a second later %.2g\n",
              now_error, uv_error, later_error);
}

// The units' random numbers (a linear congruential generator, each test's own from 4242).
struct Random {
  uint32_t seed = 4242;
  float operator()(float low, float high) {
    seed = seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
  }
};

// The units' vertex-stage bindings: the camera, rigid_config (zeros) and the animation map's size at b0-b2; the animation
// map (64 x 64 texels of random rows) at t0 and the selection ids at t1.
struct UnitBindings {
  std::array<ComPtr<ID3D11Buffer>, 3> constants;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> textures;
};

static UnitBindings MakeUnitBindings(Random* random) {
  constexpr UINT MAP = 64;
  std::vector<float> rows(MAP * MAP * 4);
  for (float& value : rows) value = (*random)(-1.f, 1.f);
  std::vector<uint32_t> ids(MAP * MAP);
  for (uint32_t& id : ids) id = static_cast<uint32_t>((*random)(0.f, 65536.f));
  const auto make_view = [](DXGI_FORMAT format, const void* data, UINT pitch) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = MAP, .Height = MAP, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&desc, &initial, &texture);
    if (texture) device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  };
  const std::array<float, 20> rigid_config = {};
  const std::array<float, 4> animation_size = {MAP, 1.f / MAP, MAP, 1.f / MAP};
  return {.constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA)), ConstantBuffer(rigid_config.data(), sizeof(rigid_config)),
                        ConstantBuffer(animation_size.data(), sizeof(animation_size))},
          .textures = {make_view(DXGI_FORMAT_R32G32B32A32_FLOAT, rows.data(), MAP * 16), make_view(DXGI_FORMAT_R32_UINT, ids.data(), MAP * 4)}};
}

// The worst difference of `values` from `reference` (relative past 1).
static double Worst(const std::vector<float>& reference, const std::vector<float>& values) {
  double error = 0.0;
  for (size_t index = 0; index < reference.size(); ++index) {
    error = std::max(error, std::abs(static_cast<double>(values[index]) - reference[index]) / std::max(1.0, std::abs(static_cast<double>(reference[index]))));
  }
  return error;
}

// The points of `reference` (4 floats each) the skinning placed off the origin (the animation map's rows in play).
static int OffOrigin(const std::vector<float>& reference) {
  int moved = 0;
  for (size_t point = 0; point + 3 < reference.size(); point += 4) {
    if (std::abs(reference[point]) + std::abs(reference[point + 1]) + std::abs(reference[point + 2]) > 1e-3) ++moved;
  }
  return moved;
}

// The fur-clad units: the capture against the game's 621E86DD, both streamed out from the same random skinned vertices.
static void TestFur(const std::string& game_folder, const std::string& built_folder) {
  const auto game = ReadFile(game_folder + "\\0x621E86DD.vs_5_0.cso");
  const auto capture = ReadFile(built_folder + "\\rt_capture_unit_4_bones_fur.cso");
  const auto control = ReadFile(built_folder + "\\rt_capture_unit_4_bones.cso");
  CHECK(!game.empty() && !capture.empty() && !control.empty(), "fur: the csos");
  if (game.empty() || capture.empty() || control.empty()) return;
  Random random;
  const UnitBindings bindings = MakeUnitBindings(&random);
  // Each vertex 15 inputs x 4 floats: POSITION0 the bind pose, POSITION1 four bone indices (x 255), POSITION2 their weights,
  // POSITION3 a normal with the fur's length in w, the rest (tangents, the instance's rows, the base row in TEXCOORD3.x) random.
  constexpr int VERTICES = 256;
  std::vector<float> vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    for (int input = 0; input < 15; ++input) {
      for (int component = 0; component < 4; ++component) {
        float value = random(-1.f, 1.f);
        if (input == 1) value = std::floor(random(0.f, 6.f)) / 255.f;
        if (input == 2) value = random(0.f, 0.33f);
        if (input == 3 && component == 3) value = random(0.f, 1.f);
        if (input == 10 && component == 0) value = std::floor(random(0.f, 40.f));
        vertices.push_back(value);
      }
    }
  }
  const auto reference = StreamOut(game, "TEXCOORD", vertices, bindings.constants, 0, bindings.textures);
  const auto worlds = StreamOut(capture, "TEXCOORD", vertices, bindings.constants, 0, bindings.textures);
  const auto unswayed = StreamOut(control, "TEXCOORD", vertices, bindings.constants, 0, bindings.textures);
  if (reference.size() != VERTICES * 4 || worlds.size() != VERTICES * 4 || unswayed.size() != VERTICES * 4) {
    CHECK(false, "fur: stream output sizes");
    return;
  }
  const int moved = OffOrigin(reference);
  const double error = Worst(reference, worlds);
  const double control_error = Worst(reference, unswayed);
  CHECK(moved > VERTICES / 2, "fur: only %d of %d vertices skinned off the origin", moved, VERTICES);
  CHECK(error < 1e-6, "fur: the capture %g off the game's world position", error);
  CHECK(control_error > 1e-3, "fur: CONTROL the 4-bone capture without the sway = the game's (%g)", control_error);
  std::printf("5 621E86DD: the capture's world within %.2g of the game's (%d of %d vertices skinned off the origin); CONTROL "
              "4A716936's capture %.2g\n",
              error, moved, VERTICES, control_error);
}

// The 8-bone models: the capture and the motion shader against the game's F81881EB, all streamed out from the same random
// 8-bone vertices.
static void TestEightBones(const std::string& game_folder, const std::string& built_folder) {
  const auto game = ReadFile(game_folder + "\\0xF81881EB.vs_5_0.cso");
  const auto capture = ReadFile(built_folder + "\\rt_capture_unit_8_bones.cso");
  const auto motion = ReadFile(built_folder + "\\motion_unit_weightedcommon_f818.cso");
  CHECK(!game.empty() && !capture.empty() && !motion.empty(), "8 bones: the csos");
  if (game.empty() || capture.empty() || motion.empty()) return;
  Random random;
  const UnitBindings bindings = MakeUnitBindings(&random);
  // Each vertex 16 inputs x 4 floats: POSITION1 eight bone indices (0-5) two bytes to a uint, POSITION2-3 the weights (the
  // shader drops those under 1/256 and takes the first bone's index for theirs), TEXCOORD3.x the base row, the rest random.
  constexpr int VERTICES = 256;
  constexpr int INPUTS = 16;
  std::vector<float> vertices;
  int dropped = 0;  // weights under 1/256 (POSITION2.xyz, POSITION3.xyz)
  for (int vertex = 0; vertex < VERTICES; ++vertex) {
    for (int input = 0; input < INPUTS; ++input) {
      for (int component = 0; component < 4; ++component) {
        float value = random(-1.f, 1.f);
        if (input == 1) value = std::bit_cast<float>(static_cast<uint32_t>(random(0.f, 6.f)) | (static_cast<uint32_t>(random(0.f, 6.f)) << 8));
        if (input == 2 || input == 3) value = random(0.f, 0.12f);
        if ((input == 2 || input == 3) && component < 3 && value < 1.f / 256.f) ++dropped;
        if (input == 11 && component == 0) value = std::floor(random(0.f, 40.f));
        vertices.push_back(value);
      }
    }
  }
  // CONTROL: every bone byte 0 (what fxc made of the translation with float registers).
  std::vector<float> boneless = vertices;
  for (int vertex = 0; vertex < VERTICES; ++vertex) std::fill_n(boneless.begin() + (vertex * INPUTS + 1) * 4, 4, 0.f);
  const auto reference = StreamOut(game, "TEXCOORD", vertices, bindings.constants, 0, bindings.textures);
  const auto worlds = StreamOut(capture, "TEXCOORD", vertices, bindings.constants, 0, bindings.textures);
  const auto positions = StreamOut(game, "SV_Position", vertices, bindings.constants, 0, bindings.textures);
  const auto motion_positions = StreamOut(motion, "SV_Position", vertices, bindings.constants, 0, bindings.textures);
  const auto boneless_reference = StreamOut(game, "TEXCOORD", boneless, bindings.constants, 0, bindings.textures);
  if (reference.size() != VERTICES * 4 || worlds.size() != VERTICES * 4 || positions.size() != VERTICES * 4
      || motion_positions.size() != VERTICES * 4 || boneless_reference.size() != VERTICES * 4) {
    CHECK(false, "8 bones: stream output sizes");
    return;
  }
  const int moved = OffOrigin(reference);
  const double error = Worst(reference, worlds);
  const double motion_error = Worst(positions, motion_positions);
  const double control_error = Worst(reference, boneless_reference);
  CHECK(moved > VERTICES / 2, "8 bones: only %d of %d vertices skinned off the origin", moved, VERTICES);
  CHECK(dropped > 0, "8 bones: no weight under 1/256 (the dropped bones' index not in play)");
  CHECK(error < 1e-6, "8 bones: the capture %g off the game's world position", error);
  CHECK(motion_error < 1e-5, "8 bones: the motion shader's SV_Position %g off the game's", motion_error);
  CHECK(control_error > 1e-3, "8 bones: CONTROL every bone byte 0 = the game's (%g)", control_error);
  std::printf("6 F81881EB: the capture's world within %.2g of the game's, the motion shader's SV_Position within %.2g (%d of %d "
              "vertices skinned off the origin, %d weights dropped); CONTROL every bone byte 0 %.2g\n",
              error, motion_error, moved, VERTICES, dropped, control_error);
}

// The feathered helmets, horse armour and chariots: each capture (its cut-out version with the UV) against the game's own vertex
// shader, both streamed out from the same random skinned vertices with the feathers' sway in play.
static void TestFeathers(const std::string& game_folder, const std::string& built_folder) {
  struct Feather {
    const char* game;
    const char* capture;
    int bones_inputs;  // the vertex inputs of its bones: 1 (two bones' weight and indices in POSITION1) or 2 (four: POSITION1 the indices, POSITION2 the weights)
  };
  for (const Feather& feather : {Feather{"2C5A6427", "feather_helmets", 1}, Feather{"5CE17813", "feather_helmets_dismember", 1},
                                 Feather{"72BD9CFD", "feather_helmets_4_bones", 2}, Feather{"15389925", "feather_helmets_4_bones_dismember", 2},
                                 Feather{"DB1EC9BA", "feather", 1}, Feather{"F8FFE639", "feather_dismember", 1}}) {
    const auto game = ReadFile(game_folder + "\\0x" + feather.game + ".vs_5_0.cso");
    const auto capture = ReadFile(built_folder + "\\rt_capture_unit_" + feather.capture + ".cso");
    const auto cut_out = ReadFile(built_folder + "\\rt_capture_unit_" + feather.capture + "_cut_out.cso");
    CHECK(!game.empty() && !capture.empty() && !cut_out.empty(), "feathers %s: the csos", feather.game);
    if (game.empty() || capture.empty() || cut_out.empty()) continue;
    Random random;
    const UnitBindings bindings = MakeUnitBindings(&random);
    // The wind (b3) and the material's sway (b4), and its mask and noises (t2-t4: random values from 0 to 1).
    std::array<float, 28> wind = {};
    std::array<float, 24> sway = {};
    for (float& value : wind) value = random(0.1f, 1.f);
    for (float& value : sway) value = random(0.1f, 1.f);
    // The two shaders that read their mask by texel: its size (below 1 every vertex read one texel, and none swayed).
    if (!std::string_view(feather.capture).starts_with("feather_helmets")) sway[2] = 64.f;
    std::vector<ComPtr<ID3D11Buffer>> constants(bindings.constants.begin(), bindings.constants.end());
    constants.push_back(ConstantBuffer(wind.data(), sizeof(wind)));
    constants.push_back(ConstantBuffer(sway.data(), sizeof(sway)));
    std::vector<ComPtr<ID3D11Buffer>> still_constants(bindings.constants.begin(), bindings.constants.end());
    const std::array<float, 28> nothing = {};
    if (std::string_view(feather.capture).starts_with("feather_helmets")) {
      still_constants.push_back(ConstantBuffer(nothing.data(), sizeof(nothing)));
      still_constants.push_back(ConstantBuffer(nothing.data(), sizeof(nothing)));
    } else {
      // Its two waves' amplitudes alone 0: no wind at all makes the game's shader divide 0 by 0.
      auto flat = sway;
      flat[3] = flat[7] = 0.f;
      still_constants.push_back(constants[3]);
      still_constants.push_back(ConstantBuffer(flat.data(), sizeof(flat)));
    }
    std::vector<ComPtr<ID3D11ShaderResourceView>> textures(bindings.textures.begin(), bindings.textures.end());
    for (int map = 0; map < 3; ++map) {
      std::vector<float> texels(64 * 64 * 4);
      for (float& value : texels) value = random(0.f, 1.f);
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = 64 * 16};
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&desc, &initial, &texture);
      device->CreateShaderResourceView(texture.Get(), nullptr, &textures.emplace_back());
    }
    // Each vertex its inputs x 4 floats: the bones as above, the instance's base row in TEXCOORD3.x, the rest random.
    constexpr int VERTICES = 256;
    const int inputs = 13 + feather.bones_inputs;
    std::vector<float> vertices;
    for (int vertex = 0; vertex < VERTICES; ++vertex) {
      for (int input = 0; input < inputs; ++input) {
        for (int component = 0; component < 4; ++component) {
          float value = random(-1.f, 1.f);
          if (input == 1) value = (feather.bones_inputs == 1 && component == 0) ? random(0.f, 1.f) : std::floor(random(0.f, 6.f)) / 255.f;
          if (input == 2 && feather.bones_inputs == 2) value = random(0.f, 0.33f);
          if (input == 2 + feather.bones_inputs) value = random(0.f, 1.f);
          if (input == inputs - 5 && component == 0) value = std::floor(random(0.f, 40.f));
          vertices.push_back(value);
        }
      }
    }
    const auto reference = StreamOut(game, "TEXCOORD", vertices, constants, 0, textures);
    const auto reference_uv = StreamOut(game, "TEXCOORD", vertices, constants, 1, textures);
    const auto still = StreamOut(game, "TEXCOORD", vertices, still_constants, 0, textures);
    const auto worlds = StreamOut(capture, "TEXCOORD", vertices, constants, 0, textures);
    const auto cut_outs = StreamOut(cut_out, "TEXCOORD", vertices, constants, 0, textures);
    if (reference.size() != VERTICES * 4 || reference_uv.size() != VERTICES * 4 || still.size() != VERTICES * 4 || worlds.size() != VERTICES * 4
        || cut_outs.size() != VERTICES * 4) {
      CHECK(false, "feathers %s: stream output sizes", feather.game);
      continue;
    }
    double error = 0.0;
    double uv_error = 0.0;
    int swayed = 0;
    int not_finite = 0;
    for (size_t point = 0; point < reference.size(); point += 4) {
      double off = 0.0;
      double sway_length = 0.0;
      for (size_t component = 0; component < 3; ++component) {
        const double truth = reference[point + component];
        off = std::max({off, std::abs(worlds[point + component] - truth) / std::max(1.0, std::abs(truth)),
                        std::abs(cut_outs[point + component] - truth) / std::max(1.0, std::abs(truth))});
        sway_length += std::abs(still[point + component] - truth);
        if (!std::isfinite(truth) || !std::isfinite(worlds[point + component]) || !std::isfinite(cut_outs[point + component])) ++not_finite;
      }
      error = std::max(error, off);
      if (sway_length > 1e-3) ++swayed;
      uint32_t packed;
      std::memcpy(&packed, &cut_outs[point + 3], 4);
      uv_error = std::max({uv_error, static_cast<double>(std::abs(HalfToFloat(packed & 0xFFFFu) - reference_uv[point])),
                           static_cast<double>(std::abs(HalfToFloat(packed >> 16) - reference_uv[point + 1]))});
    }
    const int moved = OffOrigin(reference);
    CHECK(not_finite == 0, "feathers %s: %d values not finite", feather.game, not_finite);
    CHECK(moved > VERTICES / 2, "feathers %s: only %d of %d vertices skinned off the origin", feather.game, moved, VERTICES);
    CHECK(error < 1e-5, "feathers %s: the capture %g off the game's world position", feather.game, error);
    CHECK(uv_error < 1.0 / 1024.0, "feathers %s: the UV %g off the game's", feather.game, uv_error);
    CHECK(swayed > VERTICES / 8, "feathers %s: CONTROL only %d of %d vertices sway", feather.game, swayed, VERTICES);
    std::printf("12 %s: the captures' world within %.2g of the game's, the UV within %.2g (%d of %d vertices skinned off the origin, %d swayed)\n",
                feather.game, error, uv_error, moved, VERTICES, swayed);
  }
}

// rigid_default (1ACBD907) moved by 6A599241's motion shader and recorded by its rows: the same clip position, and the recorded
// rows place the vertices where the game does.
static void TestRigidDefaultMotion(const std::string& game_folder, const std::string& built_folder) {
  const auto game = ReadFile(game_folder + "\\0x1ACBD907.vs_5_0.cso");
  const auto motion = ReadFile(built_folder + "\\motion_rigid_rigidambientmapground_6a59.cso");
  const auto record = ReadFile(built_folder + "\\motion_record_rigid_rigidambientmapground_6a59.cso");
  CHECK(!game.empty() && !motion.empty() && !record.empty(), "rigid_default: the csos");
  if (game.empty() || motion.empty() || record.empty()) return;
  Random random;
  const std::array<float, 20> rigid_config = {};
  const std::array<ComPtr<ID3D11Buffer>, 3> constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA)), ConstantBuffer(rigid_config.data(), sizeof(rigid_config)),
                                                         ConstantBuffer(rigid_config.data(), sizeof(rigid_config))};
  constexpr size_t VERTICES = 256;
  constexpr size_t INPUTS = 13;
  std::vector<float> vertices(VERTICES * INPUTS * 4);
  for (float& value : vertices) value = random(-1.f, 1.f);
  const auto worlds = StreamOut(game, "TEXCOORD", vertices, constants);
  const auto positions = StreamOut(game, "SV_Position", vertices, constants);
  const auto motion_positions = StreamOut(motion, "SV_Position", vertices, constants);
  std::vector<float> recorded(worlds.size(), 1.f);
  std::vector<float> wrong(worlds.size(), 1.f);  // CONTROL: the next row in each one's place
  for (UINT row = 0; row < 3; ++row) {
    const auto rows = StreamOut(record, "TEXCOORD", vertices, constants, row);
    const auto next = StreamOut(record, "TEXCOORD", vertices, constants, (row + 1) % 3);
    if (rows.size() != worlds.size() || next.size() != worlds.size()) {
      CHECK(false, "rigid_default: stream output sizes");
      return;
    }
    const auto place = [&](const std::vector<float>& values, size_t vertex) {
      const float* const position = &vertices[vertex * INPUTS * 4];
      return (position[0] * values[vertex * 4]) + (position[1] * values[(vertex * 4) + 1]) + (position[2] * values[(vertex * 4) + 2]) + values[(vertex * 4) + 3];
    };
    for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
      recorded[(vertex * 4) + row] = place(rows, vertex);
      wrong[(vertex * 4) + row] = place(next, vertex);
    }
  }
  if (worlds.size() != VERTICES * 4 || positions.size() != VERTICES * 4 || motion_positions.size() != VERTICES * 4) {
    CHECK(false, "rigid_default: stream output sizes");
    return;
  }
  const double error = Worst(worlds, recorded);
  const double motion_error = Worst(positions, motion_positions);
  const double control_error = Worst(worlds, wrong);
  CHECK(OffOrigin(worlds) == static_cast<int>(VERTICES), "rigid_default: vertices at the origin");
  CHECK(error < 1e-5, "rigid_default: the recorded rows place %g off the game's world position", error);
  CHECK(motion_error < 1e-5, "rigid_default: the motion shader's SV_Position %g off the game's", motion_error);
  CHECK(control_error > 1e-2, "rigid_default: CONTROL the rows in another order = the game's (%g)", control_error);
  std::printf("13 1ACBD907: the recorded rows' world within %.2g of the game's, the motion shader's SV_Position within %.2g; CONTROL the "
              "rows in another order %.2g\n",
              error, motion_error, control_error);
}

// The largest difference in metres (Worst is relative: small beside the camera's clip values).
static double Farthest(const std::vector<float>& reference, const std::vector<float>& values) {
  double farthest = 0.0;
  for (size_t index = 0; index < std::min(reference.size(), values.size()); ++index) {
    farthest = std::max(farthest, static_cast<double>(std::abs(reference[index] - values[index])));
  }
  return farthest;
}

// Troy's campaign ground of own tiles in the shadow pass (38232691) gives SV_Position alone; the rays capture it with
// rt_capture_terrain_custom, made of its main pass 8974E616: both game shaders place the same vertices at the same spot.
static void TestCustomTerrain(const std::string& game_folder) {
  const std::string folder = game_folder + "\\..\\..\\dump_shader_twtroy_pack\\cso\\0x";
  const auto shadow = ReadFile(folder + "38232691.vs_5_0.cso");
  const auto main_pass = ReadFile(folder + "8974E616.vs_5_0.cso");
  CHECK(!shadow.empty() && !main_pass.empty(), "custom terrain: the game's csos");
  if (shadow.empty() || main_pass.empty()) return;
  Random random;
  std::vector<ComPtr<ID3D11Buffer>> constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA))};
  for (int slot = 1; slot <= 2; ++slot) {
    std::array<float, 80> values = {};
    for (float& value : values) value = random(0.1f, 1.f);
    constants.push_back(ConstantBuffer(values.data(), sizeof(values)));
  }
  std::vector<float> texels(static_cast<size_t>(64 * 64 * 4));
  for (float& value : texels) value = random(0.f, 1.f);
  const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = 64 * 16};
  ComPtr<ID3D11Texture2D> texture;
  std::vector<ComPtr<ID3D11ShaderResourceView>> textures(1);
  device->CreateTexture2D(&desc, &initial, &texture);
  device->CreateShaderResourceView(texture.Get(), nullptr, &textures[0]);
  constexpr size_t VERTICES = 256;
  std::vector<float> vertices(VERTICES * 8 * 4);
  for (float& value : vertices) value = random(-1.f, 1.f);
  const auto reference = StreamOut(shadow, "SV_Position", vertices, constants, 0, textures);
  const auto positions = StreamOut(main_pass, "SV_Position", vertices, constants, 0, textures);
  const std::vector<ComPtr<ID3D11ShaderResourceView>> flat(1);
  const auto without_heights = StreamOut(main_pass, "SV_Position", vertices, constants, 0, flat);
  const bool sizes = reference.size() == VERTICES * 4 && positions.size() == reference.size() && without_heights.size() == reference.size();
  CHECK(sizes, "custom terrain: stream output sizes");
  if (!sizes) return;
  const double error = Worst(reference, positions);
  const double control = Farthest(reference, without_heights);
  CHECK(error < 1e-5, "custom terrain: the main pass %g off the shadow pass", error);
  CHECK(control > 1e-3, "custom terrain: CONTROL without the height map the same (%g)", control);
  std::printf("14 Troy 38232691: its main pass 8974E616 (the capture's) within %.2g of its SV_Position; CONTROL without the height map %.2g off\n", error, control);
}

// Rigid shaders with their own vertex movement: the campaign's palms (their sway), the three standards (their waves) and the
// campaign's mountains (the height map under them): the motion shader's SV_Position and the captures' world position against the
// game's own vertex shader's, from the same random vertices.
// Troy's two trees with the palms' integer noise: from its own dump beside `game_folder`'s, when its built csos are given.
static void TestMovedRigids(const std::string& game_folder, const std::string& built_folder, const std::string& troy_built_folder) {
  struct Moved {
    const char* game;
    const char* motion;   // null: none
    const char* capture;  // null: none
    const char* cut_out;  // null: none
    bool slices;          // the height map in slices (the mountains' array)
    bool troy = false;
  };
  for (const Moved& moved : {Moved{"1C4B8681", "motion_tree_rigidstandard_campaign_trees_1c4b", nullptr, nullptr, false},
                             Moved{"281A331A", "motion_rigid_phar_standard_dynamic_281a", "rt_capture_standard_dynamic", "rt_capture_standard_dynamic_cut_out", false},
                             Moved{"2C00FCA9", "motion_rigid_phar_banners_standard_dynamic_2c00", nullptr, nullptr, false},
                             Moved{"AF88E0A3", "motion_rigid_phar_cinematic_banners_af88", nullptr, nullptr, false},
                             Moved{"58733DB8", nullptr, "rt_capture_campaign_mountain", nullptr, false},
                             Moved{"2F2A0E7E", "motion_rigid_cloth_wind_2f2a", "rt_capture_cloth_wind", "rt_capture_cloth_wind_cut_out", false},
                             Moved{"513D52B1", "motion_rigid_vertexpush_513d", nullptr, nullptr, false},
                             Moved{"1FEF98F9", "motion_oldocean_ocean_1fef", nullptr, nullptr, false},
                             Moved{"5C5A5D8A", "motion_ocean_deep_ocean2_5c5a", nullptr, nullptr, false},
                             Moved{"E383E0D4", "motion_ocean_shallow_ocean2_e383", nullptr, nullptr, false},
                             Moved{"D23C2625", "motion_ocean_coast_ocean2_d23c", nullptr, nullptr, false},
                             Moved{"2455E363", "motion_grass_vfx_phar_fire_base_2455", nullptr, nullptr, false},
                             Moved{"80AFAC64", "motion_grass_vfx_phar_house_flame_80af", nullptr, nullptr, false},
                             Moved{"58733DB8", nullptr, "rt_capture_campaign_mountain", nullptr, true},
                             Moved{"3EF23291", "motion_tree_troy_prefab_sky_cylinder_3ef2", nullptr, nullptr, false},
                             Moved{"54D2CFBD", "motion_tree_rigidstandard_campaign_trees_54d2", nullptr, nullptr, false, true},
                             Moved{"EF212374", "motion_tree_troy_prefab_sky_cylinder_ef21", nullptr, nullptr, false, true}}) {
    if (moved.troy && troy_built_folder.empty()) {
      std::printf("14 Troy's %s: NOT RUN (no folder of Troy's built csos given)\n", moved.game);
      continue;
    }
    const std::string& built = moved.troy ? troy_built_folder : built_folder;
    const auto game = ReadFile((moved.troy ? game_folder + "\\..\\..\\dump_shader_twtroy_pack\\cso" : game_folder) + "\\0x" + moved.game + ".vs_5_0.cso");
    CHECK(!game.empty(), "moved %s: the game's cso", moved.game);
    if (game.empty()) continue;
    Random random;
    const bool palm = moved.game == std::string_view("1C4B8681") || moved.game == std::string_view("54D2CFBD");
    // b1-b4 random values from 0.1 to 1 but the selection (c4) off; the palms' rigid_config is their b2.
    std::vector<ComPtr<ID3D11Buffer>> constants = {ConstantBuffer(CAMERA.data(), sizeof(CAMERA))};
    // CONTROL: the wind, the material and the height map's scale at 0, and a second later.
    auto later = CAMERA;
    later[104] += 1.f;  // time_in_sec (c26.x)
    std::vector<ComPtr<ID3D11Buffer>> still_constants = {ConstantBuffer(later.data(), sizeof(later))};
    for (int slot = 1; slot <= 4; ++slot) {
      std::array<float, 80> values = {};
      const bool selection = slot == (palm ? 2 : 1);
      if (!selection) {
        for (float& value : values) value = random(0.1f, 1.f);
      }
      const bool mountain_map = moved.motion == nullptr && slot == 3;
      if (mountain_map) values[30] = values[31] = moved.slices ? 2.f : 1.f;
      constants.push_back(ConstantBuffer(values.data(), sizeof(values)));
      if (!mountain_map) {
        values = {};
      } else {
        values[0] = 0.f;
      }
      still_constants.push_back(ConstantBuffer(values.data(), sizeof(values)));
    }
    // t0-t5 random maps from 0 to 1 (the mountains' t0, the selection's ids, none; their t2 an array of 4).
    std::vector<ComPtr<ID3D11ShaderResourceView>> textures(moved.motion == nullptr ? 1 : 0);
    for (int map = moved.motion == nullptr ? 1 : 0; map <= 5; ++map) {
      const UINT slices = (moved.motion == nullptr && map == 2) ? 4 : 1;
      std::vector<float> texels(static_cast<size_t>(64 * 64 * 4) * slices);
      for (float& value : texels) value = random(0.f, 1.f);
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = slices, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      std::array<D3D11_SUBRESOURCE_DATA, 4> initial = {};
      for (UINT slice = 0; slice < slices; ++slice) initial[slice] = {.pSysMem = &texels[static_cast<size_t>(64 * 64 * 4) * slice], .SysMemPitch = 64 * 16};
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&desc, initial.data(), &texture);
      device->CreateShaderResourceView(texture.Get(), nullptr, &textures.emplace_back());
    }
    constexpr size_t VERTICES = 256;
    UINT stride = 0;
    InputLayout(game, &stride);
    const size_t inputs = stride / 16;
    std::vector<float> vertices(VERTICES * inputs * 4);
    for (float& value : vertices) value = random(-1.f, 1.f);
    for (size_t vertex = 0; vertex < VERTICES && inputs > 5; ++vertex) {
      for (size_t component = 0; component < 4; ++component) vertices[(((vertex * inputs) + 5) * 4) + component] = random(0.f, 1.f);  // COLOR0
    }
    // POSITION4.w: the mesh's own number from 0 to 1000 (the flames' and the cinematic banners' strength).
    for (size_t vertex = 0; vertex < VERTICES && inputs > 9; ++vertex) vertices[(((vertex * inputs) + 9) * 4) + 3] = random(0.f, 1000.f);
    const char* const place = (moved.capture == nullptr) ? "SV_Position" : "TEXCOORD";  // the oceans and flames give no world position
    const auto worlds = StreamOut(game, place, vertices, constants, 0, textures);
    const auto still = StreamOut(game, place, vertices, still_constants, 0, textures);
    CHECK(worlds.size() == VERTICES * 4 && still.size() == VERTICES * 4, "moved %s: stream output sizes", moved.game);
    if (worlds.size() != VERTICES * 4 || still.size() != VERTICES * 4) continue;
    CHECK(std::ranges::all_of(worlds, [](float value) { return std::isfinite(value); }), "moved %s: values not finite", moved.game);
    const double control_error = Farthest(worlds, still);
    CHECK(control_error > 1e-3, "moved %s: CONTROL its own movement not in play (%g)", moved.game, control_error);
    std::printf("14 %s%s:", moved.game, moved.slices ? " (slices)" : "");
    if (moved.motion != nullptr) {
      const auto motion = ReadFile(built + "\\" + moved.motion + ".cso");
      const auto positions = StreamOut(game, "SV_Position", vertices, constants, 0, textures);
      const auto motion_positions = motion.empty() ? std::vector<float>() : StreamOut(motion, "SV_Position", vertices, constants, 0, textures);
      const double error = (motion_positions.size() == positions.size()) ? Worst(positions, motion_positions) : INFINITY;
      CHECK(error < 1e-5, "moved %s: the motion shader's SV_Position %g off the game's", moved.game, error);
      std::printf(" the motion shader's SV_Position within %.2g of the game's;", error);
    }
    for (const char* const name : {moved.capture, moved.cut_out}) {
      if (name == nullptr) continue;
      const auto capture = ReadFile(built_folder + "\\" + name + ".cso");
      const auto captured = capture.empty() ? std::vector<float>() : StreamOut(capture, "TEXCOORD", vertices, constants, 0, textures);
      const auto uvs = StreamOut(game, "TEXCOORD", vertices, constants, 1, textures);
      double error = (captured.size() == worlds.size()) ? 0.0 : INFINITY;
      double uv_error = 0.0;
      for (size_t point = 0; point < captured.size(); point += 4) {
        for (size_t component = 0; component < 3; ++component) {
          const double truth = worlds[point + component];
          const double off = std::abs(captured[point + component] - truth) / std::max(1.0, std::abs(truth));
          error = std::isfinite(off) ? std::max(error, off) : INFINITY;
        }
        if (name != moved.cut_out) continue;
        uint32_t packed;
        std::memcpy(&packed, &captured[point + 3], 4);
        uv_error = std::max({uv_error, static_cast<double>(std::abs(HalfToFloat(packed & 0xFFFFu) - uvs[point])),
                             static_cast<double>(std::abs(HalfToFloat(packed >> 16) - uvs[point + 1]))});
      }
      CHECK(error < 1e-5, "moved %s: %s %g off the game's world position", moved.game, name, error);
      CHECK(uv_error < 1.0 / 1024.0, "moved %s: %s's UV %g off the game's", moved.game, name, uv_error);
      std::printf(" %s within %.2g, UV %.2g;", name, error, uv_error);
    }
    std::printf(" CONTROL without its movement %.2g\n", control_error);
  }
}

#include "./patched_shaders.hpp"
#include "./made_shaders.hpp"
#include "./campaign_shadow_map.hpp"

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: pharaoh.exe <the game's csos> <the add-on's built csos> [Pharaoh.exe] [Troy's built csos] [made_shaders.py's list]\n");
    return 2;
  }
  const std::string exe = (argc > 3) ? argv[3] : R"(C:\Program Files (x86)\Steam\steamapps\common\Total War PHARAOH DYNASTIES\Pharaoh.exe)";
  TestValueOwners();
  TestShadowCascades(exe);
  TestDeadUnits(exe);
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 1;
  }
  TestCampaignTrees(argv[1], argv[2]);
  TestPalmsOutOfView(argv[1]);
  TestPlacedRopes(argv[1], argv[2]);
  TestCampaignVegetation(argv[1], argv[2]);
  TestFur(argv[1], argv[2]);
  TestEightBones(argv[1], argv[2]);
  TestFeathers(argv[1], argv[2]);
  TestRigidDefaultMotion(argv[1], argv[2]);
  TestMovedRigids(argv[1], argv[2], (argc > 4) ? argv[4] : "");
  TestCustomTerrain(argv[1]);
  TestVfxBrightness(argv[1]);
  TestFogStrength(argv[1]);
  TestFogShadowCopies(argv[1], argv[2]);
  TestShadowsOff(argv[1]);
  TestBakedOnly(argv[1]);
  if (argc > 5) {
    TestEveryMade(argv[5]);
  } else {
    std::printf("17 every made vertex shader: NOT RUN (no list: made_shaders.py)\n");
  }
  campaign_shadow_map::Test(argv[1], (argc > 4) ? argv[4] : "");
  TestCardLean(argv[1], argv[2], (argc > 4) ? argv[4] : "");
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
