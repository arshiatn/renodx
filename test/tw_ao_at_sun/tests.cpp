// Our ambient occlusion where the game draws none (its SSAO off: every graphics preset of Attila's but the top one), and the
// fences' cut-outs without a shadow pass (its shadows off): twattila/ao_at_sun.hpp, rt_scene.hpp OnSunDraw, ao_readers.hpp and
// rt_scene.hpp InstallCutOuts with the rows of Attila's own addon.cpp, read from its text. On the graphics card at 3840 x 2160,
// the hooks called as command_action.hpp calls them for a draw of that shader, on recorded frames (the depth, camera, AO and
// lighting constants of a day and a night battle).
// Bars, written before the first run (each T line's own; no tolerance anywhere):
// T1 GT-VBAO at a sun draw without an AO pass before it: the texture at the draw's AO slot holds, texel for texel and bit for
//    bit, what the same build draws in the game's AO pass from the same depth and camera (three frames in a row, so the history
//    is in it), plain, with Temporal Smoothing and the Denoiser, at half resolution, with Sky Light Through Openings, under Ray
//    Reconstruction (raw, white noise). CONTROL:
//    that picture is no white one (at least a tenth of it below 1).
// T2 the same with nothing bound at the slot, and with the slot of a second sun draw (t5) in the same frame.
// T3 the rays' AO: a white 1 x 1 at the slot, and nothing there: the red of what the draw reads is the rays' AO in every pixel, at
//    100 % and at a 67 % render scale, where the texture is as large as the view (Attila's sun shaders read it as the whole view).
//    CONTROL: without Host::sun_ao_whole_view the 67 % texture is the display's size (the view's uv then reads another pixel).
// T4 the game's AO pass ran, also one into a half-size target: the slot keeps what the game bound, GT-VBAO's and the rays' alike
//    (never two AOs). CONTROL: with the pass's hook left out the slot is taken (the bar can fail).
// T5 the in-game SSAO switched during a battle: eight frames, the pass there or not in turn, Temporal Smoothing and the Denoiser on:
//    each bit for bit the frames with the pass always there; the texture's memory back once the pass is there again.
// T6 left alone: a multisampled depth, another view (its own viewport; its own smaller G-buffer, drawn before or after the main one;
//    after the tone mapper, the add-on's own hook of it with Anti-Aliasing off too), GT-VBAO not wanted, the frame before the first
//    Update.
// T7 a 67 % render scale: as T1, the texture as large as the view.
// T8 another display size, the device lost, another device: the texture made again there, T1's picture.
// T9 every binding of the sun draw but its AO slot as before the hooks (all of the pixel stage's, the targets, the states, the
//    vertex stage's, the compute stage's), and not one message of the D3D11 debug layer.
// T10 the AO's readers after the sun draws (the environment pass's builds, t7): ours during the draw, the game's view after it
//    with its reference count, GT-VBAO's and the rays', also where the game has another view of the same texture there; another
//    view's draw and another texture at the slot: untouched. Attila's also at half the view's size at a 67 % render scale (the in-game
//    Screen Space Reflections at the lower step, preset 3): GT-VBAO's and the rays'; CONTROL: a small view that is not half of it: untouched.
// T11 a game with a compute AO pass (Host::dispatch; Warhammer's, Troy's): its output at the slot, the compute stage as before.
// T12 the cut-outs: each of the 93 G-buffer pixel shaders that clip a rigid mesh (54 of the game's, 39 of The Dawnless Days') notes the
//    texture at t0 (rt_core.hpp CutOutTexture), as the shadow pass's does; CONTROL: another G-buffer pixel shader's draw does not.
// T13 the rows against the bytes: each sun build's AO slot is where its s_ssao is bound (none where it has none or reads a
//    multisampled G-buffer), its sky's cube where its s_environment is (12 builds; none in the mirror's view, under MSAA or without one;
//    planted: run.ps1's `sky`), each reader's AO too, and each cut-out shader samples s_diffuse_map at t0 and discards. And the other way
//    round over the whole dump: each single-sampled reader of s_ssao (50) is a sun row, a listed reader or one of the 20 torch and
//    fire lights (left out on purpose: T14), and each rigid* ps30_gbuffer* shader that samples s_diffuse_map at t0 and discards is
//    in the list (grass, branches, leaves and campaign plants are not: foliage has its own cut-outs).
// T14 torch and fire light has no ambient occlusion of ours with the in-game SSAO off (direct light: NVIDIA's form): after a sun
//    draw that read GT-VBAO or the rays' AO, at 100 % and 67 %, a white 1 x 1 or nothing at the slot, a torch's draw that binds
//    nothing anew there has the game's view: 160 of 160 (20 shaders, 8 set-ups). CONTROL: each of the 8 sun draws read ours.
// T17 (Attila 64) the game's AO pass ran and left the rays to the sun draws (rt_scene.hpp OnAmbientOcclusionDraw; own test: our wiring at the
//    game's draws): the sun draw reads the rays' AO in every pixel, not the pass's picture, which is at the slot again after it; the
//    environment pass (t7) reads what the sun draw read; a torch reads it under Darkens' "Game's Look", ones under "NVIDIA's".
// T15 the builds at the sun draw read neither the game's SSAO constants (b1: nothing sets them with it off) nor its quad's texture
//    coordinates.
// T16 with Anti-Aliasing off (its default) in a host that asks for no camera (Rome II, Thrones of Britannia) the hook still knows the
//    display's size after a present, and GT-VBAO is drawn. It has to fail at 72a40c3e3.
// Rome II and Thrones of Britannia (run.ps1 -Game): their own builds, sun rows and install lines, T1 to T11, T14 and T15 (Rome II has no
// reader beside the sun draws: no T10; neither has a sky build). Their rows against the game's bytes and their cut-outs:
// tw_sun_draw_ao, tw_rome2_thrones_masks_blood. With their add-on before it (-Revision a57123d98) T1, T2, T7 and T8 have to fail.
// The same file built on the tree before the change (run.ps1 -Tree) has to fail T1, T2, T3, T10, T12 and T13; with a planted fault
// (run.ps1 -Fault) the line named there.
// tests.exe <frames.txt> <addon.cpp> <the dumped csos folders (the game's packs', blood.pack's, The Dawnless Days')>
// Built with AO_ONE_MASK (run.ps1 -Part one_mask) it is one_mask.hpp's test instead: GT-VBAO and the Light Bounce from one march.
#include <windows.h>
#include <d3d11_1.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <ranges>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/ao_pass.hpp"
#include "src/games/twattila/ao_readers.hpp"
#include "src/games/twattila/rt_scene.hpp"
#if defined(AO_GAME_ROME2)
#include "src/games/twrome2/shared.h"
#elif defined(AO_GAME_THRONES)
#include "src/games/twthronesofbritannia/shared.h"
#else
#include "src/games/twattila/shared.h"
#define AO_GAME_ATTILA
#endif
#include "test/tw_particle_history/mock_reshade.hpp"
#if __has_include("src/games/twattila/ao_at_sun.hpp")
#include "src/games/twattila/ao_at_sun.hpp"
#define AO_AT_SUN_THERE 1
#else
#define AO_AT_SUN_THERE 0  // the tree before the change: no such hook, no list of cut-out G-buffer shaders
#endif

using Microsoft::WRL::ComPtr;
namespace action = renodx::utils::command_action;
namespace ao = twattila::ao_pass;
namespace core = twattila::rt_scene;
namespace history = twattila::frame_history;
using SunDraw = twattila::light_bounce::SunDraw;

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "AO at the sun draws test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr std::array<UINT, 2> VIEW = {2560, 1440};  // a 67 % render scale
#if defined(AO_GAME_ROME2)
constexpr uint32_t GAME_AO = 0x1ED22F9C;   // ssao01
constexpr uint32_t SUN = 0x0AF04E16;       // s_ssao at t4
constexpr uint32_t SKIN_SUN = 0x4C4B1D0F;  // s_ssao at t6
constexpr UINT SKIN_AO_SLOT = 6;
#elif defined(AO_GAME_THRONES)
constexpr uint32_t GAME_AO = 0xBD389EF1;   // ssao00
constexpr uint32_t SUN = 0x1B10DDD8;       // s_ssao at t4
constexpr uint32_t SKIN_SUN = 0x2A84FFA0;  // s_ssao at t5
constexpr UINT SKIN_AO_SLOT = 5;
#else
constexpr uint32_t GAME_AO = 0xBD389EF1;            // ssao00
constexpr uint32_t SUN = 0xC64DB947;                // directionallight slm, s_ssao at t4 (the trace of 2026-12-16)
constexpr uint32_t SKIN_SUN = 0x39BCCAB9;           // skinlm, s_ssao at t5
constexpr UINT SKIN_AO_SLOT = 5;
#endif
constexpr uint32_t READER = 0x47D75349;             // the environment pass, s_ssao at t7
constexpr uint32_t SHADOW_CUT_OUT = 0xF79BFB14;     // rigidcommon ps30_shadow_alpha_test
constexpr uint32_t COMPUTE_AO = 0x5EED0003;
// The torch and fire lights (pointlight* slm, with and without point shadows) that multiply their light by s_ssao.
constexpr std::array<uint32_t, 20> TORCHES = {
    0x6426B042, 0x89FF812E, 0x593989DE, 0xB8F368CF, 0xC15B836C, 0xC499C463, 0x2F02F050, 0xEA5A7C4F, 0xD0F7E8B9, 0xA932AFD8,
    0x181545DF, 0xA7D5B0B1, 0x463D51CA, 0x194C988B, 0xD18997A5, 0xB5C224DF, 0xD17728DD, 0x490DFC4B, 0xE48A600D, 0x5C3798EA,
};
constexpr size_t CUT_OUT_COUNT = 93;

int failures = 0;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  if (!passed) ++failures;
}

void Require(bool passed, const char* what) {
  if (passed) return;
  std::printf("FAIL setup: %s\n", what);
  std::exit(1);
}

std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Attila's rows, from its addon.cpp's text.
struct Tables {
  std::vector<SunDraw> sun_draws;
  std::vector<twattila::ao_readers::AoReader> readers;
  std::vector<uint32_t> cut_outs;
  bool whole_view = false;
  bool at_sun = false;  // the AO at the sun draws installed before the replacements, and told of every frame
};

std::string Block(const std::string& text, const std::string& name, const std::string& end) {
  const size_t begin = text.find(name + " = ");
  if (begin == std::string::npos) return {};
  return text.substr(begin, text.find(end, begin) - begin);
}

Tables ReadTables(const std::string& path) {
  const std::vector<uint8_t> bytes = ReadFile(path);
  const std::string text(bytes.begin(), bytes.end());
  Tables tables = {.whole_view = text.find("host.sun_ao_whole_view = true;") != std::string::npos,
                   .at_sun = text.find("ao_at_sun::Install({.game_passes = GAME_AO_PASSES, .pass = &AO_AT_SUN_DRAW}, LIGHT_BOUNCE_DRAWS);")
                                 < text.find("  renodx::mods::shader::Use(DLL_PROCESS_ATTACH")
                             && text.find("ao_at_sun::Update(shader_injection.ssao_mode >= 1.f && shader_injection.rt_ambient_alone == 0.f);") != std::string::npos};
  const auto number = [](const std::string& row, const std::string& field, UINT missing) {
    std::smatch match;
    return std::regex_search(row, match, std::regex("\\." + field + " = ([0-9]+)")) ? static_cast<UINT>(std::stoul(match[1])) : missing;
  };
  const std::regex row_of("\\{\\.shader_hash = 0x([0-9A-F]{8})[^}]*\\}");
  const std::string sun = Block(text, "LIGHT_BOUNCE_DRAWS", "}};");
  for (std::sregex_iterator row(sun.begin(), sun.end(), row_of); row != std::sregex_iterator(); ++row) {
    const std::string fields = row->str();
    tables.sun_draws.push_back({.shader_hash = static_cast<uint32_t>(std::stoul((*row)[1], nullptr, 16)),
                                .standard = fields.find(".standard = true") != std::string::npos,
                                .gbuffer_slot = number(fields, "gbuffer_slot", 0),
                                .camera_slot = number(fields, "camera_slot", 0),
                                .lighting_slot = number(fields, "lighting_slot", 2),
                                .ao_slot = number(fields, "ao_slot", UINT_MAX),
                                .sky_slot = number(fields, "sky_slot", UINT_MAX)});
  }
  const std::string readers = Block(text, "AO_READERS", "}};");
  for (std::sregex_iterator row(readers.begin(), readers.end(), row_of); row != std::sregex_iterator(); ++row) {
    tables.readers.push_back({.shader_hash = static_cast<uint32_t>(std::stoul((*row)[1], nullptr, 16)), .ao_slot = number(row->str(), "ao_slot", UINT_MAX)});
  }
  const std::string cut_outs = Block(text, "RIGID_CUT_OUT_PIXEL_SHADERS", "});");
  const std::regex hash("0x([0-9A-F]{8})");
  for (std::sregex_iterator found(cut_outs.begin(), cut_outs.end(), hash); found != std::sregex_iterator(); ++found) {
    tables.cut_outs.push_back(static_cast<uint32_t>(std::stoul((*found)[1], nullptr, 16)));
  }
  // WithTwins: The Dawnless Days' build of a listed one.
  const std::string twins = Block(text, "TDD_TWINS", "}};");
  const std::regex twin_of("\\.game = 0x([0-9A-F]{8}), \\.twin = 0x([0-9A-F]{8})");
  for (std::sregex_iterator found(twins.begin(), twins.end(), twin_of); found != std::sregex_iterator(); ++found) {
    if (std::ranges::find(tables.cut_outs, static_cast<uint32_t>(std::stoul((*found)[1], nullptr, 16))) == tables.cut_outs.end()) continue;
    tables.cut_outs.push_back(static_cast<uint32_t>(std::stoul((*found)[2], nullptr, 16)));
  }
  return tables;
}

Tables tables;

const SunDraw& Row(uint32_t shader_hash) {
  const auto found = std::ranges::find(tables.sun_draws, shader_hash, &SunDraw::shader_hash);
  Require(found != tables.sun_draws.end(), "a sun draw's row");
  return *found;
}

// The slot the game's bytes read their AO at, whatever the row says (T13 holds both to the bytes).
constexpr UINT SUN_AO_SLOT = 4;
constexpr UINT READER_AO_SLOT = 7;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11InfoQueue> messages;
mock::Device game_device;
mock::CommandList cmd_list;
bool debug_layer = false;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
};

Texture MakeTexture(UINT width, UINT height, DXGI_FORMAT format, const void* texels = nullptr, UINT texel_bytes = 0, UINT samples = 1) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = samples},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * texel_bytes};
  Require(SUCCEEDED(device->CreateTexture2D(&desc, texels != nullptr ? &data : nullptr, &made.texture))
              && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))
              && SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv)),
          "a texture");
  return made;
}

ComPtr<ID3D11Buffer> MakeConstants(std::span<const uint8_t> bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> made;
  Require(SUCCEEDED(device->CreateBuffer(&desc, &data, &made)), "constants");
  return made;
}

// A frame's files (frames.py): the depth (D24S8's bits), camera_VS_PS, ssao_resolve_PS, the sun draw's lighting_VS_PS.
struct Recorded {
  std::string name;
  std::vector<uint8_t> depth;
  std::vector<uint8_t> camera;
  std::vector<uint8_t> ao_constants;
  std::vector<uint8_t> lighting;
};

// The game's side of the picture, on the device now.
struct Scene {
  UINT width = WIDTH;
  UINT height = HEIGHT;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  ComPtr<ID3D11DepthStencilView> depth_dsv;  // read only, as the sun draws'
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> ao_constants;
  ComPtr<ID3D11Buffer> lighting;
  Texture ao;       // the game's AO target
  Texture blurred;  // what its lights read with its SSAO on (blur_y's)
  Texture white;    // 1 x 1, what they read with it off
  Texture light;    // the sun draw's target
  Texture gbuffer;
};

ComPtr<ID3D11VertexShader> game_vertex_shader;
ComPtr<ID3D11PixelShader> game_pixel_shader;
ComPtr<ID3D11SamplerState> point_clamp;
ComPtr<ID3D11SamplerState> linear_wrap;
ComPtr<ID3D11RasterizerState> game_rasterizer;
ComPtr<ID3D11DepthStencilState> game_depth_state;
ComPtr<ID3D11BlendState> additive;
ComPtr<ID3D11ComputeShader> compute_ao;
ShaderInjectData settings = {};

ComPtr<ID3DBlob> Compile(const char* source, const char* model) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", model, 0, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler");
    Require(false, "a test shader");
  }
  return code;
}

void MakeDevice() {
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  const auto adapter = tw_test::Adapter();
  device.Reset();
  context.Reset();
  messages.Reset();
  debug_layer = SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr,
                                            &context))
                && SUCCEEDED(device.As(&messages));
  if (!debug_layer) {
    Require(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context)), "the device");
  } else {
    messages->SetMessageCountLimit(UINT64_MAX);
  }
  game_device.native = device;
  cmd_list.owner = &game_device;
  cmd_list.native = context;
  // The game's quad: SV_Position and its two texture coordinates.
  const auto vertex = Compile("void main(uint i : SV_VertexID, out float4 p : SV_Position, out float2 a : TEXCOORD0, out float2 b : TEXCOORD1) { a = float2(i & 1, i >> 1); b = a; "
                              "p = float4(a * float2(2, -2) + float2(-1, 1), 0, 1); }", "vs_5_0");
  const auto pixel = Compile("float4 main() : SV_Target { return 0.5f; }", "ps_5_0");
  const auto compute = Compile("Texture2D<float> depth : register(t2); cbuffer camera : register(b1) { float4 c[256]; } RWTexture2D<unorm float> o : register(u0); "
                               "[numthreads(8, 8, 1)] void main(uint3 i : SV_DispatchThreadID) { o[i.xy] = frac(depth[i.xy] * 977.f + c[26].w); }", "cs_5_0");
  Require(SUCCEEDED(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, game_vertex_shader.ReleaseAndGetAddressOf()))
              && SUCCEEDED(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, game_pixel_shader.ReleaseAndGetAddressOf()))
              && SUCCEEDED(device->CreateComputeShader(compute->GetBufferPointer(), compute->GetBufferSize(), nullptr, compute_ao.ReleaseAndGetAddressOf())),
          "the test's shaders");
  D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER};
  Require(SUCCEEDED(device->CreateSamplerState(&sampler, point_clamp.ReleaseAndGetAddressOf())), "a sampler");
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
  sampler.MaxLOD = D3D11_FLOAT32_MAX;
  Require(SUCCEEDED(device->CreateSamplerState(&sampler, linear_wrap.ReleaseAndGetAddressOf())), "a sampler");
  const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  // The sun draw's own: stencil tested, added to its target.
  const D3D11_DEPTH_STENCILOP_DESC keep = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_EQUAL};
  const D3D11_DEPTH_STENCIL_DESC depth_state = {.DepthEnable = FALSE, .DepthFunc = D3D11_COMPARISON_LESS, .StencilEnable = TRUE, .StencilReadMask = 3, .StencilWriteMask = 0,
                                                .FrontFace = keep, .BackFace = keep};
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  Require(SUCCEEDED(device->CreateRasterizerState(&rasterizer, game_rasterizer.ReleaseAndGetAddressOf()))
              && SUCCEEDED(device->CreateDepthStencilState(&depth_state, game_depth_state.ReleaseAndGetAddressOf()))
              && SUCCEEDED(device->CreateBlendState(&blend, additive.ReleaseAndGetAddressOf())),
          "the game's states");
}

// `view`: the camera's viewport dimensions (c29); `width` x `height`: its screen's (c27), the depth's corner of that size.
Scene MakeScene(const Recorded& recorded, std::array<UINT, 2> view, UINT width = WIDTH, UINT height = HEIGHT) {
  twattila::anti_aliasing::internal::display_size.store((uint64_t{width} << 32) | height);
  Scene scene = {.width = width, .height = height};
  std::vector<uint8_t> camera = recorded.camera;
  const auto put_size = [&camera](size_t constant, UINT x, UINT y) {
    const std::array<float, 4> size = {static_cast<float>(x), static_cast<float>(y), 1.f / static_cast<float>(x), 1.f / static_cast<float>(y)};
    std::memcpy(camera.data() + constant * 16, size.data(), sizeof(size));
  };
  std::vector<uint8_t> ao_constants = recorded.ao_constants;
  if (width != WIDTH || view[0] != WIDTH) {
    put_size(27, width, height);
    put_size(29, view[0], view[1]);
    const std::array<float, 2> resolution = {static_cast<float>(width), static_cast<float>(height)};  // ssao_resolve_PS g_AOResolution: the target's
    std::memcpy(ao_constants.data() + 24, resolution.data(), sizeof(resolution));
  }
  scene.camera = MakeConstants(camera);
  scene.ao_constants = MakeConstants(ao_constants);
  scene.lighting = MakeConstants(recorded.lighting);
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = recorded.depth.data(), .SysMemPitch = WIDTH * 4};
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                             .Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL};
  Require(SUCCEEDED(device->CreateTexture2D(&desc, &data, &scene.depth)) && SUCCEEDED(device->CreateShaderResourceView(scene.depth.Get(), &srv, &scene.depth_srv))
              && SUCCEEDED(device->CreateDepthStencilView(scene.depth.Get(), &dsv, &scene.depth_dsv)),
          "the depth");
  scene.ao = MakeTexture(width, height, DXGI_FORMAT_R16_FLOAT);
  scene.blurred = MakeTexture(width / 2, height / 2, DXGI_FORMAT_R16_FLOAT);
  constexpr uint32_t WHITE = UINT32_MAX;
  scene.white = MakeTexture(1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, &WHITE, sizeof(WHITE));
  scene.light = MakeTexture(width, height, DXGI_FORMAT_R11G11B10_FLOAT);
  scene.gbuffer = MakeTexture(width, height, DXGI_FORMAT_B8G8R8A8_UNORM);
  return scene;
}

// A texture's texels, `Texel` each.
template <typename Texel>
std::vector<Texel> Read(ID3D11ShaderResourceView* view, std::array<UINT, 2>* size, DXGI_FORMAT* format = nullptr) {
  Require(view != nullptr, "a view to read");
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  ComPtr<ID3D11Texture2D> texture;
  Require(SUCCEEDED(resource.As(&texture)), "a 2D texture to read");
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  *size = {desc.Width, desc.Height};
  if (format != nullptr) *format = desc.Format;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "a staging texture");
  context->CopyResource(staging.Get(), texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the texels");
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(texels.data() + size_t{row} * desc.Width, static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// A draw (or dispatch) of `shader_hash` through its registered hooks, in their order, as command_action.hpp RunCallbacks:
// `during` is the draw. Left out by one of them: false.
template <typename Arguments>
bool Command(uint32_t shader_hash, const Arguments& arguments, const std::function<void()>& during, const void* skipped_callback = nullptr) {
  using Context = action::CommandContext<Arguments>;
  std::vector<action::internal::CallbackRegistration> hooks;
  if (action::internal::shared.data != nullptr) {
    action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(shader_hash, [&](const auto& entry) {
      hooks.assign(entry.second.begin(), entry.second.end());
    });
  }
  Context command = {.cmd_list = &cmd_list, .arguments = arguments, .matched_shader_hash = shader_hash};
  std::vector<std::pair<action::CallbackResult<Context>, const void*>> results;
  bool drawn = true;
  for (const auto& hook : hooks) {
    if (hook.command_types != Arguments::COMMAND_TYPE || (skipped_callback != nullptr && hook.callback == skipped_callback)) continue;
    action::CallbackResult<Context> result;
    hook.invoke(&command, hook.callback_data, &result);
    results.emplace_back(result, hook.callback_data);
    if (result.bypass) {
      drawn = false;
      break;
    }
  }
  if (drawn) {
    during();
    for (const auto& [result, data] : results) {
      command.callback_data = data;
      if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
    }
  }
  for (const auto& [result, data] : results | std::views::reverse) {
    command.callback_data = data;
    if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
  }
  return drawn;
}

constexpr action::DrawArguments QUAD = {.vertex_count = 4, .instance_count = 1};

// Everything a hook could leave changed.
struct Bindings {
  std::vector<const void*> pixel_views;
  std::vector<const void*> others;
  std::vector<uint8_t> values;
  bool operator==(const Bindings&) const = default;
};

Bindings Bound() {
  Bindings bound;
  // The pointers alone, compared while the objects live (the scene's and the hooks' own hold them).
  const auto keep = [](std::vector<const void*>* list, auto* object) {
    list->push_back(object);
    if (object != nullptr) object->Release();
  };
  const auto value = [&bound](const auto& data) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&data);
    bound.values.insert(bound.values.end(), bytes, bytes + sizeof(data));
  };
  std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
  context->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  for (auto* view : views) keep(&bound.pixel_views, view);
  context->CSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  for (auto* view : views) keep(&bound.others, view);
  std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
  context->PSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  for (auto* buffer : buffers) keep(&bound.others, buffer);
  context->CSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  for (auto* buffer : buffers) keep(&bound.others, buffer);
  context->VSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  for (auto* buffer : buffers) keep(&bound.others, buffer);
  std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
  context->PSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  for (auto* sampler : samplers) keep(&bound.others, sampler);
  context->CSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  for (auto* sampler : samplers) keep(&bound.others, sampler);
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> outputs = {};
  context->CSGetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data());
  for (auto* output : outputs) keep(&bound.others, output);
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ID3D11DepthStencilView* depth_target = nullptr;
  context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth_target);
  for (auto* target : targets) keep(&bound.others, target);
  keep(&bound.others, depth_target);
  ID3D11BlendState* blend = nullptr;
  std::array<FLOAT, 4> blend_factor = {};
  UINT sample_mask = 0;
  context->OMGetBlendState(&blend, blend_factor.data(), &sample_mask);
  keep(&bound.others, blend);
  value(blend_factor);
  value(sample_mask);
  ID3D11DepthStencilState* depth_state = nullptr;
  UINT stencil_reference = 0;
  context->OMGetDepthStencilState(&depth_state, &stencil_reference);
  keep(&bound.others, depth_state);
  value(stencil_reference);
  ID3D11RasterizerState* rasterizer = nullptr;
  context->RSGetState(&rasterizer);
  keep(&bound.others, rasterizer);
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports = {};
  UINT viewport_count = static_cast<UINT>(viewports.size());
  context->RSGetViewports(&viewport_count, viewports.data());
  value(viewport_count);
  value(viewports);
  ID3D11PixelShader* pixel_shader = nullptr;
  context->PSGetShader(&pixel_shader, nullptr, nullptr);
  keep(&bound.others, pixel_shader);
  ID3D11VertexShader* vertex_shader = nullptr;
  context->VSGetShader(&vertex_shader, nullptr, nullptr);
  keep(&bound.others, vertex_shader);
  ID3D11ComputeShader* compute_shader = nullptr;
  context->CSGetShader(&compute_shader, nullptr, nullptr);
  keep(&bound.others, compute_shader);
  ID3D11InputLayout* layout = nullptr;
  context->IAGetInputLayout(&layout);
  keep(&bound.others, layout);
  D3D11_PRIMITIVE_TOPOLOGY topology = {};
  context->IAGetPrimitiveTopology(&topology);
  value(topology);
  return bound;
}

ComPtr<ID3D11ShaderResourceView> AtSlot(UINT slot) {
  ComPtr<ID3D11ShaderResourceView> view;
  context->PSGetShaderResources(slot, 1, &view);
  return view;
}

// What the picture is made with this frame.
struct Rows {
  bool wanted = true;  // GT-VBAO (the row on, no rays' AO in its place)
  bool temporal = false;
  bool denoise = false;
  float resolution = 0.f;  // 0 full, 2 half
  bool sky = false;
  bool reconstructing = false;  // DLSS Ray Reconstruction denoises: raw, white noise
};

struct Rays {
  ID3D11ShaderResourceView* ambient = nullptr;  // traced this frame
  std::array<UINT, 2> traced_size = {WIDTH, HEIGHT};
};
Rays rays;

void Present(const Rows& rows) {
  settings.ssao_mode = settings.ssao_strength = settings.ssao_radius = 1.f;
  settings.units_per_metre = 1.f;
  settings.ssao_thickness = 0.15f;
  settings.ssao_quality = settings.ssao_directions = 1.f;
  settings.ssao_temporal = rows.temporal ? 1.f : 0.f;
  settings.ssao_denoise = rows.denoise ? 1.f : 0.f;
  settings.ssao_resolution = rows.resolution;
#if defined(AO_GAME_ATTILA)
  settings.ssao_sky = rows.sky ? 1.f : 0.f;
#endif
  settings.ssao_scale = ao::ResolutionScale(rows.resolution);
  twattila::dlaa_bridge::bridge.reconstructing = rows.reconstructing;
  settings.ssao_frame = ao::Update(rows.wanted, rows.temporal, settings.ssao_scale, rows.denoise, rows.sky, rays.ambient != nullptr);
#if AO_AT_SUN_THERE
  twattila::ao_at_sun::Update(rows.wanted);
#endif
  auto& runtime = core::internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  ++runtime.frame;
  twattila::dlaa_bridge::bridge.rt_ambient.srv = rays.ambient;
  runtime.settings.ambient_occlusion = rays.ambient != nullptr;
  runtime.settings.ambient_alone = true;
  runtime.traced_frame = (rays.ambient != nullptr) ? runtime.frame : UINT64_MAX;
  runtime.traced_size = rays.traced_size;
  core::internal::active.store(rays.ambient != nullptr);
}

// The game's AO pass (its hooks; the draw is ours or `game_pixel_shader`'s 0.5).
void GamePass(const Scene& scene, std::array<UINT, 2> view, const void* skipped_callback = nullptr) {
  context->ClearState();
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(view[0]), .Height = static_cast<float>(view[1]), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(game_rasterizer.Get());
  context->OMSetRenderTargets(1, scene.ao.rtv.GetAddressOf(), nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, scene.depth_srv.GetAddressOf());
  context->PSSetSamplers(0, 1, point_clamp.GetAddressOf());
  const std::array<ID3D11Buffer*, 2> constants = {scene.camera.Get(), scene.ao_constants.Get()};
  context->PSSetConstantBuffers(0, 2, constants.data());
  Command(GAME_AO, QUAD, [] { context->Draw(QUAD.vertex_count, 0); }, skipped_callback);
  context->ClearState();
}

// The sun draw's bindings: the G-buffer (its depth at t3), `game_ao` at `slot`, its constants, targets and states.
void BindSun(const Scene& scene, std::array<UINT, 2> view, UINT slot, ID3D11ShaderResourceView* game_ao, const SunDraw& row) {
  context->ClearState();
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(view[0]), .Height = static_cast<float>(view[1]), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(game_rasterizer.Get());
  context->OMSetRenderTargets(1, scene.light.rtv.GetAddressOf(), scene.depth_dsv.Get());
  constexpr std::array<FLOAT, 4> FACTOR = {1.f, 1.f, 1.f, 1.f};
  context->OMSetBlendState(additive.Get(), FACTOR.data(), 0xFFFFFFFF);
  context->OMSetDepthStencilState(game_depth_state.Get(), 1);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  std::array<ID3D11ShaderResourceView*, 9> views;
  views.fill(scene.gbuffer.srv.Get());
  views[3] = scene.depth_srv.Get();
  views[slot] = game_ao;
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::array<ID3D11SamplerState*, 9> samplers;
  samplers.fill(linear_wrap.Get());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  std::array<ID3D11Buffer*, 7> constants;
  constants.fill(scene.lighting.Get());  // b1 too: the game's SSAO constants are not there with it off
  constants[row.camera_slot] = scene.camera.Get();
  constants[row.lighting_slot] = scene.lighting.Get();
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->CSSetShader(compute_ao.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 2, constants.data());
  context->CSSetSamplers(0, 1, linear_wrap.GetAddressOf());
}

size_t bindings_changed = 0;
size_t debug_messages = 0;

// Its messages since the last call, counted and the first ones printed. Not the one of the apply's sampler for the campaign's painted overlay
// (light_bounce.hpp OVERLAY_SAMPLER_SLOT), which a sun draw without one has not and does not sample: D3D11 calls it perfectly valid.
// `no_short_history`: nor the one of the resolve's target 1, which a march has not until a frame keeps a history (light_bounce.hpp
// HasShortHistory): that write is thrown away.
void TakeMessages(const char* where, bool no_short_history = false) {
  if (!messages) return;
  const UINT64 count = messages->GetNumStoredMessages();
  for (UINT64 index = 0; index < count; ++index) {
    SIZE_T bytes = 0;
    messages->GetMessage(index, nullptr, &bytes);
    std::vector<uint8_t> storage(bytes);
    auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
    messages->GetMessage(index, message, &bytes);
    if (message->Severity == D3D11_MESSAGE_SEVERITY_INFO || message->Severity == D3D11_MESSAGE_SEVERITY_MESSAGE) continue;
    if (message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_SAMPLER_NOT_SET && std::strstr(message->pDescription, "Sampler to be set at Slot 15,") != nullptr) continue;
    if (no_short_history && message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET && std::strstr(message->pDescription, "bound to slot 1,") != nullptr) continue;
    if (++debug_messages <= 5) std::printf("     debug layer at %s: %s\n", where, message->pDescription);
  }
  messages->ClearStoredMessages();
}

// A sun draw of `shader_hash` through its hooks; what it reads at `slot`.
ComPtr<ID3D11ShaderResourceView> SunRead(const Scene& scene, std::array<UINT, 2> view, uint32_t shader_hash, UINT slot, ID3D11ShaderResourceView* game_ao) {
  BindSun(scene, view, slot, game_ao, Row(shader_hash));
  Bindings before = Bound();
  ComPtr<ID3D11ShaderResourceView> read;
  Command(shader_hash, QUAD, [&] {
    read = AtSlot(slot);
    Bindings during = Bound();
    before.pixel_views[slot] = during.pixel_views[slot];
    bindings_changed += (before == during) ? 0 : 1;
    context->Draw(QUAD.vertex_count, 0);
  });
  return read;
}

// The part of `texels` (`size`) the view covers.
std::vector<uint16_t> ViewPart(const std::vector<uint16_t>& texels, std::array<UINT, 2> size, std::array<UINT, 2> view) {
  if (size == view) return texels;
  std::vector<uint16_t> part;
  if (size[0] < view[0] || size[1] < view[1]) return part;
  part.reserve(size_t{view[0]} * view[1]);
  for (UINT row = 0; row < view[1]; ++row) {
    const auto first = texels.begin() + static_cast<ptrdiff_t>(size_t{row} * size[0]);
    part.insert(part.end(), first, first + view[0]);
  }
  return part;
}

// GT-VBAO's history, noise and objects as in a new battle.
void Restart() {
  ao::OnDestroyDevice(&game_device);
  {
    const std::unique_lock lock(ao::internal::runtime.mutex);
    ao::internal::runtime.frame = 6000;
    ao::internal::runtime.drawn_frame = UINT64_MAX;
    ao::internal::runtime.sky_frame = 0;
    // The numbers come again here, in the game never: nothing of the last battle's frames may pass for this one's.
    ao::internal::runtime.ours_frame = UINT64_MAX;
    ao::internal::runtime.left_out_frame = UINT64_MAX;
#if defined(RENODX_TW_TRACED_GI_FORM)
    ao::internal::runtime.white_frame = UINT64_MAX;
    ao::internal::runtime.open_frame = UINT64_MAX;
#endif
  }
#if AO_AT_SUN_THERE
  twattila::ao_at_sun::OnDestroyDevice(&game_device);
#endif
}

struct Picture {
  std::vector<uint16_t> texels;  // the view's part, R16F
  std::array<UINT, 2> size = {};
  bool half_float = false;
  bool game_view = false;  // the slot kept what the game bound there
};

// One frame: with the game's AO pass (its target's view part), or without it (what the sun draw reads).
Picture Frame(const Scene& scene, std::array<UINT, 2> view, const Rows& rows, bool with_pass, ID3D11ShaderResourceView* game_ao) {
  Present(rows);
  Picture picture;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  ComPtr<ID3D11ShaderResourceView> read;
  if (with_pass) {
    GamePass(scene, view);
    const auto at_sun = SunRead(scene, view, SUN, SUN_AO_SLOT, scene.blurred.srv.Get());
    picture.game_view = at_sun == scene.blurred.srv;
    read = scene.ao.srv;
  } else {
    read = SunRead(scene, view, SUN, SUN_AO_SLOT, game_ao);
    picture.game_view = read.Get() == game_ao;
    if (picture.game_view) return picture;
  }
  const auto texels = Read<uint16_t>(read.Get(), &picture.size, &format);
  picture.half_float = format == DXGI_FORMAT_R16_FLOAT;
  picture.texels = ViewPart(texels, picture.size, view);
  return picture;
}

size_t Differing(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
  if (a.size() != b.size() || a.empty()) return std::max({a.size(), b.size(), size_t{1}});
  size_t differing = 0;
  for (size_t index = 0; index < a.size(); ++index) differing += (a[index] != b[index]) ? 1 : 0;
  return differing;
}

double BelowOne(const std::vector<uint16_t>& texels) {
  constexpr uint16_t ONE = 0x3C00;
  return texels.empty() ? 0. : static_cast<double>(std::ranges::count_if(texels, [](uint16_t texel) { return texel < ONE; })) / static_cast<double>(texels.size());
}

// T1, T2, T7, T8: `frames` frames without the game's pass against the same with it.
void SamePicture(const char* test, const Scene& scene, std::array<UINT, 2> view, const Rows& rows, const char* what, ID3D11ShaderResourceView* game_ao, UINT frames = 3) {
  Restart();
  std::vector<Picture> with_pass;
  for (UINT frame = 0; frame < frames; ++frame) with_pass.push_back(Frame(scene, view, rows, true, nullptr));
  Restart();
  size_t differing = 0;
  Picture last;
  bool whole_view = true;
  for (UINT frame = 0; frame < frames; ++frame) {
    last = Frame(scene, view, rows, false, game_ao);
    differing += Differing(last.texels, with_pass[frame].texels);
    whole_view = whole_view && last.half_float && last.size == view;
  }
  const double dark = BelowOne(with_pass.back().texels);
  Check(differing == 0 && whole_view && dark >= 0.1, "%s %s: %zu texels off the game's pass's in %u frames (bar 0), %u x %u for a %u x %u view, %.1f %% of it below 1 (CONTROL, bar 10)%s", test, what,
        differing, frames, last.size[0], last.size[1], view[0], view[1], dark * 100., last.game_view ? ": the game's view stayed at the slot" : "");
}

void TestVbao(const Recorded& recorded) {
  const Scene scene = MakeScene(recorded, {WIDTH, HEIGHT});
  constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
  ID3D11ShaderResourceView* const white = scene.white.srv.Get();
  const std::string name = recorded.name + ", ";
  SamePicture("T1", scene, WHOLE, {}, (name + "plain, a white 1 x 1 at t4").c_str(), white);
  SamePicture("T1", scene, WHOLE, {.temporal = true, .denoise = true}, (name + "Temporal Smoothing and the Denoiser").c_str(), white);
  SamePicture("T1", scene, WHOLE, {.temporal = true, .denoise = true, .resolution = 2.f}, (name + "half resolution").c_str(), white);
#if defined(AO_GAME_ATTILA)
  SamePicture("T1", scene, WHOLE, {.temporal = true, .denoise = true, .sky = true}, (name + "Sky Light Through Openings").c_str(), white);
#endif
  SamePicture("T1", scene, WHOLE, {.temporal = true, .denoise = true, .reconstructing = true}, (name + "under Ray Reconstruction").c_str(), white);
  SamePicture("T2", scene, WHOLE, {}, (name + "nothing bound at t4").c_str(), nullptr);
  // A second sun draw of the frame, another build at another slot: the same texture, no second pass.
  {
    Restart();
    Present({});
    const auto first = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, white);
    const auto second = SunRead(scene, WHOLE, SKIN_SUN, SKIN_AO_SLOT, white);
    Check(first && first.Get() != white && first == second, "T2 %sa second sun draw (%08X, t%u) of the frame reads the first's texture", name.c_str(), SKIN_SUN, SKIN_AO_SLOT);
  }
  const Scene scaled = MakeScene(recorded, VIEW);
  history::render_width = VIEW[0];
  history::render_height = VIEW[1];
  SamePicture("T7", scaled, VIEW, {}, (name + "67 % render scale, plain").c_str(), scaled.white.srv.Get());
  SamePicture("T7", scaled, VIEW, {.temporal = true, .denoise = true, .resolution = 2.f}, (name + "67 %, half resolution, both filters").c_str(), scaled.white.srv.Get());
  history::render_width = 0;
  history::render_height = 0;
}

// T3: what a sun draw reads with the rays' AO traced this frame.
void TestRays(const Recorded& recorded) {
  auto& runtime = core::internal::runtime;
  {
    const std::unique_lock lock(runtime.mutex);
    core::internal::PrepareDevice(device.Get());
  }
  Require(static_cast<bool>(runtime.objects.combine_shader), "rt_scene's device objects");
  twattila::dlaa_bridge::bridge.width = WIDTH;
  twattila::dlaa_bridge::bridge.height = HEIGHT;
  twattila::dlaa_bridge::bridge.input_width = WIDTH;
  twattila::dlaa_bridge::bridge.input_height = HEIGHT;
  std::vector<uint16_t> pattern(size_t{WIDTH} * HEIGHT);
  for (size_t index = 0; index < pattern.size(); ++index) pattern[index] = static_cast<uint16_t>(0x3000u + ((index * 2654435761u) >> 20) % 0x0C00u);  // 0.125 to 1
  const Texture traced = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, pattern.data(), 2);
  for (const bool scaled : {false, true}) {
    const std::array<UINT, 2> view = scaled ? VIEW : std::array<UINT, 2>{WIDTH, HEIGHT};
    const Scene scene = MakeScene(recorded, view);
    history::render_width = scaled ? view[0] : 0;
    history::render_height = scaled ? view[1] : 0;
    rays = {.ambient = traced.srv.Get(), .traced_size = view};
    for (const bool bound : {true, false}) {
      ID3D11ShaderResourceView* const game_ao = bound ? scene.white.srv.Get() : nullptr;
      Present({.wanted = false});
      const auto read = SunRead(scene, view, SUN, SUN_AO_SLOT, game_ao);
      const auto again = SunRead(scene, view, SKIN_SUN, SKIN_AO_SLOT, game_ao);
      std::array<UINT, 2> size = {};
      size_t wrong = size_t{view[0]} * view[1];
      if (read && read.Get() != game_ao) {
        const auto texels = Read<std::array<uint16_t, 4>>(read.Get(), &size);
        if (size == view) {
          wrong = 0;
          for (size_t y = 0; y < view[1]; ++y) {
            for (size_t x = 0; x < view[0]; ++x) wrong += (texels[y * view[0] + x][0] != pattern[y * WIDTH + x]) ? 1 : 0;
          }
        }
      }
      Check(wrong == 0 && read == again, "T3 the rays' AO at %s, %s at the slot: %zu of %zu pixels not the rays' (bar 0), %u x %u for a %u x %u view, the second sun draw's the same: %d",
            scaled ? "67 %" : "100 %", bound ? "a white 1 x 1" : "nothing", wrong, size_t{view[0]} * view[1], size[0], size[1], view[0], view[1], read == again ? 1 : 0);
#if AO_AT_SUN_THERE
      if (scaled && bound) {
        core::internal::host.sun_ao_whole_view = false;
        Present({.wanted = false});
        const auto corner = SunRead(scene, view, SUN, SUN_AO_SLOT, game_ao);
        Read<std::array<uint16_t, 4>>(corner.Get(), &size);
        Check(size != view, "T3 CONTROL without Host::sun_ao_whole_view: %u x %u for a %u x %u view", size[0], size[1], view[0], view[1]);
        core::internal::host.sun_ao_whole_view = true;
      }
#endif
    }
    // T10 with the rays' AO.
    if (!tables.readers.empty()) {
      Present({.wanted = false});
      const auto sun_read = SunRead(scene, view, SUN, SUN_AO_SLOT, scene.white.srv.Get());
      BindSun(scene, view, READER_AO_SLOT, scene.white.srv.Get(), Row(SUN));
      ComPtr<ID3D11ShaderResourceView> during;
      Command(READER, QUAD, [&] { during = AtSlot(READER_AO_SLOT); });
      Check(during == sun_read && during != scene.white.srv && AtSlot(READER_AO_SLOT) == scene.white.srv, "T10 the environment pass (47D75349, t7) at %s reads the rays' AO, the game's view back after it",
            scaled ? "67 %" : "100 %");
      ComPtr<ID3D11ShaderResourceView> second_view;
      Require(SUCCEEDED(device->CreateShaderResourceView(scene.white.texture.Get(), nullptr, &second_view)), "a second view of the white texture");
      const auto rays_reader = [&](ID3D11ShaderResourceView* at_slot) {
        BindSun(scene, view, READER_AO_SLOT, at_slot, Row(SUN));
        Command(READER, QUAD, [&] { during = AtSlot(READER_AO_SLOT); });
        return during;
      };
      Check(rays_reader(second_view.Get()) == sun_read && AtSlot(READER_AO_SLOT) == second_view && rays_reader(scene.blurred.srv.Get()) == scene.blurred.srv,
            "T10 the rays' AO at %s: another view of the same texture at the slot reads it, another texture stays", scaled ? "67 %" : "100 %");
    }
    // T4: the rays' AO in the game's pass's target already (ambient_frame).
    if (!scaled) {
      Present({.wanted = false});
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.ambient_frame = runtime.frame;
      }
      Check(SunRead(scene, view, SUN, SUN_AO_SLOT, scene.blurred.srv.Get()) == scene.blurred.srv, "T4 the rays' AO in the game's AO pass this frame: the sun draw keeps the game's view");
    }
  }
  rays = {};
  history::render_width = 0;
  history::render_height = 0;
  Present({.wanted = false});
}

// T14, after TestRays (rt_scene's device objects).
void TestTorches(const Recorded& recorded) {
  const std::vector<uint16_t> half(size_t{WIDTH} * HEIGHT, 0x3800);  // the rays' AO, 0.5
  const Texture traced = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, half.data(), 2);
  size_t set_ups = 0;
  size_t sun_draws_ours = 0;
  size_t open_torches = 0;
  for (const bool scaled : {false, true}) {
    const std::array<UINT, 2> view = scaled ? VIEW : std::array<UINT, 2>{WIDTH, HEIGHT};
    const Scene scene = MakeScene(recorded, view);
    history::render_width = scaled ? view[0] : 0;
    history::render_height = scaled ? view[1] : 0;
    for (const bool by_rays : {false, true}) {
      rays = {.ambient = by_rays ? traced.srv.Get() : nullptr, .traced_size = view};
      for (ID3D11ShaderResourceView* const game_ao : {scene.white.srv.Get(), static_cast<ID3D11ShaderResourceView*>(nullptr)}) {
        Restart();
        Present({.wanted = !by_rays});
        ++set_ups;
        sun_draws_ours += (SunRead(scene, view, SUN, SUN_AO_SLOT, game_ao).Get() != game_ao) ? 1 : 0;
        size_t open = 0;
        for (const uint32_t shader_hash : TORCHES) {
          Command(shader_hash, QUAD, [&] { open += (AtSlot(SUN_AO_SLOT).Get() == game_ao) ? 1 : 0; });
        }
        open_torches += open;
        if (open != TORCHES.size()) {
          std::printf("     %s, %s, %s at the slot: %zu of %zu torch draws have an AO of ours\n", by_rays ? "the rays' AO" : "GT-VBAO", scaled ? "67 %" : "100 %",
                      game_ao != nullptr ? "a white 1 x 1" : "nothing", TORCHES.size() - open, TORCHES.size());
        }
      }
    }
  }
  Check(open_torches == set_ups * TORCHES.size() && sun_draws_ours == set_ups,
        "T14 torch and fire light with the in-game SSAO off: %zu of %zu draws have the game's view at t4 (bar all); CONTROL %zu of %zu sun draws before them read ours", open_torches,
        set_ups * TORCHES.size(), sun_draws_ours, set_ups);
  rays = {};
  history::render_width = 0;
  history::render_height = 0;
  Present({.wanted = false});
}

#if defined(AO_GAME_ATTILA) && defined(RENODX_TW_TRACED_GI_FORM)
// T17, after TestTorches: the torches have their hook from here on.
void TestTraceLeft(const Recorded& recorded) {
  constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
  constexpr uint16_t HALF = 0x3800;  // the rays' AO, 0.5
  const std::vector<uint16_t> half(size_t{WIDTH} * HEIGHT, HALF);
  const Texture traced = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, half.data(), 2);
  const Scene scene = MakeScene(recorded, WHOLE);
  ID3D11ShaderResourceView* const game = scene.blurred.srv.Get();
  auto& runtime = core::internal::runtime;
  rays = {.ambient = traced.srv.Get()};
  Restart();
  Present({.wanted = false});
  GamePass(scene, WHOLE);
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.trace_left_frame = runtime.frame;
  }
  const auto at_sun = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, game);
  const bool back = AtSlot(SUN_AO_SLOT).Get() == game;
  std::array<UINT, 2> size = {};
  size_t wrong = size_t{WIDTH} * HEIGHT;
  if (at_sun && at_sun.Get() != game) {
    wrong = static_cast<size_t>(std::ranges::count_if(Read<std::array<uint16_t, 4>>(at_sun.Get(), &size), [](const auto& texel) { return texel[0] != HALF; }));
  }
  Check(wrong == 0 && size == WHOLE && back, "T17 the trace left to the sun draw: %zu pixels it reads not the rays' AO (bar 0), %u x %u, the pass's picture at the slot after it: %d", wrong, size[0],
        size[1], back ? 1 : 0);
  BindSun(scene, WHOLE, READER_AO_SLOT, game, Row(SUN));
  ComPtr<ID3D11ShaderResourceView> during;
  Command(READER, QUAD, [&] { during = AtSlot(READER_AO_SLOT); });
  Check(at_sun.Get() != game && during == at_sun && AtSlot(READER_AO_SLOT).Get() == game, "T17 the environment pass (t7) reads what the sun draw read, the game's view back after it");
  action::Register(core::OnTorchAmbientDraw, {.shader_hash = TORCHES[0], .command_types = action::COMMAND_TYPE_DIRECT_DRAW});
  const bool indirect_alone = runtime.settings.ambient_indirect_alone;
  for (const bool game_look : {true, false}) {
    runtime.settings.ambient_indirect_alone = !game_look;
    BindSun(scene, WHOLE, SUN_AO_SLOT, game, Row(SUN));
    Command(TORCHES[0], QUAD, [&] { during = AtSlot(SUN_AO_SLOT); });
    const bool ones = during && during.Get() != game && during != at_sun && Read<float>(during.Get(), &size) == std::vector<float>{1.f};
    Check((game_look ? (at_sun.Get() != game && during == at_sun) : ones) && AtSlot(SUN_AO_SLOT).Get() == game, "T17 a torch under %s reads %s, the game's view back after it",
          game_look ? "the Game's Look" : "NVIDIA's", game_look ? "what the sun draw read" : "ones");
  }
  runtime.settings.ambient_indirect_alone = indirect_alone;
  rays = {};
  Present({.wanted = false});
}
#endif

#if defined(AO_GAME_ATTILA)
// T10 at half the view's size, after TestRays (rt_scene's device objects).
void TestHalfSizeReader(const Recorded& recorded) {
  const std::vector<uint16_t> half(size_t{WIDTH} * HEIGHT, 0x3800);  // the rays' AO, 0.5
  const Texture traced = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, half.data(), 2);
  const Scene scene = MakeScene(recorded, VIEW);
  ID3D11ShaderResourceView* const white = scene.white.srv.Get();
  history::render_width = VIEW[0];
  history::render_height = VIEW[1];
  for (const bool by_rays : {false, true}) {
    rays = {.ambient = by_rays ? traced.srv.Get() : nullptr, .traced_size = VIEW};
    Restart();
    Present({.wanted = !by_rays});
    const auto sun_read = SunRead(scene, VIEW, SUN, SUN_AO_SLOT, white);
    const auto reader = [&](std::array<UINT, 2> size) {
      BindSun(scene, size, READER_AO_SLOT, white, Row(SUN));
      ComPtr<ID3D11ShaderResourceView> during;
      Command(READER, QUAD, [&] { during = AtSlot(READER_AO_SLOT); });
      return during;
    };
    const char* const name = by_rays ? "the rays' AO" : "GT-VBAO";
    const auto during = reader({VIEW[0] / 2, VIEW[1] / 2});
    Check(during == sun_read && during.Get() != white && AtSlot(READER_AO_SLOT).Get() == white,
          "T10 the environment pass at half size, 67 %%, reads %s, the game's view back after it", name);
    Check(reader({640, 360}).Get() == white, "T10 CONTROL a 640 x 360 view beside it, %s: untouched", name);
  }
  rays = {};
  history::render_width = 0;
  history::render_height = 0;
  Present({.wanted = false});
}
#endif

void TestRules(const Recorded& recorded) {
  constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
  const Scene scene = MakeScene(recorded, WHOLE);
  ID3D11ShaderResourceView* const white = scene.white.srv.Get();
  // T4.
  Restart();
  const Picture with_pass = Frame(scene, WHOLE, {}, true, nullptr);
  Check(with_pass.game_view && !with_pass.texels.empty() && BelowOne(with_pass.texels) >= 0.1, "T4 the game's AO pass ran (ours in its target): the sun draw keeps the game's view");
  {
    history::render_width = WIDTH;
    history::render_height = HEIGHT;
    Present({});
    GamePass(scene, {WIDTH / 2, HEIGHT / 2});
    const bool kept = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, scene.blurred.srv.Get()) == scene.blurred.srv;
    history::render_width = 0;
    history::render_height = 0;
    Check(kept, "T4 the game's AO pass ran at half size: the sun draw keeps the game's view");
  }
#if AO_AT_SUN_THERE
  {
    Present({});
    GamePass(scene, WHOLE, &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(twattila::ao_at_sun::internal::OnGamePass)>>);
    const auto read = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, scene.blurred.srv.Get());
    Check(read != scene.blurred.srv, "T4 CONTROL with the pass's hook left out the slot is taken");
  }
  // T5.
  {
    constexpr std::array<bool, 8> PASS_THERE = {true, true, false, false, true, false, false, true};
    constexpr Rows ROWS = {.temporal = true, .denoise = true};
    Restart();
    std::vector<Picture> always;
    for (size_t frame = 0; frame < PASS_THERE.size(); ++frame) always.push_back(Frame(scene, WHOLE, ROWS, true, nullptr));
    Restart();
    size_t differing = 0;
    size_t kept_by_game = 0;
    size_t memory_kept = 0;
    for (size_t frame = 0; frame < PASS_THERE.size(); ++frame) {
      const Picture picture = Frame(scene, WHOLE, ROWS, PASS_THERE[frame], white);
      differing += Differing(picture.texels, always[frame].texels);
      kept_by_game += (picture.game_view == PASS_THERE[frame]) ? 1 : 0;
      if (PASS_THERE[frame]) {
        twattila::ao_at_sun::Update(true);  // the present after it
        memory_kept += twattila::ao_at_sun::internal::runtime.objects.texture ? 1 : 0;
      }
    }
    Check(differing == 0 && kept_by_game == PASS_THERE.size() && memory_kept == 0,
          "T5 the in-game SSAO switched during a battle: %zu texels off the frames with the pass (bar 0), the slot the game's exactly there: %zu of 8, the texture kept after a pass: %zu (bar 0)",
          differing, kept_by_game, memory_kept);
  }
#endif
  // T6.
  const auto untouched = [&](const char* what, const std::function<void()>& change, const Rows& rows = {}) {
    Restart();
    Present(rows);
    BindSun(scene, WHOLE, SUN_AO_SLOT, white, Row(SUN));
    change();
    ComPtr<ID3D11ShaderResourceView> read;
    Command(SUN, QUAD, [&] { read = AtSlot(SUN_AO_SLOT); });
    Check(read.Get() == white, "T6 %s: the slot keeps the game's view", what);
  };
  untouched("a multisampled depth", [&] {
    const Texture multisampled = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, nullptr, 0, 4);
    context->PSSetShaderResources(3, 1, multisampled.srv.GetAddressOf());
  });
  untouched("another view's viewport", [&] {
    const D3D11_VIEWPORT portrait = {.Width = 640.f, .Height = 360.f, .MaxDepth = 1.f};
    context->RSSetViewports(1, &portrait);
  });
  untouched("a view beside the corner", [&] {
    const D3D11_VIEWPORT beside = {.TopLeftX = 64.f, .Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &beside);
  });
  untouched("after the tone mapper", [&] { history::tonemapped = true; });
  history::tonemapped = false;
  {
    auto& anti_aliasing = twattila::anti_aliasing::internal::runtime;
    anti_aliasing.display_width = WIDTH;
    anti_aliasing.display_height = HEIGHT;
    anti_aliasing.settings.method = twattila::anti_aliasing::Method::OFF;
    const Texture picture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    untouched("after the tone mapper's own hook, Anti-Aliasing off", [&] {
      context->OMSetRenderTargets(1, picture.rtv.GetAddressOf(), nullptr);
      twattila::anti_aliasing::OnTonemapDrawn(&cmd_list);
      BindSun(scene, WHOLE, SUN_AO_SLOT, white, Row(SUN));
    });
    history::tonemapped = false;
  }
  {
    constexpr std::array<UINT, 2> SMALL = {640, 360};
    const Scene portrait = MakeScene(recorded, SMALL, SMALL[0], SMALL[1]);
    twattila::anti_aliasing::internal::display_size.store((uint64_t{WIDTH} << 32) | HEIGHT);
    for (const bool before : {true, false}) {
      Restart();
      Present({});
      ComPtr<ID3D11ShaderResourceView> portrait_view;
      if (before) portrait_view = SunRead(portrait, SMALL, SUN, SUN_AO_SLOT, white);
      const auto main_view = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, white);
      if (!before) portrait_view = SunRead(portrait, SMALL, SUN, SUN_AO_SLOT, white);
      std::array<UINT, 2> size = {};
      if (main_view.Get() != white) Read<uint16_t>(main_view.Get(), &size);
      Check(portrait_view.Get() == white && size == WHOLE, "T6 a small view with its own G-buffer %s the main one: it keeps the game's view: %d, the main one reads ours, %u x %u (bar 3840 x 2160)",
            before ? "before" : "after", portrait_view.Get() == white ? 1 : 0, size[0], size[1]);
    }
  }
  untouched("no depth bound", [&] {
    ID3D11ShaderResourceView* const none = nullptr;
    context->PSSetShaderResources(3, 1, &none);
  });
  untouched("GT-VBAO not wanted", [] {}, {.wanted = false});
  // T10 with GT-VBAO.
  if (!tables.readers.empty()) {
    Restart();
    Present({});
    const auto sun_read = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, white);
    const auto reader = [&](ID3D11ShaderResourceView* at_slot, bool portrait) {
      BindSun(scene, WHOLE, READER_AO_SLOT, at_slot, Row(SUN));
      if (portrait) history::tonemapped = true;
      ComPtr<ID3D11ShaderResourceView> during;
      Command(READER, QUAD, [&] { during = AtSlot(READER_AO_SLOT); });
      history::tonemapped = false;
      return during;
    };
    white->AddRef();
    const ULONG references = white->Release();
    const auto during = reader(white, false);
    const bool back = AtSlot(READER_AO_SLOT).Get() == white;
    context->ClearState();
    white->AddRef();
    const ULONG after = white->Release();
    Check(during == sun_read && during.Get() != white && back && references == after, "T10 the environment pass reads GT-VBAO, the game's view back after it, %lu references as before (%lu)", after,
          references);
    Check(reader(white, true).Get() == white && reader(scene.blurred.srv.Get(), false) == scene.blurred.srv, "T10 another view's draw, another texture at the slot: untouched");
    ComPtr<ID3D11ShaderResourceView> second_view;
    Require(SUCCEEDED(device->CreateShaderResourceView(scene.white.texture.Get(), nullptr, &second_view)), "a second view of the white texture");
    Check(reader(second_view.Get(), false) == sun_read && AtSlot(READER_AO_SLOT) == second_view, "T10 another view of the same texture at the slot: GT-VBAO, that view back after it");
  }
}

// T8: another display size, the device lost, another device.
void TestDevices(const Recorded& recorded) {
  constexpr std::array<UINT, 2> SMALL = {2560, 1440};
  {
    const Scene scene = MakeScene(recorded, {WIDTH, HEIGHT});
    SamePicture("T8", scene, {WIDTH, HEIGHT}, {}, "before the resize", scene.white.srv.Get(), 1);
  }
  {
    // No Restart between: the frame before was at the other size.
    const Scene small_scene = MakeScene(recorded, SMALL, SMALL[0], SMALL[1]);
    Present({});
    const auto read = SunRead(small_scene, SMALL, SUN, SUN_AO_SLOT, small_scene.white.srv.Get());
    std::array<UINT, 2> size = {};
    Read<uint16_t>(read.Get(), &size);
    Check(size == SMALL, "T8 the display at 2560 x 1440 in the next frame: %u x %u", size[0], size[1]);
    SamePicture("T8", small_scene, SMALL, {.temporal = true, .denoise = true}, "2560 x 1440", small_scene.white.srv.Get());
  }
#if AO_AT_SUN_THERE
  twattila::ao_at_sun::OnDestroyDevice(&game_device);
  ao::OnDestroyDevice(&game_device);
  core::OnDestroyDevice(&game_device);
  Check(!twattila::ao_at_sun::internal::runtime.objects.device && !twattila::ao_at_sun::internal::runtime.game_view, "T8 the device lost: nothing of ours held on it");
#endif
  TakeMessages("the first device's end");
  MakeDevice();
  const Scene scene = MakeScene(recorded, {WIDTH, HEIGHT});
  SamePicture("T8", scene, {WIDTH, HEIGHT}, {}, "another device", scene.white.srv.Get(), 1);
}

// T11: a compute pass's game. `row`: camera b1, the depth at t2.
bool DispatchAo(reshade::api::command_list* /*list*/) {
  ComPtr<ID3D11ComputeShader> game_shader;
  context->CSGetShader(&game_shader, nullptr, nullptr);
  context->CSSetShader(compute_ao.Get(), nullptr, 0);
  context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  context->CSSetShader(game_shader.Get(), nullptr, 0);
  return true;
}

void TestCompute(const Recorded& recorded) {
#if AO_AT_SUN_THERE
  static constexpr std::array<uint32_t, 1> PASSES = {COMPUTE_AO};
  twattila::ao_at_sun::Uninstall();
  twattila::ao_at_sun::Install({.game_passes = PASSES, .dispatch = DispatchAo, .depth_slot = 2, .camera_slot = 1, .format = DXGI_FORMAT_R8_UNORM}, tables.sun_draws);
  constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
  const Scene scene = MakeScene(recorded, WHOLE);
  // The same dispatch bound by hand.
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> by_hand;
  ComPtr<ID3D11UnorderedAccessView> output;
  ComPtr<ID3D11ShaderResourceView> by_hand_view;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &by_hand)) && SUCCEEDED(device->CreateUnorderedAccessView(by_hand.Get(), nullptr, &output))
              && SUCCEEDED(device->CreateShaderResourceView(by_hand.Get(), nullptr, &by_hand_view)),
          "the compute pass's output");
  context->ClearState();
  context->CSSetUnorderedAccessViews(0, 1, output.GetAddressOf(), nullptr);
  context->CSSetShaderResources(2, 1, scene.depth_srv.GetAddressOf());
  context->CSSetConstantBuffers(1, 1, scene.camera.GetAddressOf());
  DispatchAo(&cmd_list);
  context->ClearState();
  Present({});
  const auto read = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, scene.white.srv.Get());
  std::array<UINT, 2> size = {};
  std::array<UINT, 2> hand_size = {};
  const auto ours = Read<uint8_t>(read.Get(), &size);
  const auto expected = Read<uint8_t>(by_hand_view.Get(), &hand_size);
  const size_t values = std::ranges::count_if(expected, [&](uint8_t texel) { return texel != expected[0]; });
  Check(ours == expected && size == hand_size && values > expected.size() / 10, "T11 a compute pass at the sun draw: its output at the slot (%u x %u), as bound by hand; %zu texels of it apart from the first",
        size[0], size[1], values);
  Present({});
  Command(COMPUTE_AO, action::DispatchArguments{.group_count_x = 480, .group_count_y = 270, .group_count_z = 1}, [] {});
  Check(SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, scene.blurred.srv.Get()) == scene.blurred.srv, "T11 the game's compute pass ran: the slot keeps the game's view");
#endif
}

// T12.
void TestCutOuts() {
  auto& runtime = core::internal::runtime;
  core::internal::active.store(true);
  const auto noted = [&](uint32_t shader_hash) {
    const Texture diffuse = MakeTexture(4, 4, DXGI_FORMAT_R8G8B8A8_UNORM);
    context->ClearState();
    context->PSSetShaderResources(0, 1, diffuse.srv.GetAddressOf());
    Command(shader_hash, action::DrawIndexedArguments{.index_count = 36, .instance_count = 1}, [] {});
    const std::unique_lock lock(runtime.mutex);
    return core::internal::CutOutTexture(diffuse.texture.Get());
  };
  const auto count = static_cast<size_t>(std::ranges::count_if(tables.cut_outs, noted));
  Check(count == CUT_OUT_COUNT && tables.cut_outs.size() == CUT_OUT_COUNT, "T12 without a shadow pass: %zu of %zu clipping G-buffer pixel shaders note their diffuse map (bar 93 of 93)", count,
        tables.cut_outs.size());
  Check(noted(SHADOW_CUT_OUT) && !noted(0x5EED0004), "T12 the shadow pass's own notes it, CONTROL a shader of neither list does not");
  core::internal::active.store(false);
  context->ClearState();
}

// T13.
struct GameBytes {
  std::vector<uint8_t> code;
  ComPtr<ID3D11ShaderReflection> reflection;
};

GameBytes LoadBytes(std::span<const char* const> folders, uint32_t shader_hash) {
  GameBytes loaded;
  for (const char* folder : folders) {
    for (const char* model : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
      if (!loaded.code.empty()) break;
      char name[40];
      std::snprintf(name, sizeof(name), "\\0x%08X.%s.cso", shader_hash, model);
      loaded.code = ReadFile(std::string(folder) + name);
    }
  }
  if (!loaded.code.empty()) D3DReflect(loaded.code.data(), loaded.code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(loaded.reflection.GetAddressOf()));
  return loaded;
}

std::optional<D3D11_SHADER_INPUT_BIND_DESC> TextureOf(const GameBytes& shader, std::string_view name) {
  if (!shader.reflection) return std::nullopt;
  D3D11_SHADER_DESC desc = {};
  shader.reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    shader.reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Type == D3D_SIT_TEXTURE && std::string_view(bind.Name) == name) return bind;
  }
  return std::nullopt;
}

// Samples s_diffuse_map at t0 and discards.
bool ClipsDiffuse(const GameBytes& bytes) {
  const auto diffuse = TextureOf(bytes, "s_diffuse_map");
  ComPtr<ID3DBlob> text;
  if (!diffuse.has_value() || diffuse->BindPoint != 0 || FAILED(D3DDisassemble(bytes.code.data(), bytes.code.size(), 0, nullptr, &text))) return false;
  return std::string_view(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize()).find("discard_") != std::string_view::npos;
}

void TestBytes(std::span<const char* const> folders) {
  size_t missing = 0;
  size_t wrong = 0;
  size_t with_ao = 0;
  size_t wrong_sky = 0;
  size_t with_sky = 0;
  for (const SunDraw& row : tables.sun_draws) {
    const GameBytes bytes = LoadBytes(folders, row.shader_hash);
    if (!bytes.reflection) {
      ++missing;
      std::printf("     no bytes of %08X in the dump\n", row.shader_hash);
      continue;
    }
    const auto ssao = TextureOf(bytes, "s_ssao");
    const auto depth = TextureOf(bytes, "gbuffer_channel_4_sampler");
    const bool single = depth.has_value() && depth->Dimension != D3D_SRV_DIMENSION_TEXTURE2DMS;
    const UINT expected = (ssao.has_value() && single) ? ssao->BindPoint : UINT_MAX;
    with_ao += (expected != UINT_MAX) ? 1 : 0;
    if (row.ao_slot != expected) {
      ++wrong;
      if (wrong <= 3) std::printf("     %08X: the row's AO slot %d, its bytes' %d\n", row.shader_hash, static_cast<int>(row.ao_slot), static_cast<int>(expected));
    }
    const auto sky = TextureOf(bytes, "s_environment");
    const UINT sky_expected = (sky.has_value() && expected != UINT_MAX) ? sky->BindPoint : UINT_MAX;  // the mirror's view reads no s_ssao
    with_sky += (sky_expected != UINT_MAX) ? 1 : 0;
    if (row.sky_slot != sky_expected) {
      ++wrong_sky;
      if (wrong_sky <= 3) std::printf("     %08X: the row's sky slot %d, its bytes' %d\n", row.shader_hash, static_cast<int>(row.sky_slot), static_cast<int>(sky_expected));
    }
  }
  Check(wrong_sky == 0 && with_sky == 12, "T13 the sky's cube: %zu rows' slot is not their bytes' (bar 0), %zu builds read it in the main view (bar 12)", wrong_sky, with_sky);
  Check(tables.sun_draws.size() == 50 && missing == 0 && wrong == 0 && with_ao == 24, "T13 %zu sun builds: %zu rows' AO slot is not their bytes' (bar 0), %zu builds read an AO in a single-sampled view (bar 24)",
        tables.sun_draws.size(), wrong, with_ao);
  size_t readers_right = 0;
  for (const auto& reader : tables.readers) {
    const auto ssao = TextureOf(LoadBytes(folders, reader.shader_hash), "s_ssao");
    readers_right += (ssao.has_value() && ssao->BindPoint == reader.ao_slot) ? 1 : 0;
  }
  Check(tables.readers.size() == 6 && readers_right == 6, "T13 %zu of %zu listed readers sample s_ssao at their slot (bar 6 of 6)", readers_right, tables.readers.size());
  // The other way round: every single-sampled reader in the dump (blood.pack's folder has two of the packs' again).
  std::vector<uint32_t> single_readers;
  size_t open_on_purpose = 0;
  for (const char* folder : folders) {
    for (const auto& file : std::filesystem::directory_iterator(folder)) {
      const std::string name = file.path().filename().string();
      if (name.find(".ps_") == std::string::npos) continue;
      const uint32_t shader_hash = static_cast<uint32_t>(std::stoul(name.substr(2, 8), nullptr, 16));
      const GameBytes bytes = LoadBytes(std::span(&folder, 1), shader_hash);
      // The multisampled builds' G-buffer has other names (gbuffer_channel_4_texture_ms).
      if (!TextureOf(bytes, "s_ssao").has_value() || !TextureOf(bytes, "gbuffer_channel_4_sampler").has_value()
          || std::ranges::find(single_readers, shader_hash) != single_readers.end()) {
        continue;
      }
      single_readers.push_back(shader_hash);
      const bool listed = std::ranges::any_of(tables.sun_draws, [&](const SunDraw& row) { return row.shader_hash == shader_hash && row.ao_slot != UINT_MAX; })
                          || std::ranges::find(tables.readers, shader_hash, &twattila::ao_readers::AoReader::shader_hash) != tables.readers.end();
      const bool torch = std::ranges::find(TORCHES, shader_hash) != TORCHES.end();
      open_on_purpose += (torch && !listed) ? 1 : 0;
      if (torch == listed) {
        std::printf("     %08X reads s_ssao: %s\n", shader_hash, torch ? "a torch, listed" : "in no list");
      }
    }
  }
  Check(single_readers.size() == 50 && with_ao + readers_right + open_on_purpose == single_readers.size() && open_on_purpose == TORCHES.size(),
        "T13 the dump's %zu single-sampled readers of s_ssao (bar 50): %zu sun rows, %zu listed readers, %zu torch and fire lights left out on purpose (bar 24, 6, 20)", single_readers.size(), with_ao,
        readers_right, open_on_purpose);
  size_t clipping = 0;
  for (const uint32_t shader_hash : tables.cut_outs) {
    const GameBytes bytes = LoadBytes(folders, shader_hash);
    if (!bytes.reflection) std::printf("     no bytes of %08X in the dump\n", shader_hash);
    clipping += ClipsDiffuse(bytes) ? 1 : 0;
  }
  Check(clipping == CUT_OUT_COUNT && tables.cut_outs.size() == CUT_OUT_COUNT, "T13 %zu of %zu listed cut-out shaders sample s_diffuse_map at t0 and discard (bar 93 of 93)", clipping,
        tables.cut_outs.size());
  // The other way round, by the packs' names (names.tsv beside the folder).
  const std::regex rigid("[34]_0_rigid(?!grass|branch|leaf|campaignvegetation)[a-z0-9_]*\\.hlsl_ps_ps30_gbuffer");
  std::vector<uint32_t> rigid_clipping;
  for (const char* folder : folders) {
    std::ifstream names(std::filesystem::path(folder).parent_path() / "names.tsv");
    std::string line;
    while (std::getline(names, line)) {
      if (!std::regex_search(line, rigid)) continue;
      const uint32_t shader_hash = static_cast<uint32_t>(std::stoul(line.substr(2, 8), nullptr, 16));
      if (std::ranges::find(rigid_clipping, shader_hash) != rigid_clipping.end() || !ClipsDiffuse(LoadBytes(folders, shader_hash))) continue;
      rigid_clipping.push_back(shader_hash);
    }
  }
  const auto unlisted = static_cast<size_t>(std::ranges::count_if(rigid_clipping, [](uint32_t shader_hash) {
    if (std::ranges::find(tables.cut_outs, shader_hash) != tables.cut_outs.end()) return false;
    std::printf("     %08X clips a rigid mesh's G-buffer, not listed\n", shader_hash);
    return true;
  }));
  Check(rigid_clipping.size() == CUT_OUT_COUNT && unlisted == 0, "T13 the dump's %zu rigid G-buffer shaders that clip their diffuse map (bar 93): %zu not listed (bar 0)", rigid_clipping.size(),
        unlisted);
}

// T15.
void TestInputs() {
#if AO_AT_SUN_THERE
  for (const auto& [name, code] : {std::pair{"bitmask", std::span(__ao_at_sun_bitmask)}, std::pair{"upsample", std::span(__ao_at_sun_upsample)},
                                   std::pair{"resolve", std::span(__ao_at_sun_resolve)}, std::pair{"denoise", std::span(__ao_at_sun_denoise)}}) {
    ComPtr<ID3D11ShaderReflection> reflection;
    Require(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()))), "a build's reflection");
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    bool game_constants = false;
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      game_constants = game_constants || (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 1);
    }
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(0, &input);
    Check(!game_constants && desc.InputParameters == 1 && input.SystemValueType == D3D_NAME_POSITION, "T15 the %s build at the sun draw: b1 read: %d (bar 0), %u inputs (bar 1, the position)", name,
          game_constants ? 1 : 0, desc.InputParameters);
  }
#endif
}

// T16.
void TestAntiAliasingOff(const Recorded& recorded) {
#if AO_AT_SUN_THERE
  constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
  Restart();
  const Scene scene = MakeScene(recorded, WHOLE);
  twattila::anti_aliasing::internal::display_size.store(0);  // MakeScene's own: the add-on's present has to give it
  game_device.back_buffer = {};
  game_device.back_buffer.texture.width = WIDTH;
  game_device.back_buffer.texture.height = HEIGHT;
  mock::Swapchain swapchain;
  swapchain.owner = &game_device;
  twattila::anti_aliasing::Update(&swapchain, {});
  Present({});
  const auto read = SunRead(scene, WHOLE, SUN, SUN_AO_SLOT, scene.white.srv.Get());
  Check(read && read != scene.white.srv, "T16 Anti-Aliasing off, no camera asked for: the sun draw reads GT-VBAO");
#endif
}

std::vector<Recorded> ReadFrames(const std::string& path) {
  std::vector<Recorded> frames;
  std::ifstream list(path);
  std::string line;
  while (std::getline(list, line)) {
    std::istringstream fields(line);
    std::string part;
    std::vector<std::string> parts;
    while (std::getline(fields, part, '|')) parts.push_back(part);
    if (parts.size() != 5) continue;
    frames.push_back({.name = parts[0], .depth = ReadFile(parts[1]), .camera = ReadFile(parts[2]), .ao_constants = ReadFile(parts[3]), .lighting = ReadFile(parts[4])});
    Require(frames.back().depth.size() == size_t{WIDTH} * HEIGHT * 4 && frames.back().camera.size() == 4096 && frames.back().ao_constants.size() >= 48 && frames.back().lighting.size() >= 256,
            "a recorded frame's files");
  }
  return frames;
}

int Run(int argc, char** argv) {
  Require(argc >= 4, "tests.exe <frames.txt> <addon.cpp> <the game's dumped csos folders>");
  const std::vector<Recorded> frames = ReadFrames(argv[1]);
  Require(frames.size() >= 2, "two recorded frames");
  tables = ReadTables(argv[2]);
  Require(tables.sun_draws.size() == 50, "the add-on's 50 sun draws");
  MakeDevice();
  std::printf("     the D3D11 debug layer: %s\n", debug_layer ? "on" : "not there");

  // As the add-on's DllMain: the AO at the sun draws first, then the rays', the AO pass, the readers and the cut-outs.
  static constexpr std::array<uint32_t, 1> GAME_PASSES = {GAME_AO};
#if defined(AO_GAME_ROME2)
  static constexpr std::array<ao::AmbientOcclusionDraw, 1> AO_DRAWS = {{
      {.shader_hash = GAME_AO, .bitmask = __ao_bitmask01, .upsample = __ao_upsample01, .resolve = __ao_resolve01, .denoise = __ao_denoise01},
  }};
#elif defined(AO_GAME_THRONES)
  static constexpr std::array<ao::AmbientOcclusionDraw, 1> AO_DRAWS = {{
      {.shader_hash = GAME_AO, .bitmask = __ao_bitmask, .upsample = __ao_upsample, .resolve = __ao_resolve, .denoise = __ao_denoise},
  }};
#else
  static constexpr std::array<ao::AmbientOcclusionDraw, 1> AO_DRAWS = {{
      {.shader_hash = GAME_AO, .bitmask = __ao_bitmask, .sky = __ao_bitmask_sky, .upsample = __ao_upsample, .resolve = __ao_resolve, .denoise = __ao_denoise,
       .frame_offset = offsetof(ShaderInjectData, ssao_frame)},
  }};
#endif
#if AO_AT_SUN_THERE
  static constexpr ao::AmbientOcclusionDraw AT_SUN = {.bitmask = __ao_at_sun_bitmask,
#if defined(AO_GAME_ATTILA)
                                                      .sky = __ao_at_sun_bitmask_sky,
#endif
                                                      .upsample = __ao_at_sun_upsample,
                                                      .resolve = __ao_at_sun_resolve, .denoise = __ao_at_sun_denoise, .frame_offset = offsetof(ShaderInjectData, ssao_frame)};
  if (tables.at_sun) twattila::ao_at_sun::Install({.game_passes = GAME_PASSES, .pass = &AT_SUN}, tables.sun_draws);
  std::printf("     the add-on installs the AO at the sun draws: %s\n", tables.at_sun ? "yes" : "NO");
  core::internal::host.sun_ao_whole_view = tables.whole_view;
#endif
  core::InstallSunDraws(tables.sun_draws, 8, 4);
#if defined(AO_GAME_ATTILA)
  ao::Install(AO_DRAWS, &settings, sizeof(settings), tables.sun_draws);
#else
  ao::Install(AO_DRAWS, &settings, sizeof(settings));
#endif
  twattila::ao_readers::Install(tables.readers);
#if defined(AO_GAME_ATTILA)
  constexpr std::array<uint32_t, 0> NO_UNITS = {};
#if AO_AT_SUN_THERE
  core::InstallCutOuts(SHADOW_CUT_OUT, NO_UNITS, tables.cut_outs);
#else
  core::InstallCutOuts(SHADOW_CUT_OUT, NO_UNITS);
#endif

  TestBytes(std::span(argv + 3, static_cast<size_t>(argc) - 3));
#endif
  TestInputs();
  {
    // T6's first: a sun draw before any present.
    const Scene scene = MakeScene(frames[0], {WIDTH, HEIGHT});
    Check(SunRead(scene, {WIDTH, HEIGHT}, SUN, SUN_AO_SLOT, scene.white.srv.Get()) == scene.white.srv, "T6 a sun draw before the first present: the slot keeps the game's view");
  }
  for (const Recorded& recorded : frames) {
    TestVbao(recorded);
    TakeMessages(recorded.name.c_str());
  }
  TestRules(frames[0]);
  TakeMessages("the rules");
  TestRays(frames[1]);
  TakeMessages("the rays' AO");
  TestTorches(frames[1]);
  TakeMessages("the torches");
#if defined(AO_GAME_ATTILA) && defined(RENODX_TW_TRACED_GI_FORM)
  TestTraceLeft(frames[1]);
  TakeMessages("the trace left to the sun draws");
#endif
#if defined(AO_GAME_ATTILA)
  TestHalfSizeReader(frames[1]);
  TakeMessages("the half-size reader");
  TestCutOuts();
#endif
  TakeMessages("the cut-outs");
  TestDevices(frames[0]);
  TakeMessages("the devices");
  TestCompute(frames[0]);
  TestAntiAliasingOff(frames[0]);
  TakeMessages("the compute pass");
  Check(bindings_changed == 0, "T9 %zu sun draws with another binding changed than their AO slot (bar 0)", bindings_changed);
  Check(debug_layer && debug_messages == 0, "T9 the D3D11 debug layer: %zu errors and warnings (bar 0)%s", debug_messages, debug_layer ? "" : ": NOT RUN, no debug layer on this PC");
  for (const std::string& line : log_lines) {
    if (line.find("sun draw") != std::string::npos || line.find("could not") != std::string::npos) std::printf("     log: %s\n", line.c_str());
  }
  std::printf("%d failed\n%s\n", failures, failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}

#if defined(AO_GAME_ATTILA) && AO_AT_SUN_THERE && defined(AO_ONE_MASK)
#include "./one_mask.hpp"
#endif

}  // namespace

int main(int argc, char** argv) {
#if defined(AO_GAME_ATTILA) && AO_AT_SUN_THERE && defined(AO_ONE_MASK)
  const int result = one_mask::Run(argc, argv);
#else
  const int result = Run(argc, argv);
#endif
  // Past the statics' own ends: the modules' ComPtrs outlive the devices' order here.
  std::fflush(stdout);
  std::quick_exit(result);
}
