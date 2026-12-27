// The Light Bounce's apply at the render resolution and its composite (R-2385: d_gi_ambient_1220.md rev 4.1, W4 and W7;
// G4 and G6), through light_bounce.hpp itself (OnSunDraw, EndRun, OnRunEnd, SwitchTwin) on a D3D11 device with ReShade's
// command list mocked, a made-up G-buffer and made-up sun draws. The GPU is the gate (ATN 12-22: no graphics
// work on the processor); its blend rounds to nearest, the composite's store truncates.
//
// The bars (the design's, written before the code; they may only tighten):
//  1. (G4) At scale 1 with a denoiser on this bounce (Ray Reconstruction, NRD on the rays' bounce, ours) the added light is
//     diffuse colour x bounce[texel] x strength, bit for bit, on every lighting model alike (RTXPT DeferredLightingCombine
//     .hlsl:68; per draw also x the game's share where a test binds it), and its neighbours' correlation on independent noise at
//     most 0.01; with none, NRD on without the rays' bounce, or a bounce that is not this frame's (held, or the frame before's:
//     12-22 review b S3), today's window (correlation >= 0.3, the control). Directional:
//     one texel's own gain, within 1e-4 of it; at least half of the pixels take a gain off 1.
//  2. (G6 (a)) material_id is the stencil byte at every pixel of the view, the targets after it the ones before it.
//  3. (G6 (b)) The added light alone (a black sun draw, fp32): the pixels above 0 are the same set per draw and by the
//     composite, on every class, share, scale and form; the largest difference is printed.
//  4. (G6 (c)) Into the RGBA16F twin: at most 1 fp16 step per channel between the two at every pixel, the mean signed
//     difference within -0.6 to +0.1 step, pixels without added light bit for bit, alpha 1; the kept share (stored change /
//     added) at least 0.95 per channel in both, on random light and on a faint case (added 1 % to 3 % of the light).
//  5. (G6 (e)) After the composite every shader resource slot of the six stages, the targets, the depth view, the output and
//     compute unordered access views, the compute shader, its constants and the predicate are what they were, and a reader of
//     the light (PS t1, PS t6, CS t3) sees the composite's light. A predicate that skips, set before the run's first draw or
//     after its last, skips neither the camera's copy, material_id nor the composite, and still skips the game's next draw.
//  6. (G6 (f)) OnRunEnd before a command whose own callback copies the light; a copy command that the resource upgrade makes in
//     its own callback (registered after InstallRunEnds, called after it) holds the composite's light, and InstallRunEnds after
//     the resource upgrade leaves the light per draw (review b S2); without RENODX_TW_COMPOSITE the form is the composite, with 0
//     per draw and no listener; the camera's constants written after the run's
//     last draw change nothing; written inside the run (CameraUploaded) they end it at the next draw.
//  7. (G6 (g)) Each ending command gives one composite, the next one none; a sun draw gives none. Draws that cannot join (a
//     ninth, an overlapping stencil value, two stencil tests with nothing culled, blending, a depth test, another camera, a
//     scissor, the game's share bound): the light after the frame within bar 4's step of the per-draw frame's (2 steps where a draw blends).
//  8. (G6 (d), the module's half) SwitchTwin: rgb as the game's buffer held it bit for bit, alpha 1; slots and targets that
//     held the game's hold the clone's views; refused with one line without a rule, or with a blend that reads alpha. The twin
//     taken back (12-22, reviews a and b): by such a blend made after the switch, or because the sun draws stayed in the game's
//     buffer, the clone is off for the buffer and its views, slots and targets hold the game's again, with the twin's light bit
//     for bit (in the second case its own, untouched). A refusal is for that buffer alone; a resize or a lost device leaves no
//     twin, refusal, material plane, blend note or reference to a texture of ours or the game's. The path-traced torches ask for
//     it as a sun draw does (12-23), with the Light Bounce off and none of its objects made.
//  9. (the NVIDIA check, 12-22) The RT/PT preset's bounce rays end nowhere (RTXPT IndirectPathTracer.hlsl:93 TMax; since 12-25, 1000 m before).
// 10. (12-22, R-2610; written before its data) Each lighting model's diffuse colour: every sun shader of the table, the game's own
//     bytes, drawn under a black sun and a grey ambient (no environment specular, sky sheen or overlay; HDR on and off; the _ms
//     ones on 4 samples), gives light_bounce.hlsli's colour for that model x the game's ambient scale within 1e-5 at every channel
//     (UNORM colours on fp32); with the other model's (the skin model's old, squared colour) most channels miss. Where the table
//     names models, each row's is right. And per draw, by the composite and in the prepare each pixel takes its own model's (bars
//     1, 3 and 11).
// 11. (12-22, R-2610) Multi-Bounce's light in the prepare: at every pixel its own model's colour x the last bounce, within 3.2 % (its
//     10-bit channel's largest step); the stencil read from the game's own texture, its target at the draw, no copy made of it.
// 12. (12-22, amb_fix_review S1) proxy.cpp: the twin taken back under the real ReShade.
// 13. (12-22, R-2610) Ray Reconstruction's guides (aa_rr_guides_models) over random channel 3 bytes, on skin its mask: a skin pixel
//     has its colour as the diffuse albedo, the specular albedo of a grey F0 (channel 2's alpha) and its own roughness, whatever
//     channel 3 holds; another pixel its own model's colour, or with the flag 4 water's (none); each to its 8 bits. Without the
//     stencil most skin pixels miss. (12-25, R-3037) By the stencil's four low bits, as the game's reflections ask: skin 3, water 1 or 0.
//     (12-24) In the bridge's own format, R11G11B10_FLOAT, over black and nearly black colours with and
//     without a reflectance: no pixel has both albedos 0; where their mean is under 0.0001 the diffuse one has 0.0001 more [NV: RTXPT
//     DenoisingGuidesBaker.hlsl:492-495], elsewhere it is the surface's own, each within the format's step.
// 14. (12-22, R-1959; written before its data) The samples' planes, through OnSunDraw: with Back-Face Rejection on, the planes' first level has
//     every texel's own depth and the made surface's plane (where it is flat, within 0.01), its levels the depths the geometry's levels
//     have; the trace is the module's trace shader on them with the prepared geometry at t48, bit for bit, and not the one with either
//     of the two at both places. Off (12-23): the same, for the samples' patches lie on the planes. With it on, the scene's farther part is
//     dark: its own plane lights nothing of itself, the nearer part faces away from it.
// 15. (12-23, R-2898) The rays' bounce at Full with NRD on: after three frames of independent noise the frame shows this frame's
//     trace bit for bit, with a history of 25 frames asked for (NRD-Sample Composition.cs.hlsl:74: one load of the denoised light).
//     Without NRD, and at Half, the resolve's average over frames stays: most texels differ from the trace. The rays gone for a frame behind
//     such a bounce: the screen-space trace bit for bit and none of its blocks left to the history, with that share and Checkerboard asked
//     for; the rays back, and the paths' sky beginning in their bounce (held): that bounce alone. (12-26, R-3362) The sky's cube the module
//     hands to the rays is the one at the draw's own slot, not its neighbour's; none where the draw's row names none.
// 16. (12-23, R-2899) The prepared light of a texel with a surface in its block is the mean of those surfaces, at Half and at
//     Quarter, whether or not its own place (the block's first pixel) is the sky, within 3.2 % (its 10-bit channel's largest
//     step), with a sky ten times as bright in 3 of 10 pixels.
// 17. (12-23, R-2877) The prepared light's levels at 3840 x 2160: 7 at Full (texels up to 64 pixels, as NVIDIA's), 6 at Half and Quarter.
// 18. (12-24, R-2829) NVIDIA's NRD as the trace's denoiser, through OnSunDraw, per draw and by the composite: at every pixel the added light is
//     its resolved light x the pixel's diffuse colour x the strength, within 1e-4, and most pixels have some; the cameras are asked once a
//     frame, for the traced draw's own; NRD runs once a frame and is told of the traced view (three quarters of the screen: the render
//     scale) at the trace's scale, the frame's number, a restart at the first frame, after a gap and at the cut alone, and the view's metres
//     (a unit 2 m); the motion of the game's own draws reaches it; the draws find their stages as the game left them; a later sun draw of
//     another view leaves NRD's object, its history and the frame's trace; after a camera cut Multi-Bounce has the cut frame's light in the
//     next frame's prepared light; behind two frames without a trace it has none of the light before them, and that frame's in the next;
//     refused, the built-in passes light the picture. Only with NRD's library (run.ps1 -Nrd), as Attila 64's release build has it: every
//     other bar runs so then too.
// 19. (12-25, R-2900; written before its data) Plants light from both sides, through OnSunDraw on bar 14's surfaces with eight columns of
//     stencil values (1, 0x11, 0x51, 0x21, 0x31, 0x41, 3, 0x81), the game's image with one sample and with four: every level of the
//     planes has the geometry's depths, with the sign under 0x11 and 0x51 alone; with Back-Face Rejection on, at least 4 of 10 texels
//     of the farther part 4 to 12 texels from the nearer one, whose far side they see, get light under those two; under the others no texel
//     of the farther part gets any. Off, the planes are the same and the trace asks nothing of the mark.
//     Four slices (12-25): with one a texel looks along one line only, and the scene itself gives 0.27 and 0.34 of the texels light (their
//     line often misses the nearer part, or its thin body falls between two sectors), so the 4 of 10 were out of reach. With four: the
//     same 4 of 10, and the number a second writing of the trace works out for this scene, 138 and 150 of 192, within 28 (five standard
//     deviations over the random normals).
//     Where nothing is drawn (12-25) the planes hold the sky's own depth value whatever the mark, by which the trace leaves it out.
// 20. (12-25, OLD36 S1; the bars of 20 to 22 written before their data) The samples' planes and the Denoiser's target are made by the first
//     frame that draws them: none while the rays trace the bounce with NRD behind it; both in the next frame with the screen-space trace and
//     the Denoiser. With no memory for them that trace lights most texels all the same; each is asked for once, again 60 frames later and
//     then 120, and is said once; both are there in the first asking frame that has memory.
// 21. (12-25, OLD52 S1) Bar 16 with the game's MSAA: the module's prepare for it, over the same depths with four samples.
// 22. (12-25, OLD36 S2) Below 100 % (a view of 58 %) the levels hold the view's part, its last, partly covered texel too, and nothing past
//     it is written.
// 23. (12-25; written before its data) The campaign's painted overlay (light_bounce_overlay.hlsli), through OnSunDraw, per draw and by the
//     composite, whichever of the run's draws has it: the added light alone is the one without an overlay x the overlay's alpha on the
//     ground (flag bit 0) above height 0.001, within 1e-5 of it, and x 1 at every other pixel and on the other draw's; at least a tenth
//     of the lit pixels change. The same with an overlay of the display's size at half the render scale, its view's part read. An alpha
//     of 1 everywhere, a 1 x 1 texture, an empty slot or no constants: the bytes without an overlay. Its constants written after the
//     run's last draw change nothing. A second draw with an overlay ends the run, each takes its own; so does one that ends a run
//     without any. After a sun draw the pixel
//     stage's t53, s15 and b8, after the composite the compute stage's, are the game's. (The game's own shaders as the truth:
//     test/tw_painted_overlay.)
// 24. (12-25, R-2965; written before any number) The history follows what moves on its own: moving.hpp, its rows W1 to W15 and T13.
// 25. (12-25, R-745; written before any number) One march for GT-VBAO and this bounce: moving.hpp, its rows T4 to T11 and those with an o.
// 26. (12-26, R-2868; written before any number) Light Bounce's colour with the game's MSAA: its own per-draw apply, eight sun draws' worth, into
//     four samples, one bounce of 0.1 to 1 % of a light from 1/64 to 8, with Fast MSAA on and off. Into RGBA16F and resolved, against the same
//     draws into RGBA32F: at least 95 % of the bounce arrives in every channel, the picture's mean error under 0.05 %, its largest under 0.5 %;
//     in R11G11B10F under half arrives (the control). 1 to 10 % and 10 to 100 % of the light: printed.
// 27. (12-26, R-2868) samples.cpp: the light's twin with the game's MSAA under the real ReShade: its samples, the resolved picture, their lives.
// Each bar's planted faults: run.ps1 -Mutants (the module changed in one place, this test built again: it must fail there); those of the
// history's test in each of its callers: run.ps1 -Callers (this test as it is, one shader exchanged).
// tests.exe <repository root> <the game's shader dump> [moving [<row> | debug | callers=<folder>]]: all, or bars 24 and 25 (one of their rows; the
// folder's planted builds); exit 0 = every bar holds.

#define RENODX_TW_TRACED_GI_FORM
#define ImTextureID ImU64

#include <windows.h>
#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <regex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_guide_albedo.hpp"
#if defined(RENODX_NRD_D3D11)
#include <NRD.h>

// What the module tells NRD (bar 18).
struct ToldNrd {
  nrd::CommonSettings common;
  nrd::ReblurSettings denoiser;
  size_t count = 0;
};
static ToldNrd told_nrd;
namespace nrd {
inline Result KeepCommonSettings(Instance& instance, const CommonSettings& common) {
  told_nrd.common = common;
  ++told_nrd.count;
  return SetCommonSettings(instance, common);
}
inline Result KeepDenoiserSettings(Instance& instance, Identifier identifier, const void* settings) {
  told_nrd.denoiser = *static_cast<const ReblurSettings*>(settings);
  return SetDenoiserSettings(instance, identifier, settings);
}
}  // namespace nrd
#define SetCommonSettings KeepCommonSettings
#define SetDenoiserSettings KeepDenoiserSettings
#endif
#include "src/games/twattila/light_bounce.hpp"
#undef SetCommonSettings
#undef SetDenoiserSettings
#include "src/games/twattila/material_id.hpp"
#include "src/games/twattila/rays_preset.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Light Bounce composite test";
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
// ReShade's events, each one's callbacks in the order they were registered.
static std::map<reshade::addon_event, std::vector<void*>> listeners;
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* listener) { listeners[event].push_back(listener); }
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event event, void* listener) { std::erase(listeners[event], listener); }

namespace {

using Microsoft::WRL::ComPtr;
namespace bounce = twattila::light_bounce;
namespace module = twattila::light_bounce::internal;
namespace packed = DirectX::PackedVector;
namespace action = renodx::utils::command_action;

int failures = 0;
void Bar(int bar, bool passed, const std::string& what) {
  failures += passed ? 0 : 1;
  std::printf("%s bar %d: %s\n", passed ? "PASS" : "FAIL", bar, what.c_str());
}
void Need(bool made, const char* what) {
  if (made) return;
  std::printf("SETUP FAILED: %s\n", what);
  std::exit(2);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct List : mock::CommandList {
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
  void set_private_data(const uint8_t[16], const uint64_t) override {}
};
struct Dev : mock::Device {
  reshade::api::resource get_resource_from_view(reshade::api::resource_view view) const override {
    ComPtr<ID3D11Resource> resource;
    reinterpret_cast<ID3D11View*>(view.handle)->GetResource(&resource);
    return {reinterpret_cast<uint64_t>(resource.Get())};
  }
};
Dev mock_device;
List commands;

using Half4 = std::array<uint16_t, 4>;
using Float4 = std::array<float, 4>;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};
constexpr UINT ALL_BINDS = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS;

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* texels = nullptr, UINT texel_bytes = 0) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, 0};
  const D3D11_SUBRESOURCE_DATA data = {texels, width * texel_bytes, 0};
  Texture made;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, texels != nullptr ? &data : nullptr, &made.texture)), "a texture");
  if ((bind & D3D11_BIND_DEPTH_STENCIL) != 0) return made;
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) Need(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv)), "a view");
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) Need(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv)), "a target");
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) {
    Need(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav)), "a write view");
  }
  return made;
}

template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
  const twattila::PredicateOff predicate_off(context.Get());
  D3D11_TEXTURE2D_DESC desc;
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "a staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped;
  Need(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "a map");
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(&texels[size_t{row} * desc.Width], static_cast<const char*>(mapped.pData) + size_t{row} * mapped.RowPitch, desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  Need(SUCCEEDED(device->CreateBuffer(&desc, &init, &buffer)), "a constant buffer");
  return buffer;
}

float Un(uint16_t half) { return packed::XMConvertHalfToFloat(half); }
// fp16's step at a stored value.
double Step(uint16_t half) { return std::ldexp(1.0, std::max((half >> 10) & 31, 1) - 25); }

std::wstring attila_folder;  // <root>\src\games\twattila\, for the reference shader's includes

constexpr const char* SHADERS = R"(
Texture2D<float4> t_pattern : register(t10);
float4 SunPs(float4 position : SV_Position) : SV_Target0 { return float4(t_pattern.Load(int3(position.xy, 0)).rgb, 1.f); }
float4 DepthPs(float4 position : SV_Position) : SV_Target0 { return float4(0.25f, 0.5f, 0.125f, 1.f); }
Texture2D<float4> t_light1 : register(t1);
Texture2D<float4> t_light6 : register(t6);
Texture2D<float4> t_light3 : register(t3);
Texture2D<float> t_depth2 : register(t2);
void CopyDepthPs(float4 position : SV_Position, out float depth : SV_Depth) { depth = t_depth2.Load(int3(position.xy, 0)); }
RWTexture2D<float4> u_read : register(u2);
float4 Read1Ps(float4 position : SV_Position) : SV_Target0 { return t_light1.Load(int3(position.xy, 0)); }
float4 Read6Ps(float4 position : SV_Position) : SV_Target0 { return t_light6.Load(int3(position.xy, 0)); }
[numthreads(8, 8, 1)]
void Read3Cs(uint3 id : SV_DispatchThreadID) { u_read[id.xy] = t_light3.Load(int3(id.xy, 0)); }
)";
// The apply's form written out beside it: a texel's bounce x the diffuse colour, Directional's gain of that texel alone.
constexpr const char* REFERENCE = R"(
#define LIGHT_BOUNCE_DIRECTIONAL
#include "light_bounce.hlsli"
#include "bitmask_sh.hlsli"
#include "light_bounce_geometry.hlsli"
Texture2D<float4> t_bounce : register(t41);
Texture2D<float4> t_share : register(t52);
Texture2D<float4> t_sh : register(t56);
Texture2D<float> t_zonal : register(t57);
float4 main(float4 v0 : SV_Position) : SV_Target0 {
  const int2 p = int2(v0.xy);
  float3 light = t_bounce.Load(int3(p, 0)).rgb;
  float gain = 1.f;
  if (LB.directional > 0.5f) {
    const float3 n = BounceViewNormal(p);
    const float3 traced = LoadGeometry(p, 0u, 0u).normal;
    if (dot(traced, n) > 0.f) {
      const float y0 = dot(light, BITMASK_SH_LUMINANCE);
      const float4 g_w = t_sh.Load(int3(p, 0));
      const BitmaskShLight pinned = BitmaskShPinned(g_w.xyz, t_zonal.Load(int3(p, 0)), traced);
      gain = clamp(BitmaskShEvaluate(y0, float4(pinned.g, pinned.w), pinned.zonal, n) / max(y0, 0.01f * y0 + 1e-6f), 0.f, 4.f);
      light *= gain;
    }
  }
  const float share = t_share.Load(int3(5, 0, 0)).w;
  const float4 colour = gbuffer_colour.Load(int3(p, 0));
#if defined(SKIN)
  const float3 diffuse = colour.rgb;
#else
  const float3 diffuse = colour.rgb * colour.rgb * (1.f - colour.a);
#endif
  return float4(diffuse * light * LB.strength * ((share > 0.f) ? share : 1.f), gain);
}
)";

ComPtr<ID3DBlob> Compile(const char* source, const char* entry, const char* target) {
  struct Include : ID3DInclude {
    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override {
      const std::string file(name);
      FILE* opened = _wfopen((attila_folder + std::wstring(file.begin(), file.end())).c_str(), L"rb");
      if (opened == nullptr) return E_FAIL;
      std::fseek(opened, 0, SEEK_END);
      *bytes = static_cast<UINT>(std::ftell(opened));
      std::fseek(opened, 0, SEEK_SET);
      auto* text = new char[*bytes];
      std::fread(text, 1, *bytes, opened);
      std::fclose(opened);
      *data = text;
      return S_OK;
    }
    HRESULT __stdcall Close(LPCVOID data) override {
      delete[] static_cast<const char*>(data);
      return S_OK;
    }
  } include;
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), "tests.cpp", nullptr, &include, entry, target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler message");
  }
  Need(code != nullptr, entry);
  return code;
}
ComPtr<ID3D11PixelShader> Pixel(const char* source, const char* entry) {
  const auto code = Compile(source, entry, "ps_5_0");
  ComPtr<ID3D11PixelShader> shader;
  Need(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)), entry);
  return shader;
}

struct Shaders {
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> sun;
  ComPtr<ID3D11PixelShader> colour;
  ComPtr<ID3D11PixelShader> read1;
  ComPtr<ID3D11PixelShader> read6;
  ComPtr<ID3D11PixelShader> copy_depth;
  ComPtr<ID3D11ComputeShader> read3;
  std::array<ComPtr<ID3D11PixelShader>, 2> references;  // REFERENCE on the standard model, on the skin model
} shaders;

std::mt19937 random(2385);
float Uniform(float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); }

// One size's inputs: the G-buffer, the stencil, the camera, the bounce and Directional's views.
constexpr std::array<uint8_t, 16> STENCILS = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0x81, 0x83, 0x41, 0x43, 0x81, 0};
// A solid, a leaf, grass, a unit, a branch, grass not marked, skin, what takes decals (bar 19).
constexpr std::array<uint8_t, 8> MARKED_STENCILS = {1, 0x11, 0x51, 0x21, 0x31, 0x41, 3, 0x81};
struct Scene {
  UINT width = 0;
  UINT height = 0;
  UINT view_width = 0;
  UINT view_height = 0;
  UINT scale = 1;
  bool directional = false;
  std::array<Texture, 3> gbuffer;
  Texture depth;
  ComPtr<ID3D11DepthStencilView> dsv;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  std::vector<uint8_t> stencil;
  std::vector<float> camera_values;
  ComPtr<ID3D11Buffer> camera;
  Texture share;
  Texture pattern;       // what a sun draw writes
  Texture pattern_black;
};

struct SceneOptions {
  UINT width = 256;
  UINT height = 144;
  float render_share = 1.f;
  UINT scale = 1;
  bool directional = false;
  bool plain_surface = false;  // one colour, one normal (bar 1's correlation)
  float bounce = 1.f;          // the bounce's largest value
  bool sky = false;            // 3 of 10 pixels without a surface, the light there 10 times as bright (bar 16)
  std::span<const uint8_t> stencils = STENCILS;  // equal columns
};

Scene MakeScene(const SceneOptions& options) {
  Scene scene = {.width = options.width, .height = options.height, .scale = options.scale, .directional = options.directional};
  scene.view_width = static_cast<UINT>(std::lround(options.width * options.render_share));
  scene.view_height = static_cast<UINT>(std::lround(options.height * options.render_share));
  const size_t count = size_t{scene.width} * scene.height;
  std::vector<uint32_t> normals(count);
  std::vector<uint32_t> colours(count);
  std::vector<uint32_t> others(count);
  std::vector<uint32_t> depths(count);
  std::vector<Float4> pattern(count);
  const auto byte = [](float value) { return static_cast<uint32_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255.f)); };
  for (size_t index = 0; index < count; ++index) {
    const UINT x = static_cast<UINT>(index % scene.width);
    const float tilt = options.plain_surface ? 0.f : 0.6f;
    const float nx = Uniform(-tilt, tilt);
    const float ny = Uniform(-tilt, tilt);
    const float nz = -std::sqrt(1.f - (nx * nx + ny * ny) * 0.9f);
    normals[index] = byte(nx * 0.5f + 0.5f) | (byte(ny * 0.5f + 0.5f) << 8) | (byte(nz * 0.5f + 0.5f) << 16) | (128u << 24);
    others[index] = 0x40404040u;
    scene.stencil.push_back(options.stencils[(x * options.stencils.size()) / scene.width]);
    // The skin model's pixels as the game's skin shaders store them (A482BA91): no square root. x 0.7: as bright as the others,
    // whose 1 - reflectance is that on average.
    const bool skin = (scene.stencil.back() & 3) == 3;
    const auto colour = [&] {
      const float root = Uniform(0.1f, 1.f);
      return byte(skin ? 0.7f * root * root : root);
    };
    colours[index] = options.plain_surface ? 0x00C0C0C0u : (colour() | (colour() << 8) | (colour() << 16) | (byte(Uniform(0.f, 0.6f)) << 24));
    // A slope, with a step in the middle: windows on and off one plane.
    const float depth = 0.5f + 0.0001f * static_cast<float>(x) + ((index / scene.width) > scene.height / 3 ? 0.1f : 0.f);
    depths[index] = (uint32_t{scene.stencil.back()} << 24) | static_cast<uint32_t>(depth * 16777215.f);
    pattern[index] = {Uniform(0.01f, 4.f), Uniform(0.01f, 4.f), Uniform(0.01f, 4.f), 1.f};
    if (options.sky && Uniform(0.f, 1.f) < 0.3f) {
      depths[index] |= 0xFFFFFFu;
      for (size_t channel = 0; channel < 3; ++channel) pattern[index][channel] *= 10.f;
    }
  }
  scene.gbuffer[0] = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, normals.data(), 4);
  scene.gbuffer[1] = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, colours.data(), 4);
  scene.gbuffer[2] = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, others.data(), 4);
  scene.depth = Make(scene.width, scene.height, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, depths.data(), 4);
  // As the game's: read-only in depth alone.
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_DSV_DIMENSION_TEXTURE2D, D3D11_DSV_READ_ONLY_DEPTH, {{0}}};
  Need(SUCCEEDED(device->CreateDepthStencilView(scene.depth.texture.Get(), &dsv, &scene.dsv)), "the depth view");
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                               .Texture2D = {.MipLevels = 1}};
  Need(SUCCEEDED(device->CreateShaderResourceView(scene.depth.texture.Get(), &srv, &scene.depth_view)), "the depth channel");
  // camera_VS_PS: the view the identity, a perspective whose inverse gives (ndc.xy, 1, 1 / z) (light_bounce.hlsli).
  scene.camera_values.assign(4 * 32, 0.f);
  auto& camera = scene.camera_values;
  for (size_t index = 0; index < 4; ++index) camera[(1 + index) * 4 + index] = 1.f;
  camera[17 * 4 + 0] = 1.f;
  camera[18 * 4 + 1] = 1.f;
  camera[19 * 4 + 3] = 1.f;   // z = 1
  camera[20 * 4 + 2] = 0.2f;  // w = 0.2 depth + 0.1
  camera[20 * 4 + 3] = 0.1f;
  camera[29 * 4 + 0] = static_cast<float>(scene.view_width);
  camera[29 * 4 + 1] = static_cast<float>(scene.view_height);
  camera[29 * 4 + 2] = 1.f / static_cast<float>(scene.view_width);
  camera[29 * 4 + 3] = 1.f / static_cast<float>(scene.view_height);
  scene.camera = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  const std::array<Float4, 8> share = {Float4{}, {}, {}, {}, {}, Float4{0.f, 0.f, 0.f, 0.6f}, {}, {}};
  scene.share = Make(8, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, share.data(), 16);
  scene.pattern = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, pattern.data(), 16);
  std::ranges::fill(pattern, Float4{0.f, 0.f, 0.f, 1.f});
  scene.pattern_black = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, pattern.data(), 16);

  // The module's own objects at this size, as after a trace this frame: the bounce, Directional's views, its geometry.
  auto& runtime = module::runtime;
  runtime.objects = {};
  runtime.run = {};
  twattila::frame_history::render_width = scene.view_width;
  twattila::frame_history::render_height = scene.view_height;
  runtime.display_width = scene.width;
  runtime.display_height = scene.height;
  runtime.directional = options.directional;
  runtime.denoise = false;
  runtime.settings = {.strength = 0.85f, .scale = static_cast<float>(options.scale)};
  ++runtime.frame;
  const D3D11_TEXTURE2D_DESC light = {scene.width, scene.height, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, ALL_BINDS, 0, 0};
  Need(module::Prepare(context.Get(), device.Get(), light, DXGI_FORMAT_R16G16B16A16_FLOAT, options.scale, options.directional, {}), "the module's objects");
  auto& objects = runtime.objects;
  objects.traced_frame = runtime.frame;
  objects.traced_rays = true;
  objects.sh_traced = options.directional;
  runtime.settings.directional = options.directional ? 1.f : 0.f;
  const UINT width = (scene.width + options.scale - 1) / options.scale;
  const UINT height = (scene.height + options.scale - 1) / options.scale;
  std::vector<Half4> kept(size_t{width} * height);
  std::vector<Half4> smoothed(kept.size());
  std::vector<Half4> directions(kept.size());
  std::vector<uint16_t> zonals(kept.size());
  std::vector<std::array<uint32_t, 2>> geometry(kept.size());
  for (size_t index = 0; index < kept.size(); ++index) {
    const size_t x = std::min<size_t>((index % width) * options.scale, scene.width - 1);
    const size_t y = std::min<size_t>((index / width) * options.scale, scene.height - 1);
    const float depth = static_cast<float>(depths[y * scene.width + x] & 0xFFFFFFu) / 16777215.f;
    const float w = 1.f / (0.2f * depth + 0.1f);
    const float u = ((static_cast<float>(x) + 0.5f) * camera[29 * 4 + 2]) * 2.f - 1.f;
    const float v = ((static_cast<float>(y) + 0.5f) * camera[29 * 4 + 3]) * -2.f + 1.f;
    const uint16_t distance = packed::XMConvertFloatToHalf(std::sqrt(u * u + v * v + 1.f) * w);
    const auto value = [&](float most) { return packed::XMConvertFloatToHalf(Uniform(0.02f * most, most)); };
    kept[index] = {value(options.bounce), value(options.bounce), value(options.bounce), distance};
    smoothed[index] = {value(options.bounce), value(options.bounce), value(options.bounce), distance};
    directions[index] = {packed::XMConvertFloatToHalf(Uniform(-0.2f, 0.2f)), packed::XMConvertFloatToHalf(Uniform(-0.2f, 0.2f)),
                         packed::XMConvertFloatToHalf(Uniform(-0.4f, 0.f)), packed::XMConvertFloatToHalf(Uniform(0.f, 0.3f))};
    zonals[index] = packed::XMConvertFloatToHalf(Uniform(-0.05f, 0.05f));
    // light_bounce_geometry.hlsli's texel: the depth's bits, the normal (its encoding: any bits decode to a unit vector).
    geometry[index] = {std::bit_cast<uint32_t>(depth), static_cast<uint32_t>(random())};
  }
  const auto fill = [&](ID3D11Texture2D* texture, const void* texels, UINT texel_bytes) {
    context->UpdateSubresource(texture, 0, nullptr, texels, width * texel_bytes, 0);
  };
  fill(objects.history[objects.history_index].texture.Get(), kept.data(), 8);
  Need(twattila::frame_history::MakeTarget(device.Get(), width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.denoised), "the denoised target");
  fill(objects.denoised.texture.Get(), smoothed.data(), 8);
  fill(objects.prepared_geometry.texture.Get(), geometry.data(), 8);
  if (options.directional) {
    for (const module::ShTargets* sh : {&objects.history_sh[objects.history_index], &objects.denoised_sh}) {
      fill(sh->direction.texture.Get(), directions.data(), 8);
      fill(sh->zonal.texture.Get(), zonals.data(), 2);
    }
  }
  twattila::material_id::Update();
  return scene;
}

// A sun draw's painted overlay at the slots its row names (t6, s8 and b4: B6DA03C5's); a null: that slot empty.
struct Overlay {
  ID3D11ShaderResourceView* view = nullptr;
  ID3D11SamplerState* sampler = nullptr;
  ID3D11Buffer* constants = nullptr;
};

// One sun draw of a frame.
struct Sun {
  UINT reference = 1;
  UINT read_mask = 3;
  D3D11_COMPARISON_FUNC function = D3D11_COMPARISON_EQUAL;
  bool share = false;
  bool blends = false;
  bool tests_depth = false;
  bool two_faces = false;
  bool scissor = false;
  ID3D11Buffer* camera = nullptr;  // null: the scene's
  bool black = false;
  float rule = 0.f;  // SunDraw::diffuse_rule
  bool standard = false;
  const Overlay* overlay = nullptr;  // null: its row names none
  const std::array<ID3D11ShaderResourceView*, 2>* skies = nullptr;  // the sky's cube at t5 and another at t6; null: its row names none
};
constexpr Sun SLM = {.reference = 1};
constexpr Sun SKINLM = {.reference = 3, .rule = 1.f};
constexpr Sun FOLIAGE = {.reference = 3, .share = true, .rule = 1.f};  // the game's share of its ambient, as the test arm binds it

ID3D11UnorderedAccessView* twin_write = nullptr;
ID3D11Texture2D* twin_texture = nullptr;

void SetFrame(const Scene& scene, const Texture& light) {
  context->ClearState();
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(scene.view_width), static_cast<float>(scene.view_height), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
  context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), scene.dsv.Get());
}

// What another hook of the add-on does at the draw first (bar 25).
std::function<void(const bounce::SunDraw&)> before_sun_draw;

// The game's sun draw as the add-on's callback sees it: the module draws it, or the test does after it (no bypass).
void DrawSun(const Scene& scene, const Texture& light, const Sun& sun) {
  D3D11_DEPTH_STENCIL_DESC stencil = {.DepthEnable = sun.tests_depth, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_GREATER_EQUAL,
                                      .StencilEnable = TRUE, .StencilReadMask = static_cast<UINT8>(sun.read_mask), .StencilWriteMask = 0};
  stencil.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, sun.function};
  stencil.BackFace = stencil.FrontFace;
  if (sun.two_faces) {
    stencil.BackFace.StencilFunc = D3D11_COMPARISON_NEVER;
  }
  ComPtr<ID3D11DepthStencilState> stencil_state;
  Need(SUCCEEDED(device->CreateDepthStencilState(&stencil, &stencil_state)), "a stencil state");
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {sun.blends, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 15};
  ComPtr<ID3D11BlendState> blend_state;
  Need(SUCCEEDED(device->CreateBlendState(&blend, &blend_state)), "a blend state");
  const D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE, .ScissorEnable = sun.scissor};
  ComPtr<ID3D11RasterizerState> raster_state;
  Need(SUCCEEDED(device->CreateRasterizerState(&raster, &raster_state)), "a rasterizer state");
  const D3D11_RECT half = {0, 0, static_cast<LONG>(scene.view_width / 2), static_cast<LONG>(scene.view_height)};
  context->RSSetScissorRects(1, &half);
  context->RSSetState(raster_state.Get());
  context->OMSetDepthStencilState(stencil_state.Get(), sun.reference);
  context->OMSetBlendState(blend_state.Get(), nullptr, 0xFFFFFFFF);
  context->PSSetShader(shaders.sun.Get(), nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 4> gbuffer = {scene.gbuffer[0].srv.Get(), scene.gbuffer[1].srv.Get(), scene.gbuffer[2].srv.Get(),
                                                            scene.depth_view.Get()};
  context->PSSetShaderResources(0, 4, gbuffer.data());
  context->PSSetShaderResources(10, 1, (sun.black ? scene.pattern_black : scene.pattern).srv.GetAddressOf());
  context->PSSetShaderResources(module::SHARE_SLOT, 1, sun.share ? scene.share.srv.GetAddressOf() : std::array<ID3D11ShaderResourceView*, 1>{}.data());
  ID3D11Buffer* camera = (sun.camera != nullptr ? sun.camera : scene.camera.Get());
  context->PSSetConstantBuffers(0, 1, &camera);
  if (module::composite_form.load() == module::FORM_COMPOSITE) {
    twattila::material_id::Write(context.Get(), device.Get(), scene.depth_view.Get(), {scene.view_width, scene.view_height});
  }
  bounce::SunDraw row = {.standard = sun.standard, .gbuffer_slot = 0, .camera_slot = 0, .diffuse_rule = sun.rule};
  if (sun.overlay != nullptr) {
    row.overlay_slot = 6;
    row.overlay_sampler_slot = 8;
    row.overlay_constants_slot = 4;
    context->PSSetShaderResources(row.overlay_slot, 1, &sun.overlay->view);
    context->PSSetSamplers(row.overlay_sampler_slot, 1, &sun.overlay->sampler);
    context->PSSetConstantBuffers(row.overlay_constants_slot, 1, &sun.overlay->constants);
  }
  if (sun.skies != nullptr) {
    row.sky_slot = 5;
    context->PSSetShaderResources(row.sky_slot, 2, sun.skies->data());
  }
  if (before_sun_draw) before_sun_draw(row);
  action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &row};
  if (!bounce::OnSunDraw.template operator()<bounce::SunDraw>(command).bypass) context->Draw(3, 0);
}

int composites = 0;
bool End() {
  const bool ran = bounce::EndRun(context.Get());
  composites += ran ? 1 : 0;
  return ran;
}

void SetForm(const Texture* twin, int form) {
  twin_texture = twin != nullptr ? twin->texture.Get() : nullptr;
  twin_write = twin != nullptr ? twin->uav.Get() : nullptr;
  module::twin_of.store([](ID3D11Texture2D* light) { return light == twin_texture ? twin_write : nullptr; });
  module::material_id_of.store(&twattila::material_id::View);
  module::composite_form.store(form);
}

// A frame's draws in one form into a new light buffer: `between` after the draw it is asked for (its index).
Texture RunFrame(const Scene& scene, const std::vector<Sun>& suns, int form, DXGI_FORMAT format, const std::function<void(size_t)>& between = {}) {
  std::vector<Float4> start(size_t{scene.width} * scene.height, Float4{0.5f, 0.25f, 0.125f, 1.f});
  Texture light = Make(scene.width, scene.height, format, ALL_BINDS);
  constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
  context->ClearRenderTargetView(light.rtv.Get(), START.data());
  // The scene's trace belongs to this light too: another format would make the module's textures anew, black (Prepare).
  module::runtime.objects.light_desc.Format = format;
  module::runtime.objects.light_view_format = format;
  SetForm(&light, form);
  twattila::material_id::Update();
  SetFrame(scene, light);
  for (size_t index = 0; index < suns.size(); ++index) {
    DrawSun(scene, light, suns[index]);
    if (between) between(index);
  }
  End();
  return light;
}

bool Covered(const Sun& sun, uint8_t stencil) {
  return module::StencilPasses({.read_mask = sun.read_mask, .function = static_cast<uint32_t>(sun.function), .reference = sun.reference}, stencil);
}

struct Distance {
  double most = 0;       // steps
  double mean = 0;       // signed, second - first
  size_t alpha_off = 0;
  size_t uncovered_off = 0;
  double added_share = 0;  // the added light / the game's under it
  std::array<double, 3> kept_first = {};
  std::array<double, 3> kept_second = {};
};

// Two fp16 pictures: `game` the frame without any added light, `added` the fp32 light alone.
Distance Compare(const std::vector<Half4>& first, const std::vector<Half4>& second, const std::vector<Half4>& game, const std::vector<Float4>& added) {
  Distance distance;
  size_t lit = 0;
  double under = 0;
  std::array<double, 3> all = {};
  for (size_t index = 0; index < first.size(); ++index) {
    distance.alpha_off += (Un(first[index][3]) != 1.f || Un(second[index][3]) != 1.f) ? 1 : 0;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double a = Un(first[index][channel]);
      const double b = Un(second[index][channel]);
      if (added[index][channel] > 0.f) {
        const double steps = (b - a) / Step(std::max(first[index][channel], second[index][channel]));
        distance.most = std::max(distance.most, std::abs(steps));
        distance.mean += steps;
        ++lit;
        all[channel] += added[index][channel];
        under += Un(game[index][channel]);
        distance.kept_first[channel] += a - Un(game[index][channel]);
        distance.kept_second[channel] += b - Un(game[index][channel]);
      } else {
        distance.uncovered_off += (first[index][channel] != second[index][channel]) ? 1 : 0;
      }
    }
  }
  distance.mean /= static_cast<double>(std::max<size_t>(lit, 1));
  distance.added_share = (all[0] + all[1] + all[2]) / under;
  for (size_t channel = 0; channel < 3; ++channel) {
    distance.kept_first[channel] /= all[channel];
    distance.kept_second[channel] /= all[channel];
  }
  return distance;
}

std::string Text(const char* format, auto... values) {
  std::array<char, 512> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

double Correlation(const std::vector<Float4>& light, UINT width, UINT height) {
  double sum = 0;
  double squares = 0;
  double products = 0;
  size_t count = 0;
  for (UINT y = 0; y < height / 3; ++y) {
    for (UINT x = 0; x + 1 < width; ++x) {
      sum += light[size_t{y} * width + x][1];
      ++count;
    }
  }
  const double mean = sum / static_cast<double>(count);
  for (UINT y = 0; y < height / 3; ++y) {
    for (UINT x = 0; x + 1 < width; ++x) {
      const double a = light[size_t{y} * width + x][1] - mean;
      squares += a * a;
      products += a * (light[size_t{y} * width + x + 1][1] - mean);
    }
  }
  return products / squares;
}

constexpr Sun ALL = {.reference = 0, .read_mask = 0, .function = D3D11_COMPARISON_ALWAYS, .black = true};

// ---- 1. The apply's one texel ----
void OneTexel() {
  struct Route {
    const char* name;
    bool reconstructing;
    bool nrd;
    bool rays;
    bool denoise;
    bool direct;
  };
  constexpr std::array ROUTES = {Route{"Ray Reconstruction", true, false, true, false, true}, Route{"NRD, the rays' bounce", false, true, true, false, true},
                                 Route{"our Denoiser", false, false, false, true, true}, Route{"no denoiser", false, false, true, false, false},
                                 Route{"NRD on, not the rays' bounce", false, true, false, false, false}};
  auto& bridge = twattila::dlaa_bridge::bridge;
  for (const bool directional : {false, true}) {
    for (const bool plain : {true, false}) {
      if (directional && plain) continue;
      const Scene scene = MakeScene({.width = 1024, .height = 768, .directional = directional, .plain_surface = plain});
      for (const Route& route : ROUTES) {
        bridge.reconstructing = route.reconstructing;
        bridge.nrd_bounce = route.nrd;
        module::runtime.objects.traced_rays = route.rays;
        module::runtime.denoise = route.denoise;
        for (const auto& [form, skin] : {std::pair{module::FORM_PER_DRAW, false}, std::pair{module::FORM_COMPOSITE, false},
                                         std::pair{module::FORM_PER_DRAW, true}, std::pair{module::FORM_COMPOSITE, true}}) {
          Sun sun = ALL;
          sun.rule = skin ? 1.f : 0.f;
          sun.share = !plain && form == module::FORM_PER_DRAW;
          const auto light = Read<Float4>(RunFrame(scene, {sun}, form, DXGI_FORMAT_R32G32B32A32_FLOAT).texture.Get());
          const std::string where = Text("%s, %s, %s%s", route.name, form == module::FORM_COMPOSITE ? "composite" : "per draw", skin ? "skin" : "standard",
                                         directional ? ", Directional" : "");
          if (plain) {
            const double correlation = Correlation(light, scene.width, scene.height);
            Bar(1, route.direct ? std::abs(correlation) <= 0.01 : correlation >= 0.3, Text("%s: neighbours' correlation %.4f", where.c_str(), correlation));
            continue;
          }
          if (!route.direct) continue;
          // The reference over the same inputs.
          Texture expected = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
          SetFrame(scene, expected);
          context->OMSetRenderTargets(1, expected.rtv.GetAddressOf(), nullptr);
          const auto& objects = module::runtime.objects;
          const auto& sh = (route.denoise ? objects.denoised_sh : objects.history_sh[objects.history_index]);
          std::array<ID3D11ShaderResourceView*, 18> views = {};
          views[1] = (route.denoise ? objects.denoised : objects.history[objects.history_index]).srv.Get();
          for (size_t channel = 0; channel < 3; ++channel) views[2 + channel] = scene.gbuffer[channel].srv.Get();
          views[5] = scene.depth_view.Get();
          views[7] = objects.prepared_geometry.srv.Get();
          views[12] = sun.share ? scene.share.srv.Get() : nullptr;
          views[16] = sh.direction.srv.Get();
          views[17] = sh.zonal.srv.Get();
          context->PSSetShaderResources(40, 18, views.data());
          const std::array<ID3D11Buffer*, 2> constants = {scene.camera.Get(), objects.constants.Get()};
          context->PSSetConstantBuffers(11, 2, constants.data());
          context->PSSetShader(shaders.references[skin ? 1 : 0].Get(), nullptr, 0);
          context->Draw(3, 0);
          const auto truth = Read<Float4>(expected.texture.Get());
          size_t off = 0;
          size_t gained = 0;
          size_t apart = 0;
          double most = 0;
          double gain_most = 0;  // the bar's; the light against itself (told) has no meaning where a gain cancels to about 0
          const auto bounce_texels = Read<Half4>((route.denoise ? objects.denoised : objects.history[objects.history_index]).texture.Get());
          for (size_t index = 0; index < truth.size(); ++index) {
            for (size_t channel = 0; channel < 3; ++channel) {
              off += (truth[index][channel] != light[index][channel]) ? 1 : 0;
              const double difference = std::abs(double{truth[index][channel]} - light[index][channel]) / std::max(double{truth[index][channel]}, 1e-4);
              most = std::max(most, difference);
              apart += difference > 1e-4 ? 1 : 0;
              if (truth[index][channel] == 0.f) {
                gain_most = std::max(gain_most, light[index][channel] / 4e-5);  // a gain of 0, over the least light the scene has (0.004 x 0.02 x 0.85 x 0.6)
              } else {
                gain_most = std::max(gain_most, std::abs(double{truth[index][channel]} - light[index][channel]) / truth[index][channel] * truth[index][3]);
              }
            }
            gained += (directional ? truth[index][3] != 1.f : (truth[index][1] > 0.f && bounce_texels[index][1] != 0)) ? 1 : 0;
          }
          if (directional) {
            Bar(1, gain_most <= 1e-4 && gained * 2 >= truth.size(),
                Text("%s: %.2e off one texel's gain at most (the light %.2e of itself, %zu channels beyond 1e-4), %zu of %zu pixels gained", where.c_str(),
                     gain_most, most, apart, gained, truth.size()));
          } else {
            Bar(1, off == 0 && gained == truth.size(), Text("%s: %zu of %zu channels off colour x texel x strength%s", where.c_str(), off, truth.size() * 3, sun.share ? " x share" : ""));
          }
        }
      }
    }
  }
  // Under a denoiser, but not this frame's bounce.
  bridge.reconstructing = true;
  bridge.nrd_bounce = false;
  for (const bool held : {true, false}) {
    const Scene scene = MakeScene({.width = 1024, .height = 768, .plain_surface = true});
    auto& objects = module::runtime.objects;
    if (held) {
      objects.held_frame = module::runtime.frame;
      objects.history_index ^= 1;
    } else {
      objects.traced_frame = module::runtime.frame - 1;
    }
    for (const int form : {module::FORM_PER_DRAW, module::FORM_COMPOSITE}) {
      const double correlation = Correlation(Read<Float4>(RunFrame(scene, {ALL}, form, DXGI_FORMAT_R32G32B32A32_FLOAT).texture.Get()), scene.width, scene.height);
      Bar(1, correlation >= 0.3, Text("Ray Reconstruction, %s, %s: neighbours' correlation %.4f", held ? "a held frame's bounce" : "the frame before's bounce",
                                      form == module::FORM_COMPOSITE ? "composite" : "per draw", correlation));
    }
  }
  bridge.reconstructing = false;
}

// ---- 2-4. The composite against the per-draw apply ----
void Forms() {
  struct Case {
    const char* name;
    std::vector<Sun> suns;
    bool split = false;  // a copy between the two draws
  };
  const std::vector<Case> cases = {{"slm", {SLM}}, {"skinlm", {SKINLM}}, {"slm + skinlm", {SLM, SKINLM}}, {"slm | skinlm", {SLM, SKINLM}, true}};
  double furthest = 0;
  size_t runs = 0;
  bool planes = true;
  bool coverage = true;
  bool writes = true;
  bool kept = true;
  Distance worst;
  std::array<double, 2> means = {1.0, -1.0};
  double least_kept = 1.0;
  std::array<double, 2> faint = {1.0, 0.0};
  for (const float render_share : {1.f, 0.67f, 0.5f}) {
    for (const UINT scale : {1u, 2u}) {
      for (const bool directional : {false, true}) {
        for (const float bounce_most : {1.f, 0.35f}) {
          const Scene scene = MakeScene({.render_share = render_share, .scale = scale, .directional = directional, .bounce = bounce_most});
          for (const bool denoise : {false, true}) {
            module::runtime.denoise = denoise;
            for (const Case& one : cases) {
              ++runs;
              const std::string where = Text("%s, share %.2f, scale %u%s%s%s", one.name, render_share, scale, directional ? ", Directional" : "",
                                             denoise ? ", Denoiser" : "", bounce_most < 1.f ? ", faint" : "");
              const auto split = [&](size_t index) {
                if (one.split && index == 0) End();
              };
              std::vector<Sun> black = one.suns;
              for (Sun& sun : black) sun.black = true;
              composites = 0;
              const Texture added = RunFrame(scene, black, module::FORM_COMPOSITE, DXGI_FORMAT_R32G32B32A32_FLOAT, split);
              const int wanted = one.split ? 2 : 1;
              if (composites != wanted) {
                Bar(7, false, Text("%s: %d composites, not %d", where.c_str(), composites, wanted));
              }
              const auto by_composite = Read<Float4>(added.texture.Get());
              // material_id: the stencil byte over the view.
              const auto plane = Read<uint8_t>([] {
                ComPtr<ID3D11Resource> resource;
                twattila::material_id::View()->GetResource(&resource);
                ComPtr<ID3D11Texture2D> texture;
                resource.As(&texture);
                return texture;
              }().Get());
              for (UINT y = 0; y < scene.view_height; ++y) {
                for (UINT x = 0; x < scene.view_width; ++x) {
                  planes = planes && plane[size_t{y} * scene.width + x] == scene.stencil[size_t{y} * scene.width + x];
                }
              }
              const auto per_draw = Read<Float4>(RunFrame(scene, black, module::FORM_TWIN, DXGI_FORMAT_R32G32B32A32_FLOAT, split).texture.Get());
              constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
              size_t lit = 0;
              std::vector<Float4> light_alone(per_draw.size());
              for (size_t index = 0; index < per_draw.size(); ++index) {
                const size_t x = index % scene.width;
                const bool in_view = x < scene.view_width && index / scene.width < scene.view_height;
                const bool drawn = in_view && std::ranges::any_of(one.suns, [&](const Sun& sun) { return Covered(sun, scene.stencil[index]); });
                for (size_t channel = 0; channel < 3; ++channel) {
                  const float base = drawn ? 0.f : START[channel];
                  if ((by_composite[index][channel] != base) != (per_draw[index][channel] != base)) {
                    coverage = false;
                  }
                  if (!drawn) continue;
                  lit += by_composite[index][channel] > 0.f ? 1 : 0;
                  light_alone[index][channel] = per_draw[index][channel];
                  furthest = std::max(furthest, std::abs(double{by_composite[index][channel]} - per_draw[index][channel]) / std::max(double{per_draw[index][channel]}, 1e-6));
                }
              }
              if (lit == 0) coverage = false;

              const auto twin = Read<Half4>(RunFrame(scene, one.suns, module::FORM_TWIN, DXGI_FORMAT_R16G16B16A16_FLOAT, split).texture.Get());
              const auto composite = Read<Half4>(RunFrame(scene, one.suns, module::FORM_COMPOSITE, DXGI_FORMAT_R16G16B16A16_FLOAT, split).texture.Get());
              const float strength = std::exchange(module::runtime.settings.strength, 1e-30f);
              const auto game = Read<Half4>(RunFrame(scene, one.suns, module::FORM_TWIN, DXGI_FORMAT_R16G16B16A16_FLOAT, split).texture.Get());
              module::runtime.settings.strength = strength;
              const Distance distance = Compare(twin, composite, game, light_alone);
              const bool good = distance.most <= 1.0 && distance.mean >= -0.6 && distance.mean <= 0.1 && distance.uncovered_off == 0 && distance.alpha_off == 0;
              if (!good) {
                std::printf("  %s: %.2f steps at most, mean %.3f, %zu uncovered channels off, %zu alphas off 1\n", where.c_str(), distance.most, distance.mean,
                            distance.uncovered_off, distance.alpha_off);
              }
              writes = writes && good;
              worst.most = std::max(worst.most, distance.most);
              means = {std::min(means[0], distance.mean), std::max(means[1], distance.mean)};
              for (size_t channel = 0; channel < 3; ++channel) {
                least_kept = std::min({least_kept, distance.kept_first[channel], distance.kept_second[channel]});
              }
              kept = least_kept >= 0.95;
              if (bounce_most < 1.f) faint = {std::min(faint[0], distance.added_share), std::max(faint[1], distance.added_share)};
            }
          }
        }
      }
    }
  }
  Bar(2, planes, Text("material_id is the stencil byte in %zu runs", runs));
  Bar(3, coverage, Text("the lit pixels are the same set in %zu runs (the added light %.2e apart at most)", runs, furthest));
  Bar(4, writes, Text("composite against per draw in the twin: %.2f steps at most, means %.3f to %.3f", worst.most, means[0], means[1]));
  Bar(4, kept && faint[0] >= 0.01 && faint[1] <= 0.03,
      Text("the kept share of the added light: %.4f at least (the faint case adds %.2f %% to %.2f %%)", least_kept, faint[0] * 100.0, faint[1] * 100.0));
}

// ---- 5. The next command's state ----
struct State {
  std::array<std::array<ID3D11ShaderResourceView*, 128>, 6> views = {};
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  std::array<ID3D11UnorderedAccessView*, 64> output_writes = {};
  std::array<ID3D11UnorderedAccessView*, 64> compute_writes = {};
  ID3D11ComputeShader* compute = nullptr;
  std::array<ID3D11Buffer*, 14> compute_constants = {};
  ID3D11Predicate* predicate = nullptr;
  BOOL predicate_value = FALSE;
  bool operator==(const State&) const = default;
};

// The pointers alone (the scene holds each object).
State Now(UINT first_write) {
  State state;
  const auto drop = [](auto& slots) {
    for (auto* object : slots) {
      if (object != nullptr) object->Release();
    }
  };
  for (size_t stage = 0; stage < module::STAGE_VIEWS.size(); ++stage) {
    (context.Get()->*module::STAGE_VIEWS[stage].get)(0, 128, state.views[stage].data());
    drop(state.views[stage]);
  }
  context->OMGetRenderTargets(8, state.targets.data(), &state.depth);
  drop(state.targets);
  if (state.depth != nullptr) state.depth->Release();
  const UINT slots = twattila::UavSlots(context.Get());
  context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, first_write, slots - first_write, state.output_writes.data());
  drop(state.output_writes);
  context->CSGetUnorderedAccessViews(0, slots, state.compute_writes.data());
  drop(state.compute_writes);
  context->CSGetShader(&state.compute, nullptr, nullptr);
  if (state.compute != nullptr) state.compute->Release();
  context->CSGetConstantBuffers(0, 14, state.compute_constants.data());
  drop(state.compute_constants);
  context->GetPredication(&state.predicate, &state.predicate_value);
  if (state.predicate != nullptr) state.predicate->Release();
  return state;
}

ComPtr<ID3D11Predicate> SkippingPredicate() {
  // An occlusion predicate no pixel passed: with FALSE the commands under it are skipped.
  const D3D11_QUERY_DESC desc = {D3D11_QUERY_OCCLUSION_PREDICATE, 0};
  ComPtr<ID3D11Predicate> predicate;
  Need(SUCCEEDED(device->CreatePredicate(&desc, &predicate)), "a predicate");
  context->Begin(predicate.Get());
  context->End(predicate.Get());
  BOOL passed = TRUE;
  while (context->GetData(predicate.Get(), &passed, sizeof(passed), 0) == S_FALSE) SwitchToThread();
  Need(passed == FALSE, "a predicate that skips");
  return predicate;
}

void NextCommand() {
  const Scene scene = MakeScene({});
  const std::vector<Sun> suns = {SLM, SKINLM};
  const auto expected = Read<Half4>(RunFrame(scene, suns, module::FORM_COMPOSITE, DXGI_FORMAT_R16G16B16A16_FLOAT).texture.Get());
  Texture target = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  Texture write = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  Texture other = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  const auto draw_reader = [&](ID3D11PixelShader* shader) {
    context->OMSetDepthStencilState(nullptr, 0);
    context->RSSetState(nullptr);
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
  };
  const auto same_view = [&](const std::vector<Half4>& picture) {
    size_t off = 0;
    for (UINT y = 0; y < scene.view_height; ++y) {
      for (UINT x = 0; x < scene.view_width; ++x) off += (picture[size_t{y} * scene.width + x] != expected[size_t{y} * scene.width + x]) ? 1 : 0;
    }
    return off;
  };
  struct Next {
    const char* name;
    std::function<void(const Texture& light)> bind;
    std::function<size_t(const Texture& light)> run;  // pixels off what it must see
    UINT first_write = 1;
  };
  ID3D11DepthStencilView* const no_depth = nullptr;
  const std::vector<Next> nexts = {
      {"the water refraction (the light at PS t1, no depth view)",
       [&](const Texture& light) {
         context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), no_depth);
         context->PSSetShaderResources(1, 1, light.srv.GetAddressOf());
       },
       [&](const Texture&) {
         draw_reader(shaders.read1.Get());
         return same_view(Read<Half4>(target.texture.Get()));
       }},
      {"the water (the G-buffer as targets 0-2, the light 3)",
       [&](const Texture& light) {
         ID3D11ShaderResourceView* const none[4] = {};
         context->PSSetShaderResources(0, 4, none);
         ID3D11RenderTargetView* const targets[] = {scene.gbuffer[0].rtv.Get(), scene.gbuffer[1].rtv.Get(), scene.gbuffer[2].rtv.Get(), light.rtv.Get()};
         context->OMSetRenderTargets(4, targets, scene.dsv.Get());
       },
       [&](const Texture& light) { return same_view(Read<Half4>(light.texture.Get())); }},
      {"a point light (the light the target, the depth channel at PS t3)", [&](const Texture&) {},
       [&](const Texture& light) { return same_view(Read<Half4>(light.texture.Get())); }},
      {"the reflections (the light at PS t6, the depth at t8)",
       [&](const Texture& light) {
         context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), no_depth);
         context->PSSetShaderResources(6, 1, light.srv.GetAddressOf());
         context->PSSetShaderResources(8, 1, scene.depth_view.GetAddressOf());
         context->VSSetShaderResources(2, 1, light.srv.GetAddressOf());
       },
       [&](const Texture&) {
         draw_reader(shaders.read6.Get());
         return same_view(Read<Half4>(target.texture.Get()));
       }},
      {"a dispatch (the light at CS t3, writes at u2 and u5)",
       [&](const Texture& light) {
         context->OMSetRenderTargets(0, nullptr, nullptr);
         context->CSSetShaderResources(3, 1, light.srv.GetAddressOf());
         context->CSSetShaderResources(41, 1, scene.share.srv.GetAddressOf());
         context->CSSetUnorderedAccessViews(2, 1, write.uav.GetAddressOf(), nullptr);
         context->CSSetUnorderedAccessViews(5, 1, other.uav.GetAddressOf(), nullptr);
         context->CSSetShader(shaders.read3.Get(), nullptr, 0);
         context->CSSetConstantBuffers(11, 1, scene.camera.GetAddressOf());
       },
       [&](const Texture&) {
         context->Dispatch((scene.view_width + 7) / 8, (scene.view_height + 7) / 8, 1);
         return same_view(Read<Half4>(write.texture.Get()));
       }},
      {"a dispatch that writes the light at u3",
       [&](const Texture& light) {
         context->OMSetRenderTargets(0, nullptr, nullptr);
         context->CSSetUnorderedAccessViews(3, 1, light.uav.GetAddressOf(), nullptr);
       },
       [&](const Texture& light) { return same_view(Read<Half4>(light.texture.Get())); }},
      {"a target with output writes from slot 1",
       [&](const Texture& light) {
         ID3D11UnorderedAccessView* const writes[] = {write.uav.Get(), other.uav.Get()};
         context->OMSetRenderTargetsAndUnorderedAccessViews(1, light.rtv.GetAddressOf(), scene.dsv.Get(), 1, 2, writes, nullptr);
       },
       [&](const Texture& light) { return same_view(Read<Half4>(light.texture.Get())); }},
  };
  for (const Next& next : nexts) {
    Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
    context->ClearRenderTargetView(light.rtv.Get(), START.data());
    SetForm(&light, module::FORM_COMPOSITE);
    SetFrame(scene, light);
    for (const Sun& sun : suns) DrawSun(scene, light, sun);
    next.bind(light);
    const State before = Now(next.first_write);
    const bool ran = End();
    const State after = Now(next.first_write);
    const size_t off = next.run(light);
    Bar(5, ran && before == after && off == 0, Text("%s: its state %s, %zu pixels off", next.name, before == after ? "as before" : "CHANGED", off));
  }
  // material_id's own pass: the same.
  {
    Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    SetFrame(scene, light);
    context->PSSetShaderResources(3, 1, scene.depth_view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, write.uav.GetAddressOf(), nullptr);
    twattila::material_id::Update();
    const State before = Now(1);
    const bool wrote = twattila::material_id::Write(context.Get(), device.Get(), scene.depth_view.Get(), {scene.view_width, scene.view_height});
    Bar(2, wrote && before == Now(1), "material_id's pass leaves the state as it was");
  }
  // A predicate that skips: before the first draw (the game's sun draws run by themselves first, as the picture under it), after the last.
  for (const bool from_start : {true, false}) {
    Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    const auto predicate = SkippingPredicate();
    constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
    context->ClearRenderTargetView(light.rtv.Get(), START.data());
    if (from_start) {
      // The sun draws' own light first, so the skipped ones leave the picture they would have drawn.
      SetForm(nullptr, module::FORM_PER_DRAW);
      SetFrame(scene, light);
      const float strength = std::exchange(module::runtime.settings.strength, 0.f);
      for (const Sun& sun : suns) DrawSun(scene, light, sun);
      module::runtime.settings.strength = strength;
    }
    twattila::material_id::Update();
    module::runtime.objects.run_camera.Reset();
    SetForm(&light, module::FORM_COMPOSITE);
    SetFrame(scene, light);
    if (from_start) context->SetPredication(predicate.Get(), FALSE);
    for (const Sun& sun : suns) DrawSun(scene, light, sun);
    if (!from_start) context->SetPredication(predicate.Get(), FALSE);
    const bool ran = End();
    context->OMSetDepthStencilState(nullptr, 0);
    context->PSSetShader(shaders.colour.Get(), nullptr, 0);
    context->Draw(3, 0);  // the game's, skipped
    const size_t off = same_view(Read<Half4>(light.texture.Get()));
    context->SetPredication(nullptr, FALSE);
    Bar(5, ran && off == 0, Text("a predicate that skips, set %s: %zu pixels off", from_start ? "before the run" : "after its last draw", off));
  }
}

// ---- 6. The order and the camera ----
void OrderAndCamera() {
  const Scene scene = MakeScene({.scale = 2});
  const std::vector<Sun> suns = {SLM, SKINLM};
  const auto expected = Read<Half4>(RunFrame(scene, suns, module::FORM_COMPOSITE, DXGI_FORMAT_R16G16B16A16_FLOAT).texture.Get());
  Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  const auto start = [&] {
    constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
    context->ClearRenderTargetView(light.rtv.Get(), START.data());
    SetForm(&light, module::FORM_COMPOSITE);
    SetFrame(scene, light);
  };
  std::vector<float> other_camera = scene.camera_values;
  other_camera[20 * 4 + 3] = 2.f;
  const auto put_camera = [&](const std::vector<float>& values) {
    context->UpdateSubresource(scene.camera.Get(), 0, nullptr, values.data(), 0, 0);
    bounce::CameraUploaded(scene.camera.Get());
  };

  // A command whose own callback copies the light: OnRunEnd, command-wide, runs before it (command_action.hpp).
  start();
  for (const Sun& sun : suns) DrawSun(scene, light, sun);
  put_camera(other_camera);
  action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
  module::runtime.draws = {};
  module::OnRunEnd(command);
  Texture copy = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  context->CopyResource(copy.texture.Get(), light.texture.Get());
  put_camera(scene.camera_values);
  Bar(6, Read<Half4>(copy.texture.Get()) == expected, "the next command's own copy holds the composite's light, the camera written after the run changes nothing");

  // The camera's constants written inside the run: the second draw does not join, both draws' light is right.
  start();
  composites = 0;
  DrawSun(scene, light, SLM);
  put_camera(other_camera);
  DrawSun(scene, light, SKINLM);
  End();
  const auto two_cameras = Read<Half4>(light.texture.Get());
  put_camera(scene.camera_values);
  const auto per_draw = Read<Half4>(RunFrame(scene, suns, module::FORM_TWIN, DXGI_FORMAT_R16G16B16A16_FLOAT, [&](size_t index) {
                                      if (index == 0) put_camera(other_camera);
                                    }).texture.Get());
  put_camera(scene.camera_values);
  double most = 0;
  for (size_t index = 0; index < per_draw.size(); ++index) {
    for (size_t channel = 0; channel < 3; ++channel) {
      most = std::max(most, std::abs(double{Un(per_draw[index][channel])} - Un(two_cameras[index][channel])) / Step(std::max(per_draw[index][channel], two_cameras[index][channel])));
    }
  }
  Bar(6, most <= 1.0, Text("the camera written inside a run: %.2f steps from the per-draw frame", most));

  // A copy command as the add-on's events see it: InstallRunEnds first, then the resource upgrade's callback, which makes the
  // copy itself and ends the event (resource_upgrade.hpp OnCopyResource).
  using CopyResource = reshade::addon_event_traits<reshade::addon_event::copy_resource>::decl;
  SetEnvironmentVariableA("RENODX_TW_COMPOSITE", "2");
  bounce::InstallRunEnds();
  const bool taken = module::composite_form.load() == module::FORM_COMPOSITE;
  const CopyResource upgrade = [](reshade::api::command_list*, reshade::api::resource from, reshade::api::resource to) {
    context->CopyResource(reinterpret_cast<ID3D11Resource*>(to.handle), reinterpret_cast<ID3D11Resource*>(from.handle));
    return true;
  };
  reshade::register_event<reshade::addon_event::copy_resource>(upgrade);
  start();
  for (const Sun& sun : suns) DrawSun(scene, light, sun);
  bool copied = false;
  for (void* listener : listeners[reshade::addon_event::copy_resource]) {
    copied = reinterpret_cast<CopyResource>(listener)(&commands, {reinterpret_cast<uint64_t>(light.texture.Get())}, {reinterpret_cast<uint64_t>(copy.texture.Get())});
    if (copied) break;
  }
  Bar(6, taken && copied && Read<Half4>(copy.texture.Get()) == expected, "a copy the resource upgrade makes in its own callback holds the composite's light");
  End();
  reshade::unregister_event<reshade::addon_event::copy_resource>(upgrade);
  listeners.clear();  // InstallRunEnds' own, the run ends and the light's
  module::composite_form.store(module::FORM_PER_DRAW);
  SetEnvironmentVariableA("RENODX_TW_COMPOSITE", nullptr);
  bounce::InstallRunEnds();
  Bar(6, module::composite_form.load() == module::FORM_COMPOSITE && !listeners[reshade::addon_event::copy_resource].empty(),
      "without RENODX_TW_COMPOSITE: the composite, with its run ends");
  listeners.clear();  // InstallRunEnds' own, the run ends and the light's
  module::composite_form.store(module::FORM_PER_DRAW);
  SetEnvironmentVariableA("RENODX_TW_COMPOSITE", "0");
  bounce::InstallRunEnds();
  Bar(6, module::composite_form.load() == module::FORM_PER_DRAW && listeners[reshade::addon_event::copy_resource].empty(),
      "RENODX_TW_COMPOSITE 0: per draw, without run ends");
  SetEnvironmentVariableA("RENODX_TW_COMPOSITE", nullptr);
  renodx::utils::resource::upgrade::shared.RegisterModule();
  bounce::InstallRunEnds();
  Bar(6, module::composite_form.load() == module::FORM_PER_DRAW && listeners[reshade::addon_event::copy_resource].empty(),
      "the run ends installed after the resource upgrade: per draw");
}

// ---- 7. What ends a run ----
template <reshade::addon_event Event, typename... Arguments>
void FireEvent(Arguments... arguments) {
  module::RunEndEvent<typename reshade::addon_event_traits<Event>::decl>::On(&commands, arguments...);
}

void Ends() {
  using reshade::addon_event;
  const Scene scene = MakeScene({});
  const auto expected = Read<Half4>(RunFrame(scene, {SLM, SKINLM}, module::FORM_COMPOSITE, DXGI_FORMAT_R16G16B16A16_FLOAT).texture.Get());
  const auto command = [](auto arguments, std::span<const bounce::SunDraw> draws) {
    action::CommandContext<decltype(arguments)> context_ = {.cmd_list = &commands, .arguments = arguments};
    module::runtime.draws = draws;
    module::OnRunEnd(context_);
  };
  // The bound shader's hash is 0 here (the mock tracks none): a row of hash 0 makes the draw a sun draw.
  static constexpr std::array HASHLESS = {bounce::SunDraw{.shader_hash = 0u}};
  const std::vector<std::pair<const char*, std::function<void()>>> endings = {
      {"a draw", [&] { command(action::DrawArguments{}, {}); }},
      {"an indexed draw", [&] { command(action::DrawIndexedArguments{}, {}); }},
      {"a dispatch", [&] { command(action::DispatchArguments{}, HASHLESS); }},
      {"an indirect command", [&] { command(action::IndirectArguments{}, HASHLESS); }},
      {"a sun draw of another view",
       [&] {
         twattila::frame_history::render_width = scene.view_width + 1;
         command(action::DrawArguments{}, HASHLESS);
         twattila::frame_history::render_width = scene.view_width;
       }},
      {"copy_resource", [] { FireEvent<addon_event::copy_resource>(reshade::api::resource{}, reshade::api::resource{}); }},
      {"clear_render_target_view",
       [] { FireEvent<addon_event::clear_render_target_view>(reshade::api::resource_view{}, static_cast<const float*>(nullptr), 0u, static_cast<const reshade::api::rect*>(nullptr)); }},
      {"clear_depth_stencil_view",
       [] {
         FireEvent<addon_event::clear_depth_stencil_view>(reshade::api::resource_view{}, static_cast<const float*>(nullptr), static_cast<const uint8_t*>(nullptr), 0u,
                                                          static_cast<const reshade::api::rect*>(nullptr));
       }},
      {"generate_mipmaps", [] { FireEvent<addon_event::generate_mipmaps>(reshade::api::resource_view{}); }},
      {"execute_secondary_command_list", [] { FireEvent<addon_event::execute_secondary_command_list>(static_cast<reshade::api::command_list*>(nullptr)); }},
      {"resolve_texture_region",
       [] {
         FireEvent<addon_event::resolve_texture_region>(reshade::api::resource{}, 0u, static_cast<const reshade::api::subresource_box*>(nullptr), reshade::api::resource{}, 0u, 0u, 0u,
                                                        0u, reshade::api::format::unknown);
       }},
      {"copy_texture_region",
       [] {
         FireEvent<addon_event::copy_texture_region>(reshade::api::resource{}, 0u, static_cast<const reshade::api::subresource_box*>(nullptr), reshade::api::resource{}, 0u,
                                                     static_cast<const reshade::api::subresource_box*>(nullptr), reshade::api::filter_mode{});
       }},
  };
  for (const auto& [name, end] : endings) {
    Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
    context->ClearRenderTargetView(light.rtv.Get(), START.data());
    SetForm(&light, module::FORM_COMPOSITE);
    SetFrame(scene, light);
    DrawSun(scene, light, SLM);
    command(action::DrawArguments{}, HASHLESS);
    const bool goes_on = module::run_pending.load();
    DrawSun(scene, light, SKINLM);
    end();
    const auto once = Read<Half4>(light.texture.Get());
    end();
    Bar(7, goes_on && once == expected && Read<Half4>(light.texture.Get()) == expected && !module::run_pending.load(),
        Text("%s ends the run once, a sun draw does not", name));
  }

  // Draws that cannot join.
  std::vector<float> other = scene.camera_values;
  other[20 * 4 + 3] = 0.5f;
  const auto other_camera = Constants(other.data(), static_cast<UINT>(other.size() * 4));
  std::vector<Sun> nine;
  for (UINT reference = 1; reference <= 9; ++reference) nine.push_back({.reference = reference, .read_mask = 0xFF});
  const std::vector<std::tuple<const char*, std::vector<Sun>, double>> frames = {
      {"nine draws", nine, 1.0},
      {"an overlapping stencil value", {SLM, {.reference = 1, .read_mask = 1}, SKINLM}, 1.0},
      {"an overlap in the third draw", {SLM, SKINLM, {.reference = 0, .read_mask = 0, .function = D3D11_COMPARISON_ALWAYS}}, 1.0},
      {"two stencil tests, nothing culled", {SLM, {.reference = 3, .two_faces = true}, {.reference = 2}}, 1.0},
      {"another camera", {SLM, {.reference = 3, .camera = other_camera.Get()}, {.reference = 2}}, 1.0},
      {"a blend over the run's light", {SLM, {.reference = 1, .blends = true}, SKINLM}, 2.0},
      {"a depth test", {SLM, {.reference = 3, .tests_depth = true}, {.reference = 2}}, 1.0},
      {"a scissor", {SLM, {.reference = 3, .scissor = true}, {.reference = 2}}, 1.0},
      {"the game's share on the second draw", {SLM, FOLIAGE}, 1.0},
      {"the game's share on the first draw", {FOLIAGE, SLM}, 1.0},
  };
  for (const auto& [name, suns, steps] : frames) {
    const auto wanted = Read<Half4>(RunFrame(scene, suns, module::FORM_TWIN, DXGI_FORMAT_R16G16B16A16_FLOAT).texture.Get());
    const auto got = Read<Half4>(RunFrame(scene, suns, module::FORM_COMPOSITE, DXGI_FORMAT_R16G16B16A16_FLOAT).texture.Get());
    double most = 0;
    size_t off = 0;
    for (size_t index = 0; index < wanted.size(); ++index) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const double apart = std::abs(double{Un(wanted[index][channel])} - Un(got[index][channel])) / Step(std::max(wanted[index][channel], got[index][channel]));
        most = std::max(most, apart);
        off += apart > steps ? 1 : 0;
      }
    }
    Bar(7, off == 0, Text("%s: %.2f steps from the per-draw frame at most", name, most));
  }
  // No stencil read this frame, no twin: per draw, the bounce is there.
  for (const bool no_twin : {true, false}) {
    const auto wanted = Read<Half4>(RunFrame(scene, {SLM, SKINLM}, module::FORM_TWIN, DXGI_FORMAT_R16G16B16A16_FLOAT).texture.Get());
    Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    constexpr Float4 START = {0.5f, 0.25f, 0.125f, 1.f};
    context->ClearRenderTargetView(light.rtv.Get(), START.data());
    SetForm(no_twin ? nullptr : &light, module::FORM_COMPOSITE);
    if (!no_twin) module::material_id_of.store([]() -> ID3D11ShaderResourceView* { return nullptr; });
    SetFrame(scene, light);
    DrawSun(scene, light, SLM);
    DrawSun(scene, light, SKINLM);
    const bool ran = End();
    Bar(7, !ran && Read<Half4>(light.texture.Get()) == wanted, no_twin ? "no twin: per draw, bit for bit" : "no stencil read: per draw, bit for bit");
  }
}

// ---- 8. The light buffer's twin ----
void Twin() {
  namespace resource = renodx::utils::resource;
  constexpr UINT WIDTH = 64;
  constexpr UINT HEIGHT = 40;
  auto& runtime = module::runtime;
  resource::view_filter.RegisterModule();
  resource::shared.RegisterModule();
  std::vector<Float4> texels(size_t{WIDTH} * HEIGHT);
  for (Float4& texel : texels) texel = {Uniform(0.f, 8.f), Uniform(0.f, 8.f), Uniform(0.f, 8.f), 1.f};
  const Texture source = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), 16);
  const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  const Texture clone = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  context->ClearState();
  const D3D11_VIEWPORT viewport = {0.f, 0.f, WIDTH, HEIGHT, 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
  context->PSSetShader(shaders.sun.Get(), nullptr, 0);
  context->PSSetShaderResources(10, 1, source.srv.GetAddressOf());
  context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  const auto as_float = [&](const Texture& texture) {
    Texture wide = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
    context->OMSetRenderTargets(1, wide.rtv.GetAddressOf(), nullptr);
    context->PSSetShader(shaders.read1.Get(), nullptr, 0);
    context->PSSetShaderResources(1, 1, texture.srv.GetAddressOf());
    context->Draw(3, 0);
    return Read<Float4>(wide.texture.Get());
  };
  const auto before = as_float(light);
  const auto lines = [] { return std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("the light buffer stays") != std::string::npos; }); };

  runtime.twin = {};
  resource::UpsertResourceInfo({reinterpret_cast<uint64_t>(light.texture.Get())}, [&](resource::ResourceInfo* info, bool) {
    info->device = &mock_device;
    info->resource = {reinterpret_cast<uint64_t>(light.texture.Get())};
  });
  module::SwitchTwin(context.Get(), device.Get(), light.texture.Get());
  Bar(8, runtime.twin.refused && lines() == 1, "no upgrade rule: refused, one line");
  runtime.twin = {};

  static resource::ResourceUpgradeInfo rule = {
      .old_format = reshade::api::format::r11g11b10_float, .new_format = reshade::api::format::r16g16b16a16_float, .use_resource_view_cloning = true, .use_resource_view_hot_swap = true};
  rule.usage_set = 0;
  const auto handle = [](auto* object) { return reinterpret_cast<uint64_t>(object); };
  resource::UpsertResourceInfo({handle(light.texture.Get())}, [&](resource::ResourceInfo* info, bool) {
    info->device = &mock_device;
    info->resource = {handle(light.texture.Get())};
    info->clone_target = &rule;
    info->clone = {handle(clone.texture.Get())};
    info->resource_view_handles.insert(handle(light.srv.Get()));
    info->resource_view_handles.insert(handle(light.rtv.Get()));
  });
  const auto track = [&](uint64_t view, uint64_t cloned) {
    resource::UpsertResourceViewInfo({view}, [&](resource::ResourceViewInfo* info, bool) {
      info->device = &mock_device;
      info->view = {view};
      info->original_resource = {handle(light.texture.Get())};
      info->clone_target = &rule;
      info->clone = {cloned};
    });
  };
  track(handle(light.srv.Get()), handle(clone.srv.Get()));
  track(handle(light.rtv.Get()), handle(clone.rtv.Get()));
  module::SwitchTwin(context.Get(), device.Get(), light.texture.Get());
  Bar(8, runtime.twin.refused, "a rule without unordered access: refused");
  runtime.twin = {};
  rule.usage_set = static_cast<uint32_t>(reshade::api::resource_usage::unordered_access);
  {
    reshade::api::blend_desc blend = {};
    blend.blend_enable[0] = true;
    blend.source_color_blend_factor[0] = reshade::api::blend_factor::one;
    blend.dest_color_blend_factor[0] = reshade::api::blend_factor::one;
    const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::blend_state, 1, &blend};
    module::OnInitPipeline(&mock_device, {}, 1, &subobject, {});
    const bool plain = module::alpha_reader.load() == nullptr;
    blend.dest_color_blend_factor[0] = reshade::api::blend_factor::dest_alpha;
    module::OnInitPipeline(&mock_device, {}, 1, &subobject, {});
    module::SwitchTwin(context.Get(), device.Get(), light.texture.Get());
    Bar(8, plain && module::alpha_reader.load() == &mock_device && runtime.twin.refused, "a blend that reads the target's alpha: refused; an additive one is not such a blend");
    module::alpha_reader.store(nullptr);
    runtime.twin = {};
  }
  // Read by a stage, then a target (D3D11 lets it be one of them at a time): each its own switch, the clone off between them.
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->VSSetShaderResources(7, 1, light.srv.GetAddressOf());
  module::SwitchTwin(context.Get(), device.Get(), light.texture.Get());
  ComPtr<ID3D11ShaderResourceView> view;
  context->VSGetShaderResources(7, 1, &view);
  module::TakeTwinBack(false);
  runtime.twin = {};
  ID3D11ShaderResourceView* const nothing = nullptr;
  context->VSSetShaderResources(7, 1, &nothing);
  context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), nullptr);
  module::SwitchTwin(context.Get(), device.Get(), light.texture.Get());
  ComPtr<ID3D11RenderTargetView> target;
  context->OMGetRenderTargets(1, &target, nullptr);
  Bar(8, !runtime.twin.refused && module::TwinOf(clone.texture.Get()) != nullptr && module::TwinOf(light.texture.Get()) == nullptr,
      "with a rule the clone is the light's twin");
  Bar(8, target == clone.rtv && view == clone.srv, "the target and the slot that held the game's buffer hold the clone's views");
  context->OMSetRenderTargets(0, nullptr, nullptr);
  const auto after = as_float(clone);
  Bar(8, after == before, "the clone holds the light bit for bit, alpha 1");
  // The clone's state as the resource upgrade has it for the buffer and its two views.
  const auto clone_on = [&] {
    int on = 0;
    resource::GetResourceInfo({handle(light.texture.Get())}, [&](const resource::ResourceInfo& info) { on += info.clone_enabled ? 1 : 0; });
    for (const uint64_t one : {handle(light.srv.Get()), handle(light.rtv.Get())}) {
      resource::GetResourceViewInfo({one}, [&](const resource::ResourceViewInfo& info) { on += info.clone_enabled ? 1 : 0; });
    }
    return on;
  };
  // Whether PS slot 5 and target 1 of the twin's reader and the light's target hold the game's own views (bound as the clone's).
  Texture other_target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  const auto bind_clone = [&](bool as_target) {
    context->ClearState();
    if (as_target) {
      ID3D11RenderTargetView* const targets[] = {other_target.rtv.Get(), clone.rtv.Get()};
      context->OMSetRenderTargets(2, targets, nullptr);
    } else {
      context->GSSetShaderResources(5, 1, clone.srv.GetAddressOf());
    }
  };
  const auto holds_game = [&](bool as_target) {
    std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
    context->OMGetRenderTargets(1, &targets[0], nullptr);
    std::array<ID3D11RenderTargetView*, 2> both = {};
    context->OMGetRenderTargets(2, both.data(), nullptr);
    for (ID3D11RenderTargetView* one : both) {
      if (one != nullptr) one->Release();
    }
    ComPtr<ID3D11ShaderResourceView> read;
    context->GSGetShaderResources(5, 1, &read);
    return as_target ? (both[0] == other_target.rtv.Get() && both[1] == light.rtv.Get()) : (read == light.srv);
  };
  // A present: `seen` the game's own light buffer the frame's sun draws went to.
  const auto present = [&](ID3D11Texture2D* seen) {
    module::seen_light.light = seen;
    module::seen_light.device = device;
    bounce::Update(nullptr, {});
  };
  constexpr Float4 LATER = {2.5f, 0.375f, 6.f, 1.f};
  const auto all = [](const std::vector<Float4>& picture, const Float4& value) { return std::ranges::all_of(picture, [&](const Float4& texel) { return texel == value; }); };
  const auto read_again = [&](const Texture& texture) {
    context->ClearState();
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
    return as_float(texture);
  };

  Bar(8, clone_on() == 3, "the clone is on for the buffer and its views");
  // Its draws stay in the game's own buffer all the same: refused, not switched again at every present; its light its own.
  context->ClearRenderTargetView(clone.rtv.Get(), LATER.data());
  bind_clone(false);
  present(light.texture.Get());
  Bar(8, runtime.twin.refused && !runtime.twin.texture && clone_on() == 0 && holds_game(false), "the game's draws stayed in the old buffer: refused, the clone off, the slot the game's");
  Bar(8, read_again(light) == before, "its own light stays as the game's draws left it");
  const auto refusals = lines();
  present(light.texture.Get());
  Bar(8, runtime.twin.refused && lines() == refusals, "refused for this buffer: not asked again, no second line");

  // A resize: asked anew, the twin on again.
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  bounce::OnDestroySwapchain(&swapchain, true);
  present(light.texture.Get());
  Bar(8, !runtime.twin.refused && runtime.twin.texture == clone.texture && clone_on() == 3, "a refusal does not outlive a resize");
  Bar(8, !module::takes_runs.load(), "the Light Bounce off: its sun draws are not asked for the lighting models");
  bounce::Update(&swapchain, {.strength = 1.f});
  Bar(8, module::takes_runs.load() && runtime.twin.texture == clone.texture, "the Light Bounce on and the clone there: they are");
  present(nullptr);

  // A blend that reads the target's alpha, made after the switch: the twin back at the next present, its light with it.
  for (const bool as_target : {true, false}) {
    context->ClearRenderTargetView(clone.rtv.Get(), LATER.data());
    bind_clone(as_target);
    reshade::api::blend_desc blend = {};
    blend.blend_enable[0] = true;
    blend.source_color_blend_factor[0] = reshade::api::blend_factor::one_minus_dest_alpha;
    const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::blend_state, 1, &blend};
    module::OnInitPipeline(&mock_device, {}, 1, &subobject, {});
    present(nullptr);
    const bool back = holds_game(as_target);
    Bar(8, runtime.twin.refused && !runtime.twin.texture && clone_on() == 0 && back,
        Text("a blend that reads alpha made after the switch: the clone off, the %s the game's", as_target ? "target" : "slot"));
    Bar(8, all(read_again(light), LATER), "the game's buffer holds the twin's light bit for bit");
    // A lost device takes the blend and the refusal with it.
    bounce::OnDestroyDevice(&mock_device);
    Bar(8, module::alpha_reader.load() == nullptr && !runtime.twin.refused, "a lost device leaves no refusal and no note of its blends");
    present(light.texture.Get());
    Bar(8, runtime.twin.texture == clone.texture && clone_on() == 3, "the clone goes on again after it");
  }

  // The references of ours to the textures: none after a resize or a lost device, the twin on and a run pending.
  const auto references = [&] {
    std::array<ULONG, 2> counts = {};
    for (size_t index = 0; index < 2; ++index) {
      ID3D11Texture2D* texture = (index == 0 ? light : clone).texture.Get();
      texture->AddRef();
      counts[index] = texture->Release();
    }
    return counts;
  };
  const Scene scene = MakeScene({.width = WIDTH, .height = HEIGHT});
  for (const bool lost : {false, true}) {
    context->ClearState();
    bounce::OnDestroySwapchain(&swapchain, true);
    const auto without = references();
    present(light.texture.Get());
    runtime.objects.device = device;
    context->ClearState();
    twattila::material_id::Update();
    twattila::material_id::Write(context.Get(), device.Get(), scene.depth_view.Get(), {scene.view_width, scene.view_height});
    runtime.run = {.context = context, .light = clone.texture, .light_write = runtime.twin.write};
    module::run_pending.store(true);
    const auto with = references();
    if (lost) {
      bounce::OnDestroyDevice(&mock_device);
      twattila::material_id::OnDestroyDevice(device.Get());
    } else {
      bounce::OnDestroySwapchain(&swapchain, true);
    }
    Bar(8, with[1] > without[1] && references() == without && !runtime.twin.texture && !runtime.twin.refused && !runtime.run.context && !module::run_pending.load()
               && !twattila::material_id::state.depth,
        lost ? "a lost device leaves no twin, run or material plane, and no reference" : "a resize leaves no twin, run or material plane, and no reference");
    if (!lost) Bar(8, clone_on() == 0, "a buffer the game keeps over a resize is in its own format again");
    module::DropRun();  // a planted fault's: the next cases draw nothing with it
  }

  // The torches' light alone: the present after it makes the twin, one in per-draw form or into the twin itself asks for none.
  for (const int form : {module::FORM_PER_DRAW, module::FORM_COMPOSITE}) {
    context->ClearState();
    bounce::OnDestroySwapchain(&swapchain, true);
    runtime.objects = {};
    context->ClearRenderTargetView(light.rtv.Get(), LATER.data());
    const int before_form = module::composite_form.exchange(form);
    context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), nullptr);
    bounce::TorchesJoinLight(context.Get());
    const bool asked = form == module::FORM_COMPOSITE;
    const bool told = module::twin_coming.load();
    bounce::Update(nullptr, {});
    Bar(8, told == asked && !module::twin_coming.load(), "a twin that comes is told from the light's draw to the present");
    ComPtr<ID3D11RenderTargetView> bound;
    context->OMGetRenderTargets(1, &bound, nullptr);
    Bar(8, (runtime.twin.texture == clone.texture) == asked && !runtime.twin.refused && !runtime.objects.device && !module::seen_light.device
               && bound == (asked ? clone.rtv : light.rtv) && all(read_again(asked ? clone : light), LATER),
        asked ? "the Light Bounce off, the torches' light: the twin on, with the light" : "per draw: the torches ask for no twin");
    context->OMSetRenderTargets(1, clone.rtv.GetAddressOf(), nullptr);
    bounce::TorchesJoinLight(context.Get());
    Bar(8, module::seen_light.light == nullptr && !module::twin_coming.load(), "torches into the twin: nothing new asked");
    if (asked) {
      const module::LightTwin twin = std::exchange(runtime.twin, {.original = light.texture.Get(), .refused = true});
      module::refused_light.store(light.texture.Get());  // as SwitchTwin leaves it
      context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), nullptr);
      bounce::TorchesJoinLight(context.Get());
      Bar(8, !module::twin_coming.load(), "a refused light buffer: no twin to wait for");
      runtime.twin = twin;
      module::seen_light.light = nullptr;
      module::seen_light.device.Reset();
      module::refused_light.store(nullptr);
    }
    module::composite_form.store(before_form);
  }
  context->ClearState();
  bounce::OnDestroySwapchain(&swapchain, true);

  // A new light buffer beside a refusal and beside a twin of the last one.
  const Texture next_light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  const Texture next_clone = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  context->ClearRenderTargetView(next_light.rtv.Get(), LATER.data());
  resource::UpsertResourceInfo({handle(next_light.texture.Get())}, [&](resource::ResourceInfo* info, bool) {
    info->device = &mock_device;
    info->resource = {handle(next_light.texture.Get())};
    info->clone_target = &rule;
    info->clone = {handle(next_clone.texture.Get())};
  });
  for (const bool refused : {true, false}) {
    if (refused) {
      runtime.twin = {.original = light.texture.Get(), .refused = true};
      module::refused_light.store(light.texture.Get());
    } else {
      present(light.texture.Get());
    }
    present(next_light.texture.Get());
    Bar(8, runtime.twin.texture == next_clone.texture && !runtime.twin.refused && all(read_again(next_clone), LATER),
        refused ? "a new light buffer after a refused one: its twin on, with its light" : "a new light buffer after one with a twin: its twin on, with its light");
    context->ClearState();
    bounce::OnDestroySwapchain(&swapchain, true);
  }
  // A buffer the game let go between its last draw and the present: no refusal.
  resource::UpdateResourceInfo({handle(next_light.texture.Get())}, [](resource::ResourceInfo* info) { info->destroyed = true; });
  present(next_light.texture.Get());
  Bar(8, !runtime.twin.refused && !runtime.twin.texture, "a buffer already let go at the present: nothing refused");
  // The same with its entry gone, as the add-on's use_resource_erase leaves it: nothing asks that address.
  resource::shared.data->resource_infos.erase(handle(next_light.texture.Get()));
  const auto before_gone = lines();
  present(next_light.texture.Get());
  Bar(8, !runtime.twin.refused && !runtime.twin.texture && module::refused_light.load() == nullptr && lines() == before_gone,
      "a buffer let go at the present, its entry gone too: not looked at, nothing refused");
}

}  // namespace

// The scene's camera with a projection of its own: positions (ndc.xy, 1) / w at w = 0.2 depth + 0.1, so the identity with w = z.
std::vector<float> ProjectingCamera(const Scene& scene) {
  std::vector<float> camera = scene.camera_values;
  camera[9 * 4 + 0] = 1.f;
  camera[10 * 4 + 1] = 1.f;
  camera[12 * 4 + 2] = 1.f;
  for (size_t index = 0; index < 4; ++index) camera[(13 + index) * 4 + index] = 1.f;
  return camera;
}

// ---- 11. Multi-Bounce's light in the prepare ----
void Prepared() {
  const Scene scene = MakeScene({.width = 1024, .height = 768});
  auto& objects = module::runtime.objects;
  // The last frame's bounce: one value, at every surface's own distance, so any blend of its texels is that value.
  constexpr Float4 LAST = {0.5f, 0.25f, 2.f};
  auto last = Read<Half4>(objects.history[objects.history_index].texture.Get());
  for (Half4& texel : last) {
    for (size_t channel = 0; channel < 3; ++channel) texel[channel] = packed::XMConvertFloatToHalf(LAST[channel]);
  }
  context->UpdateSubresource(objects.history[objects.history_index].texture.Get(), 0, nullptr, last.data(), scene.width * 8, 0);
  // The last frame's camera, this one's.
  const std::vector<float> camera = ProjectingCamera(scene);
  objects.previous_camera = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  const auto current = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  module::runtime.settings.bounces = 1.f;
  module::runtime.settings.radius = 1.f;
  module::runtime.settings.units_per_metre = 1.f;
  module::runtime.settings.steps = 2.f;
  module::runtime.settings.slices = 1.f;
  objects.traced_frame = module::runtime.frame - 1;
  Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  SetForm(&light, module::FORM_PER_DRAW);
  twattila::material_id::state = {};
  SetFrame(scene, light);
  Sun sun = ALL;
  sun.standard = true;
  sun.camera = current.Get();
  DrawSun(scene, light, sun);
  Texture wide = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
  ComPtr<ID3D11ShaderResourceView> prepared;
  Need(SUCCEEDED(device->CreateShaderResourceView(objects.prepared_light.texture.Get(), nullptr, &prepared)), "the prepared light");
  SetFrame(scene, wide);
  context->OMSetRenderTargets(1, wide.rtv.GetAddressOf(), nullptr);
  context->PSSetShader(shaders.read1.Get(), nullptr, 0);
  context->PSSetShaderResources(1, 1, prepared.GetAddressOf());
  context->Draw(3, 0);
  const auto got = Read<Float4>(wide.texture.Get());
  const auto colours = Read<std::array<uint8_t, 4>>(scene.gbuffer[1].texture.Get());
  std::array<size_t, 2> right = {};
  std::array<size_t, 2> pixels = {};
  std::array<size_t, 2> other = {};
  for (size_t index = 0; index < got.size(); ++index) {
    const size_t model = (scene.stencil[index] & 3) == 3 ? 1 : 0;
    std::array<double, 2> furthest = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      const double colour = colours[index][channel] / 255.0;
      const std::array<double, 2> wanted = {colour * colour * (1.0 - colours[index][3] / 255.0) * LAST[channel], colour * LAST[channel]};
      for (size_t rule = 0; rule < 2; ++rule) furthest[rule] = std::max(furthest[rule], std::abs(got[index][channel] - wanted[rule]) / std::max(wanted[rule], 1e-3));
    }
    ++pixels[model];
    right[model] += furthest[model] <= 0.032 ? 1 : 0;
    other[model] += furthest[1 - model] <= 0.032 ? 1 : 0;
  }
  // The prepared light is R11G11B10_FLOAT: within 3.2 % (its 10-bit channel's largest step).
  Bar(11, pixels[1] > 1000 && right[0] == pixels[0] && right[1] == pixels[1],
      Text("the prepare takes each pixel's own model: %zu of %zu standard, %zu of %zu skin pixels hold colour x the last bounce (the other model's fits %zu, %zu)",
           right[0], pixels[0], right[1], pixels[1], other[0], other[1]));
  Bar(11, twattila::material_id::state.stencil && !twattila::material_id::state.uav, "the prepare reads the game's stencil, no copy of it");
  module::runtime.settings.bounces = 0.f;
}

// ---- 14, 19. The samples' planes ----
using Words = std::array<uint32_t, 2>;

std::vector<Words> LevelOf(const module::PreparedTarget& target, UINT level) {
  D3D11_TEXTURE2D_DESC desc;
  target.texture->GetDesc(&desc);
  const UINT width = std::max(1u, desc.Width >> level);
  const UINT height = std::max(1u, desc.Height >> level);
  const Texture one = Make(width, height, desc.Format, D3D11_BIND_SHADER_RESOURCE);
  context->CopySubresourceRegion(one.texture.Get(), 0, 0, 0, 0, target.texture.Get(), level, nullptr);
  return Read<Words>(one.texture.Get());
}

// The levels under `first` (the prepared geometry's) by light_bounce_levels' rule, one of the four texels above, in turns: the module makes
// the planes' alone.
std::vector<std::vector<Words>> LevelsFrom(std::vector<Words> first) {
  const auto& objects = module::runtime.objects;
  const auto& settings = module::runtime.settings;
  D3D11_TEXTURE2D_DESC desc;
  objects.prepared_geometry.texture->GetDesc(&desc);
  std::vector<std::vector<Words>> levels = {std::move(first)};
  for (UINT level = 1; level < objects.prepared_levels; ++level) {
    const UINT above_width = std::max(1u, desc.Width >> (level - 1));
    const UINT last_x = std::min(above_width, ((static_cast<UINT>(settings.region_width) - 1) >> (level - 1)) + 1) - 1;
    const UINT last_y = std::min(std::max(1u, desc.Height >> (level - 1)), ((static_cast<UINT>(settings.region_height) - 1) >> (level - 1)) + 1) - 1;
    const UINT level_width = std::max(1u, desc.Width >> level);
    std::vector<Words> words(size_t{level_width} * std::max(1u, desc.Height >> level));
    for (size_t index = 0; index < words.size(); ++index) {
      const auto x = static_cast<UINT>(index % level_width);
      const auto y = static_cast<UINT>(index / level_width);
      words[index] = levels.back()[(size_t{std::min((y * 2) + (x & 1), last_y)} * above_width) + std::min((x * 2) + (y & 1), last_x)];
    }
    levels.push_back(std::move(words));
  }
  return levels;
}

// A camera with a reach on screen.
ComPtr<ID3D11Buffer> ReachingCamera(const Scene& scene) {
  std::vector<float> camera = scene.camera_values;
  camera[6 * 4 + 1] = 1.f;
  return Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
}

// The game's first standard draw of a frame, the module's trace after it.
std::vector<Half4> TraceFrame(const Scene& scene, const Texture& light, ID3D11Buffer* camera, float radius, float slices, bool backface) {
  auto& runtime = module::runtime;
  ++runtime.frame;
  runtime.settings.radius = radius;
  runtime.settings.units_per_metre = 1.f;
  runtime.settings.thickness = 0.1f;
  runtime.settings.steps = 16.f;
  runtime.settings.slices = slices;
  runtime.settings.frame = 5.f;
  runtime.settings.backface = backface ? 1.f : 0.f;
  twattila::material_id::state = {};
  SetForm(&light, module::FORM_PER_DRAW);
  SetFrame(scene, light);
  Sun sun = ALL;
  sun.standard = true;
  sun.black = false;
  sun.camera = camera;
  DrawSun(scene, light, sun);
  return Read<Half4>(runtime.objects.traced.texture.Get());
}

void Faces() {
  const Scene scene = MakeScene({.width = 1024, .height = 768, .scale = 2});
  auto& runtime = module::runtime;
  auto& objects = runtime.objects;
  const auto current = ReachingCamera(scene);
  const Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  // The module's trace shader over its own prepared light, a sample's geometry at t47, the texel's own at t48.
  const auto drawn = [&](const module::PreparedTarget& samples, const module::PreparedTarget& own) {
    D3D11_TEXTURE2D_DESC desc;
    objects.traced.texture->GetDesc(&desc);
    const Texture target = Make(desc.Width, desc.Height, desc.Format, ALL_BINDS);
    SetFrame(scene, target);
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    const D3D11_VIEWPORT viewport = {0.f, 0.f, runtime.settings.region_width, runtime.settings.region_height, 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    const std::array<ID3D11ShaderResourceView*, 3> views = {objects.prepared_light.srv.Get(), samples.srv.Get(), own.srv.Get()};
    context->PSSetShaderResources(module::VIEWS_SLOT + module::PREPARED_VIEW, 3, views.data());
    const std::array<ID3D11Buffer*, 2> constants = {current.Get(), objects.constants.Get()};
    context->PSSetConstantBuffers(module::CONSTANTS_SLOT + module::CAMERA_CONSTANTS, 2, constants.data());
    context->PSSetShader(objects.trace.Get(), nullptr, 0);
    context->Draw(3, 0);
    const auto texels = Read<Half4>(target.texture.Get());
    context->ClearState();
    return texels;
  };
  const auto differ = [&](const std::vector<Half4>& one, const std::vector<Half4>& other) {
    size_t count = 0;
    for (size_t index = 0; index < one.size(); ++index) count += one[index] != other[index] ? 1 : 0;
    return count;
  };
  const auto lit = [](const std::vector<Half4>& texels) { return std::ranges::count_if(texels, [](const Half4& texel) { return Un(texel[0]) > 0.f; }); };

  const auto off = TraceFrame(scene, light, current.Get(), 1.f, 1.f, false);
  if (objects.prepared_planes.texture == nullptr) {
    Bar(14, false, "off: no planes made");
    return;
  }
  const auto geometry_levels = LevelsFrom(LevelOf(objects.prepared_geometry, 0));
  const size_t off_apart = differ(off, drawn(objects.prepared_planes, objects.prepared_geometry));
  Bar(14, off_apart == 0 && lit(off) * 2 > static_cast<ptrdiff_t>(off.size()),
      Text("off: %zu texels off the trace on the planes with the geometry's own normals, %zd of %zu lit", off_apart, static_cast<size_t>(lit(off)), off.size()));

  const auto on = TraceFrame(scene, light, current.Get(), 1.f, 1.f, true);
  size_t depths_apart = 0;
  size_t flat = 0;
  size_t right = 0;
  const auto planes = LevelOf(objects.prepared_planes, 0);
  for (UINT level = 0; level < objects.prepared_levels; ++level) {
    const auto words = LevelOf(objects.prepared_planes, level);
    for (size_t index = 0; index < words.size(); ++index) depths_apart += words[index][0] != geometry_levels[level][index][0] ? 1 : 0;
  }
  const UINT width = (scene.width + 1) / 2;
  const auto position = [&](double x, double y) {
    // MakeScene's surface: depth 0.5 + 0.0001 x, its step after the first third of the rows.
    const double w = 1.0 / (0.2 * (0.5 + 0.0001 * x + (y > scene.height / 3 ? 0.1 : 0.0)) + 0.1);
    return std::array<double, 3>{((x + 0.5) / scene.view_width * 2.0 - 1.0) * w, ((y + 0.5) / scene.view_height * -2.0 + 1.0) * w, w};
  };
  for (size_t index = 0; index < planes.size(); ++index) {
    const double x = static_cast<double>((index % width) * 2);
    const double y = static_cast<double>((index / width) * 2);
    if (x < 8 || y < 8 || x + 8 >= scene.view_width || y + 8 >= scene.view_height || std::abs(y - scene.height / 3) < 8) continue;
    const auto middle = position(x, y);
    const auto across = position(x + 4, y);
    const auto down = position(x, y + 4);
    std::array<double, 3> normal;
    for (size_t axis = 0; axis < 3; ++axis) {
      const size_t second = (axis + 1) % 3;
      const size_t third = (axis + 2) % 3;
      normal[axis] = (across[second] - middle[second]) * (down[third] - middle[third]) - (across[third] - middle[third]) * (down[second] - middle[second]);
    }
    const double length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    const double side = (normal[0] * middle[0] + normal[1] * middle[1] + normal[2] * middle[2]) > 0 ? -1.0 : 1.0;  // toward the camera
    std::array<double, 3> read = {(planes[index][1] & 0xFFFF) / 65535.0 * 2 - 1, (planes[index][1] >> 16) / 65535.0 * 2 - 1};
    read[2] = 1 - std::abs(read[0]) - std::abs(read[1]);
    const double fold = std::max(-read[2], 0.0);
    for (size_t axis = 0; axis < 2; ++axis) read[axis] += read[axis] >= 0 ? -fold : fold;
    const double read_length = std::sqrt(read[0] * read[0] + read[1] * read[1] + read[2] * read[2]);
    double apart = 0;
    for (size_t axis = 0; axis < 3; ++axis) apart = std::max(apart, std::abs(read[axis] / read_length - side * normal[axis] / length));
    ++flat;
    right += apart <= 0.01 ? 1 : 0;
  }
  Bar(14, depths_apart == 0 && flat > 100000 && right == flat,
      Text("the planes: %zu depths of all levels apart from the geometry's; %zu of %zu flat texels hold the surface's own plane", depths_apart, right, flat));
  size_t far_lit = 0;
  size_t far_texels = 0;
  for (size_t index = 0; index < on.size(); ++index) {
    if ((index / width) * 2 + 8 >= scene.height / 3) continue;
    ++far_texels;
    far_lit += Un(on[index][0]) > 0.f ? 1 : 0;
  }
  Bar(14, far_texels > 10000 && far_lit == 0,
      Text("on: %zu of %zu texels of the farther part get light (its own front and the nearer part's back give none)", far_lit, far_texels));
  const size_t apart = differ(on, drawn(objects.prepared_planes, objects.prepared_geometry));
  const size_t both_planes = differ(on, drawn(objects.prepared_planes, objects.prepared_planes));
  Bar(14, apart == 0 && both_planes > 0, Text("on: %zu texels off the trace on the planes with the geometry's own normals (%zu with the planes' at t48 too)", apart, both_planes));
  runtime.settings.backface = 0.f;
}

// ---- 19. Plants light from both sides ----
constexpr const char* FOUR_SAMPLES = R"(
Texture2D<float4> t_from[4] : register(t0);  // the G-buffer's channels, its depth
void main(float4 position : SV_Position, out float4 o0 : SV_Target0, out float4 o1 : SV_Target1, out float4 o2 : SV_Target2, out float depth : SV_Depth) {
  o0 = t_from[0].Load(int3(position.xy, 0));
  o1 = t_from[1].Load(int3(position.xy, 0));
  o2 = t_from[2].Load(int3(position.xy, 0));
  depth = t_from[3].Load(int3(position.xy, 0)).x;
}
)";
Texture SampledTexture(const Scene& scene, DXGI_FORMAT format, UINT bind) {
  const D3D11_TEXTURE2D_DESC desc = {scene.width, scene.height, 1, 1, format, {4, 0}, D3D11_USAGE_DEFAULT, bind | D3D11_BIND_SHADER_RESOURCE, 0, 0};
  Texture made;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture)), "a texture with samples");
  if (bind == D3D11_BIND_RENDER_TARGET) {
    Need(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))
             && SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv)),
         "its views");
  }
  return made;
}
// The same surfaces (MARKED_STENCILS' columns) as the game's MSAA draws them; the stencil a column at a time.
Scene FourSamples(const Scene& single) {
  Scene four = single;
  std::array<ID3D11RenderTargetView*, 3> targets = {};
  for (size_t channel = 0; channel < four.gbuffer.size(); ++channel) {
    four.gbuffer[channel] = SampledTexture(single, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    targets[channel] = four.gbuffer[channel].rtv.Get();
  }
  four.depth = SampledTexture(single, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL);
  D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_DSV_DIMENSION_TEXTURE2DMS, 0, {{0}}};
  ComPtr<ID3D11DepthStencilView> written;
  Need(SUCCEEDED(device->CreateDepthStencilView(four.depth.texture.Get(), &dsv, &written)), "the depth view it is drawn by");
  dsv.Flags = D3D11_DSV_READ_ONLY_DEPTH;
  Need(SUCCEEDED(device->CreateDepthStencilView(four.depth.texture.Get(), &dsv, four.dsv.ReleaseAndGetAddressOf())), "the depth view of the sun draws");
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS};
  Need(SUCCEEDED(device->CreateShaderResourceView(four.depth.texture.Get(), &srv, four.depth_view.ReleaseAndGetAddressOf())), "the depth channel");
  D3D11_DEPTH_STENCIL_DESC writes = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS,
                                     .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF};
  writes.FrontFace = {D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
  writes.BackFace = writes.FrontFace;
  ComPtr<ID3D11DepthStencilState> writes_state;
  Need(SUCCEEDED(device->CreateDepthStencilState(&writes, &writes_state)), "a stencil state");
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
  context->PSSetShader(Pixel(FOUR_SAMPLES, "main").Get(), nullptr, 0);
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), written.Get());
  const std::array<ID3D11ShaderResourceView*, 4> from = {single.gbuffer[0].srv.Get(), single.gbuffer[1].srv.Get(), single.gbuffer[2].srv.Get(), single.depth_view.Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(from.size()), from.data());
  const UINT column_width = single.width / static_cast<UINT>(MARKED_STENCILS.size());
  for (UINT column = 0; column < MARKED_STENCILS.size(); ++column) {
    const D3D11_VIEWPORT viewport = {static_cast<float>(column * column_width), 0.f, static_cast<float>(column_width), static_cast<float>(single.height), 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetDepthStencilState(writes_state.Get(), MARKED_STENCILS[column]);
    context->Draw(3, 0);
  }
  return four;
}
void Plants() {
  const Scene single = MakeScene({.width = 1024, .height = 768, .scale = 2, .stencils = MARKED_STENCILS});
  const Scene four = FourSamples(single);
  const UINT column_width = single.width / static_cast<UINT>(MARKED_STENCILS.size());
  const auto camera = ReachingCamera(single);
  const auto& objects = module::runtime.objects;
  for (const Scene* const scene : {&single, &four}) {
    const int count = scene == &four ? 4 : 1;
    const Texture light = (scene == &four ? SampledTexture(single, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET)
                                          : Make(scene->width, scene->height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS));
    for (const bool backface : {false, true}) {
      // 0.4 m: at most 17 texels here.
      const auto traced = TraceFrame(*scene, light, camera.Get(), 0.4f, 4.f, backface);
      if (objects.prepared_planes.texture == nullptr) {
        Bar(19, false, Text("%d sample(s): no planes made", count));
        return;
      }
      const UINT width = scene->width / 2;
      auto first = LevelOf(objects.prepared_geometry, 0);
      size_t made_apart = 0;
      for (size_t index = 0; index < first.size(); ++index) {
        const uint8_t stencil = scene->stencil[((index / width) * 2 * scene->width) + ((index % width) * 2)];
        made_apart += (first[index][0] & 0x80000000u) != 0 ? 1 : 0;
        first[index][0] |= (stencil == 0x11 || stencil == 0x51) ? 0x80000000u : 0u;
      }
      const auto wanted = LevelsFrom(std::move(first));
      size_t apart = 0;
      size_t signs = 0;
      for (UINT level = 0; level < objects.prepared_levels; ++level) {
        const auto words = LevelOf(objects.prepared_planes, level);
        for (size_t index = 0; index < words.size(); ++index) {
          apart += words[index][0] != wanted[level][index][0] ? 1 : 0;
          signs += (words[index][0] & 0x80000000u) != 0 ? 1 : 0;
        }
      }
      Bar(19, apart == 0 && made_apart == 0 && signs > 10000,
          Text("%d sample(s), Back-Face Rejection %s: %zu depth words of %u levels apart from the geometry's with the sign under 0x11 and 0x51 (%zu signs, %zu in the "
               "geometry itself)",
               count, backface ? "on" : "off", apart, objects.prepared_levels, signs, made_apart));
      if (!backface) continue;
      std::array<size_t, MARKED_STENCILS.size()> lit = {};       // 4 to 12 texels from the nearer part, 20 from the next column
      std::array<size_t, MARKED_STENCILS.size()> lit_anywhere = {};
      size_t judged = 0;
      for (size_t index = 0; index < traced.size(); ++index) {
        const size_t row = (index / width) * 2;
        const size_t column = (index % width) * 2 / column_width;
        const size_t across = index % (column_width / 2);
        if (row + 8 >= scene->height / 3 || across < 20 || across + 20 >= column_width / 2) continue;
        const size_t light_here = Un(traced[index][0]) > 0.f ? 1 : 0;
        lit_anywhere[column] += light_here;
        if (row + 24 < scene->height / 3) continue;
        lit[column] += light_here;
        judged += column == 0 ? 1 : 0;
      }
      bool right = judged == 192;
      std::string told;
      for (size_t column = 0; column < MARKED_STENCILS.size(); ++column) {
        const bool plant = MARKED_STENCILS[column] == 0x11 || MARKED_STENCILS[column] == 0x51;
        const size_t forecast = (MARKED_STENCILS[column] == 0x11 ? 138 : 150);
        right = right && (plant ? (lit[column] * 10 >= judged * 4 && lit[column] + 28 >= forecast && lit[column] <= forecast + 28) : lit_anywhere[column] == 0);
        told += Text(" 0x%02X %zu", MARKED_STENCILS[column], plant ? lit[column] : lit_anywhere[column]);
      }
      Bar(19, right, Text("%d sample(s): texels of the farther part with light, of %zu near the step under a plant's mark (138 and 150 +- 28), of all under another:%s", count, judged, told.c_str()));
    }
  }
  // The marks over a picture with holes: 3 of 10 pixels are the sky.
  const Scene open = MakeScene({.width = 1024, .height = 768, .scale = 2, .sky = true, .stencils = MARKED_STENCILS});
  TraceFrame(open, Make(open.width, open.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS), ReachingCamera(open).Get(), 0.4f, 4.f, true);
  const auto planes = LevelOf(objects.prepared_planes, 0);
  const auto depths = Read<uint32_t>(open.depth.texture.Get());
  std::array<size_t, 2> marked = {};  // under a plant's mark: surfaces, sky
  std::array<size_t, 2> wrong = {};
  for (size_t index = 0; index < planes.size(); ++index) {
    const size_t pixel = ((index / (open.width / 2)) * 2 * open.width) + ((index % (open.width / 2)) * 2);
    if (open.stencil[pixel] != 0x11 && open.stencil[pixel] != 0x51) continue;
    const bool sky = (depths[pixel] & 0xFFFFFFu) == 0xFFFFFFu;
    ++marked[sky ? 1 : 0];
    wrong[sky ? 1 : 0] += (sky ? planes[index][0] == std::bit_cast<uint32_t>(1.f) : (planes[index][0] & 0x80000000u) != 0) ? 0 : 1;
  }
  Bar(19, marked[0] > 10000 && marked[1] > 10000 && wrong[0] == 0 && wrong[1] == 0,
      Text("under a plant's mark: %zu of %zu surfaces without the sign, %zu of %zu sky texels without the sky's own value", wrong[0], marked[0], wrong[1], marked[1]));
  module::runtime.settings.backface = 0.f;
}

// ---- 26. The bounce's colour with the game's MSAA ----
constexpr const char* AVERAGE = R"(
Texture2DMS<float4, 4> t_samples : register(t0);
float4 main(float4 position : SV_Position) : SV_Target0 {
  float4 sum = 0.f;
  for (uint index = 0; index < 4; ++index) sum += t_samples.Load(int2(position.xy), index);
  return sum * 0.25f;
}
)";
void SampledColour() {
  constexpr size_t DRAWS = 8;
  Scene scene = FourSamples(MakeScene({.stencils = MARKED_STENCILS}));
  auto& runtime = module::runtime;
  std::vector<Float4> light(size_t{scene.width} * scene.height);
  for (Float4& texel : light) texel = {std::exp2(Uniform(-6.f, 3.f)), std::exp2(Uniform(-6.f, 3.f)), std::exp2(Uniform(-6.f, 3.f)), 1.f};
  scene.pattern = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, light.data(), 16);
  std::vector<Sun> suns(DRAWS, Sun{.reference = 0, .read_mask = 0, .function = D3D11_COMPARISON_ALWAYS, .blends = true, .black = true});
  suns[0].blends = false;
  suns[0].black = false;
  const auto average = Pixel(AVERAGE, "main");
  const float strength = runtime.settings.strength;
  // A frame's resolved light: by the game's own resolve, fp32 (no resolve asked of the GPU) by the shader above.
  const auto frame = [&](DXGI_FORMAT format, float bounce_strength) {
    runtime.settings.strength = bounce_strength;
    runtime.objects.light_desc.SampleDesc.Count = 4;
    runtime.objects.light_desc.Format = format;
    runtime.objects.light_view_format = format;
    const Texture drawn = SampledTexture(scene, format, D3D11_BIND_RENDER_TARGET);
    SetForm(nullptr, module::FORM_PER_DRAW);
    SetFrame(scene, drawn);
    for (const Sun& sun : suns) DrawSun(scene, drawn, sun);
    const bool exact = format == DXGI_FORMAT_R32G32B32A32_FLOAT;
    const Texture resolved = Make(scene.width, scene.height, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    if (!exact) context->ResolveSubresource(resolved.texture.Get(), 0, drawn.texture.Get(), 0, format);
    const Texture wide = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    context->ClearState();
    const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(scene.width), static_cast<float>(scene.height), 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
    context->OMSetRenderTargets(1, wide.rtv.GetAddressOf(), nullptr);
    context->PSSetShader((exact ? average : shaders.read1).Get(), nullptr, 0);
    context->PSSetShaderResources(exact ? 0 : 1, 1, (exact ? drawn : resolved).srv.GetAddressOf());
    context->Draw(3, 0);
    return Read<Float4>(wide.texture.Get());
  };
  for (const bool per_pixel : {true, false}) {
    runtime.apply_per_pixel = per_pixel;
    constexpr float STRENGTH = 0.01f;
    const auto game = frame(DXGI_FORMAT_R32G32B32A32_FLOAT, 0.f);
    const auto truth = frame(DXGI_FORMAT_R32G32B32A32_FLOAT, STRENGTH);
    for (const DXGI_FORMAT format : {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT}) {
      const auto without = frame(format, 0.f);
      const auto with = frame(format, STRENGTH);
      // One bounce against the light under it: 0.1 to 1 % (judged), to 10 %, to 100 %.
      std::array<size_t, 3> counts = {};
      std::array<std::array<double, 3>, 3> sent = {};
      std::array<std::array<double, 3>, 3> arrived = {};
      std::array<double, 3> mean = {};
      std::array<double, 3> most = {};
      for (size_t index = 0; index < truth.size(); ++index) {
        for (size_t channel = 0; channel < 3; ++channel) {
          const double added = double{truth[index][channel]} - game[index][channel];
          const double share = added / static_cast<double>(DRAWS) / game[index][channel];
          if (share < 0.001 || share >= 1.) continue;
          const size_t band = share < 0.01 ? 0 : (share < 0.1 ? 1 : 2);
          const double error = (with[index][channel] / double{truth[index][channel]}) - 1.;
          ++counts[band];
          sent[band][channel] += added;
          arrived[band][channel] += double{with[index][channel]} - without[index][channel];
          mean[band] += error;
          most[band] = std::max(most[band], std::abs(error));
        }
      }
      const bool full = format == DXGI_FORMAT_R16G16B16A16_FLOAT;
      for (size_t band = 0; band < counts.size(); ++band) {
        if (counts[band] == 0) continue;
        std::array<double, 3> kept = {};
        for (size_t channel = 0; channel < 3; ++channel) kept[channel] = arrived[band][channel] / std::max(sent[band][channel], 1e-9);
        mean[band] /= static_cast<double>(counts[band]);
        const auto [least, largest] = std::ranges::minmax(kept);
        const std::string told = Text("4 samples, Fast MSAA %s, %s, one bounce %s of the light: %.2f / %.2f / %.2f %% of eight arrive, mean error %.4f %%, largest %.3f %% (%zu)",
                                      per_pixel ? "on" : "off", full ? "RGBA16F" : "CONTROL R11G11B10F", band == 0 ? "0.1 to 1 %" : (band == 1 ? "1 to 10 %" : "10 to 100 %"),
                                      kept[0] * 100., kept[1] * 100., kept[2] * 100., mean[band] * 100., most[band] * 100., counts[band]);
        if (band != 0) {
          std::printf("  %s\n", told.c_str());
        } else if (full) {
          Bar(26, counts[band] > 10000 && least >= 0.95 && largest <= 1.05 && std::abs(mean[band]) < 0.0005 && most[band] < 0.005, told);
        } else {
          Bar(26, counts[band] > 10000 && largest < 0.5, told);
        }
      }
    }
  }
  runtime.apply_per_pixel = false;
  runtime.settings.strength = strength;
}

// ---- 15. NRD's finished bounce ----
std::vector<Half4> rays_bounce;  // what the made-up rays give (Finished)
bool rays_miss = false;
bool rays_held = false;  // the paths' sky begins in their bounce: this frame shows the last one's
bool host_forgets = false;  // what the module says of its history (SunDraw::forgets_rays, history_frames)
float host_frames = 0.f;
ID3D11ShaderResourceView* host_sky = nullptr;  // and the sky's cube it hands on (SunDraw::sky)
void Finished() {
  auto& runtime = module::runtime;
  auto& objects = runtime.objects;
  auto& bridge = twattila::dlaa_bridge::bridge;
  module::ray_traced_trace.store([](ID3D11DeviceContext* native, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D* traced, bool, bool* held,
                                    const twattila::torch_pair::SunDraw& draw) {
    host_forgets = draw.forgets_rays;
    host_sky = draw.sky;
    host_frames = draw.history_frames;
    if (rays_miss) return false;
    D3D11_TEXTURE2D_DESC desc;
    traced->GetDesc(&desc);
    native->UpdateSubresource(traced, 0, nullptr, rays_bounce.data(), desc.Width * 8, 0);
    *held = rays_held;
    return true;
  });
  const auto new_noise = [] {
    for (Half4& texel : rays_bounce) {
      for (size_t channel = 0; channel < 3; ++channel) texel[channel] = packed::XMConvertFloatToHalf(Uniform(0.02f, 1.f));
    }
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> cubes;
  for (auto& cube : cubes) {
    const D3D11_TEXTURE2D_DESC desc = {4, 4, 1, 6, DXGI_FORMAT_R11G11B10_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_TEXTURECUBE};
    ComPtr<ID3D11Texture2D> texture;
    Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &cube)), "a sky's cube");
  }
  const std::array<ID3D11ShaderResourceView*, 2> skies = {cubes[0].Get(), cubes[1].Get()};
  struct Route {
    const char* name;
    bool nrd;
    UINT scale;
    bool finished;
  };
  runtime.history_share = 25.f / 26.f;
  for (const Route& route : {Route{"NRD, Full", true, 1, true}, Route{"no denoiser, Full", false, 1, false}, Route{"NRD, Half", true, 2, false}}) {
    const Scene scene = MakeScene({.width = 1024, .height = 768, .scale = route.scale});
    const std::vector<float> camera = ProjectingCamera(scene);
    objects.previous_camera = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
    const auto current = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
    rays_bounce = Read<Half4>(objects.history[objects.history_index].texture.Get());  // its alpha: each surface's distance
    bridge.nrd_bounce = route.nrd;
    const Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    SetForm(&light, module::FORM_PER_DRAW);
    int skies_right = 0;
    for (int frame = 0; frame < 3; ++frame) {
      ++runtime.frame;
      runtime.settings.history = module::HISTORY_SHARE;  // as Update asks for it every frame
      new_noise();
      twattila::material_id::state = {};
      SetFrame(scene, light);
      Sun sun = ALL;
      sun.standard = true;
      sun.camera = current.Get();
      sun.skies = (frame == 1 ? nullptr : &skies);
      DrawSun(scene, light, sun);
      skies_right += host_sky == (frame == 1 ? nullptr : skies[0]) ? 1 : 0;
    }
    Bar(15, skies_right == 3, Text("%s: the sky's cube handed on is the one at the draw's own slot, none where its row names none, in %d of 3 frames", route.name, skies_right));
    const auto shown = Read<Half4>(objects.history[objects.history_index].texture.Get());
    size_t apart = 0;
    for (size_t index = 0; index < shown.size(); ++index) apart += shown[index] != rays_bounce[index] ? 1 : 0;
    Bar(15, objects.traced_rays && (route.finished ? apart == 0 : apart * 2 > shown.size()),
        Text("%s: %zu of %zu texels off the rays' bounce after three frames (%s)", route.name, apart, shown.size(), route.finished ? "none wanted" : "averaged: most wanted"));
    Bar(15, host_forgets == route.nrd, Text("%s: the module says its history %s the rays' bounce", route.name, host_forgets ? "forgets" : "keeps"));
    Bar(15, std::abs(host_frames - 25.f) < 0.01f, Text("%s: and that it holds %.2f frames (25)", route.name, host_frames));
    if (!route.nrd) continue;
    // The rays miss the next frame and come back in the one after: the screen-space trace in their place has nothing of their bounce in it,
    // and theirs then nothing of the stand-in's. Then the paths' sky begins in their bounce: nothing of the one without it.
    struct Turn {
      const char* name;
      bool miss;
      bool held;
    };
    for (const Turn& turn : {Turn{"then a miss", true, false}, Turn{"then traced again", false, false}, Turn{"then with the paths' sky", false, true}}) {
      rays_miss = turn.miss;
      rays_held = turn.held;
      new_noise();
      ++runtime.frame;
      runtime.settings.history = module::HISTORY_SHARE;
      runtime.settings.checkerboard = 1.f;
      twattila::material_id::state = {};
      SetFrame(scene, light);
      Sun sun = ALL;
      sun.standard = true;
      sun.camera = current.Get();
      DrawSun(scene, light, sun);
      const auto alone = Read<Half4>(objects.traced.texture.Get());
      const auto resolved = Read<Half4>(objects.history[objects.history_index].texture.Get());
      size_t mixed = 0;
      for (size_t index = 0; index < alone.size(); ++index) {
        // The trace itself copies a Checkerboard block's history, its distance below 0 (light_bounce_trace.hlsli).
        mixed += (resolved[index] != alone[index] || (alone[index][3] & 0x8000u) != 0u) ? 1 : 0;
      }
      Bar(15, objects.traced_rays != turn.miss && mixed == 0,
          Text("%s, %s: %zu of %zu texels with the last bounce in them (none wanted)", route.name, turn.name, mixed, alone.size()));
    }
    rays_held = false;
    runtime.settings.checkerboard = 0.f;
  }
  module::ray_traced_trace.store(nullptr);
  bridge.nrd_bounce = false;
  runtime.history_share = module::HISTORY_SHARE;
  runtime.settings.history = 0.f;
}

// ---- 16. A block's light without the sky ----
void SurfacesAlone() {
  for (const UINT scale : {2u, 4u}) {
    const Scene scene = MakeScene({.width = 1024, .height = 768, .scale = scale, .sky = true});
    auto& runtime = module::runtime;
    auto& objects = runtime.objects;
    const std::vector<float> camera = ProjectingCamera(scene);
    const auto current = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
    ++runtime.frame;
    runtime.settings.radius = 1.f;
    runtime.settings.units_per_metre = 1.f;
    runtime.settings.steps = 2.f;
    runtime.settings.slices = 1.f;
    const Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
    Need(module::Prepare(context.Get(), device.Get(), {scene.width, scene.height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, ALL_BINDS, 0, 0},
                         DXGI_FORMAT_R32G32B32A32_FLOAT, scale, false, {}),
         "the module's objects for an fp32 light");
    context->CopyResource(light.texture.Get(), scene.pattern.texture.Get());
    SetForm(&light, module::FORM_PER_DRAW);
    twattila::material_id::state = {};
    SetFrame(scene, light);
    Sun sun = ALL;
    sun.standard = true;
    sun.black = false;
    sun.camera = current.Get();
    DrawSun(scene, light, sun);
    const UINT width = scene.width / scale;
    const UINT height = scene.height / scale;
    const Texture wide = Make(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
    ComPtr<ID3D11ShaderResourceView> prepared;
    Need(SUCCEEDED(device->CreateShaderResourceView(objects.prepared_light.texture.Get(), nullptr, &prepared)), "the prepared light");
    const auto drawn = Read<Float4>(scene.pattern.texture.Get());
    const auto depths = Read<uint32_t>(scene.depth.texture.Get());
    for (const bool msaa : {false, true}) {
      if (msaa) {
        // The same depths with four samples, then the module's own prepare for them over the light copy and the constants of that draw.
        const D3D11_TEXTURE2D_DESC desc = {scene.width, scene.height, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {4, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0};
        ComPtr<ID3D11Texture2D> samples;
        ComPtr<ID3D11DepthStencilView> samples_dsv;
        ComPtr<ID3D11ShaderResourceView> samples_view;
        ComPtr<ID3D11DepthStencilState> writes;
        const D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_DSV_DIMENSION_TEXTURE2DMS, 0, {{0}}};
        const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS};
        const D3D11_DEPTH_STENCIL_DESC always = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS};
        Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &samples)) && SUCCEEDED(device->CreateDepthStencilView(samples.Get(), &dsv, &samples_dsv))
                 && SUCCEEDED(device->CreateShaderResourceView(samples.Get(), &srv, &samples_view)) && SUCCEEDED(device->CreateDepthStencilState(&always, &writes)),
             "the depth with four samples");
        SetFrame(scene, wide);
        context->OMSetRenderTargets(0, nullptr, samples_dsv.Get());
        context->OMSetDepthStencilState(writes.Get(), 0);
        context->PSSetShader(shaders.copy_depth.Get(), nullptr, 0);
        context->PSSetShaderResources(2, 1, scene.depth_view.GetAddressOf());
        context->Draw(3, 0);
        SetFrame(scene, wide);
        const std::array<ID3D11RenderTargetView*, 2> targets = {objects.prepared_light.level_rtvs[0].Get(), objects.prepared_geometry.level_rtvs[0].Get()};
        constexpr Float4 POISON = {9.f, 9.f, 9.f, 9.f};
        context->ClearRenderTargetView(targets[0], POISON.data());
        context->OMSetRenderTargets(2, targets.data(), nullptr);
        const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
        context->RSSetViewports(1, &viewport);
        context->PSSetShaderResources(module::VIEWS_SLOT + module::LIGHT_VIEW, 1, objects.light_copy_srv.GetAddressOf());
        context->PSSetShaderResources(module::VIEWS_SLOT + module::PREPARED_VIEW - 1, 1, samples_view.GetAddressOf());  // the G-buffer's last
        const std::array<ID3D11Buffer*, 2> constants = {current.Get(), objects.constants.Get()};
        context->PSSetConstantBuffers(module::CONSTANTS_SLOT + module::CAMERA_CONSTANTS, 2, constants.data());
        context->PSSetShader(objects.prepare_msaa.Get(), nullptr, 0);
        context->Draw(3, 0);
      }
      SetFrame(scene, wide);
      context->OMSetRenderTargets(1, wide.rtv.GetAddressOf(), nullptr);
      context->PSSetShader(shaders.read1.Get(), nullptr, 0);
      context->PSSetShaderResources(1, 1, prepared.GetAddressOf());
      context->Draw(3, 0);
      const auto got = Read<Float4>(wide.texture.Get());
      size_t mixed = 0;
      size_t right = 0;
      size_t with_sky = 0;  // the whole block's mean fits
      for (size_t index = 0; index < got.size(); ++index) {
        const size_t corner = ((index / width) * scene.width + index % width) * scale;
        const auto is_sky = [&](size_t pixel) { return (depths[pixel] & 0xFFFFFFu) == 0xFFFFFFu; };
        std::array<double, 3> surfaces = {};
        std::array<double, 3> all = {};
        size_t counted = 0;
        for (UINT y = 0; y < scale; ++y) {
          for (UINT x = 0; x < scale; ++x) {
            const size_t pixel = corner + size_t{y} * scene.width + x;
            counted += is_sky(pixel) ? 0 : 1;
            for (size_t channel = 0; channel < 3; ++channel) {
              all[channel] += drawn[pixel][channel];
              surfaces[channel] += is_sky(pixel) ? 0.f : drawn[pixel][channel];
            }
          }
        }
        if (counted == 0 || counted == size_t{scale} * scale) continue;
        ++mixed;
        std::array<bool, 2> fits = {true, true};
        for (size_t channel = 0; channel < 3; ++channel) {
          const double own = surfaces[channel] / static_cast<double>(counted);
          const double whole = all[channel] / (scale * scale);
          fits[0] = fits[0] && std::abs(got[index][channel] - own) <= 0.032 * own;
          fits[1] = fits[1] && std::abs(got[index][channel] - whole) <= 0.032 * whole;
        }
        right += fits[0] ? 1 : 0;
        with_sky += fits[1] ? 1 : 0;
      }
      Bar(msaa ? 21 : 16, mixed > 10000 && right == mixed,
          Text("scale %u%s: %zu of %zu texels with sky in their block hold their surfaces' mean light (%zu the whole block's)", scale,
               msaa ? ", 4 samples" : "", right, mixed, with_sky));
    }
  }
}

// ---- 17. The prepared light's levels at 4K ----
void Levels() {
  for (const auto& [scale, wanted] : {std::pair{1u, 7u}, std::pair{2u, 6u}, std::pair{4u, 6u}}) {
    module::runtime.objects = {};
    Need(module::Prepare(context.Get(), device.Get(), {3840, 2160, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, ALL_BINDS, 0, 0},
                         DXGI_FORMAT_R16G16B16A16_FLOAT, scale, false, {}),
         "the module's objects at 4K");
    const auto& objects = module::runtime.objects;
    D3D11_TEXTURE2D_DESC desc;
    objects.prepared_light.texture->GetDesc(&desc);
    Bar(17, objects.prepared_levels == wanted && desc.MipLevels == wanted && objects.prepared_geometry.level_rtvs[wanted - 1] != nullptr,
        Text("scale %u: %u levels, texels up to %u pixels", scale, objects.prepared_levels, scale << (objects.prepared_levels - 1)));
  }
  module::runtime.objects = {};
}

// ---- 20. The planes and the Denoiser's target when something draws them ----
using CreateTexture2DBody = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
struct Refusing {
  static constexpr size_t CREATE_TEXTURE_2D = 5;
  CreateTexture2DBody body = nullptr;
  UINT width = 0;  // the targets of this width are refused
  std::map<DXGI_FORMAT, size_t> asked;
} refusing;
HRESULT __stdcall RefusingCreate(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if (desc->Width == refusing.width && (desc->BindFlags & D3D11_BIND_RENDER_TARGET) != 0) {
    ++refusing.asked[desc->Format];
    return E_OUTOFMEMORY;
  }
  return refusing.body(self, desc, data, texture);
}
void PatchCreate(void* body) {
  void** const entry = &(*reinterpret_cast<void***>(device.Get()))[Refusing::CREATE_TEXTURE_2D];
  DWORD protection = 0;
  Need(VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &protection) != FALSE, "the device's table");
  *entry = body;
  VirtualProtect(entry, sizeof(void*), protection, &protection);
}

void OnDemand() {
  const Scene scene = MakeScene({.width = 1024, .height = 768, .scale = 2});
  auto& runtime = module::runtime;
  auto& objects = runtime.objects;
  auto& bridge = twattila::dlaa_bridge::bridge;
  objects.denoised = {};  // MakeScene's own
  std::vector<float> camera = ProjectingCamera(scene);
  camera[6 * 4 + 1] = 1.f;  // the reach on screen
  objects.previous_camera = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  const auto current = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  runtime.settings.radius = 1.f;
  runtime.settings.units_per_metre = 1.f;
  runtime.settings.thickness = 0.1f;
  runtime.settings.steps = 16.f;
  runtime.settings.slices = 1.f;
  runtime.settings.backface = 0.f;
  const Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  SetForm(&light, module::FORM_PER_DRAW);
  // One frame's trace, `frames` after the last; the share of its texels with light.
  const auto traced = [&](uint64_t frames) {
    runtime.frame += frames;
    runtime.denoise = true;
    twattila::material_id::state = {};
    SetFrame(scene, light);
    Sun sun = ALL;
    sun.standard = true;
    sun.black = false;
    sun.camera = current.Get();
    DrawSun(scene, light, sun);
    const auto texels = Read<Half4>(objects.traced.texture.Get());
    return static_cast<double>(std::ranges::count_if(texels, [](const Half4& texel) { return Un(texel[0]) > 0.f; })) / static_cast<double>(texels.size());
  };
  const auto there = [&] { return std::pair{objects.prepared_planes.texture != nullptr, objects.denoised.srv != nullptr}; };

  rays_bounce.assign(size_t{512} * 384, Half4{0x3800, 0x3800, 0x3800, 0x4500});
  module::ray_traced_trace.store([](ID3D11DeviceContext* native, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D* target, bool, bool* held, const twattila::torch_pair::SunDraw&) {
    native->UpdateSubresource(target, 0, nullptr, rays_bounce.data(), 512 * 8, 0);
    *held = false;
    return true;
  });
  bridge.nrd_bounce = true;
  traced(1);
  Bar(20, objects.traced_rays && !there().first && !there().second,
      Text("the rays' bounce with NRD: planes %d, the Denoiser's target %d (none wanted)", there().first, there().second));
  module::ray_traced_trace.store(nullptr);
  bridge.nrd_bounce = false;
  const double lit = traced(1);
  Bar(20, !objects.traced_rays && there().first && there().second && lit > 0.5,
      Text("the next frame's own trace: planes %d, the Denoiser's target %d, %.0f %% of the texels lit", there().first, there().second, lit * 100));

  objects.prepared_planes = {};
  objects.denoised = {};
  log_lines.clear();
  refusing = {.body = reinterpret_cast<CreateTexture2DBody>((*reinterpret_cast<void***>(device.Get()))[Refusing::CREATE_TEXTURE_2D]), .width = 512};
  PatchCreate(reinterpret_cast<void*>(&RefusingCreate));
  // Asked for in the first frame, not 59 later, 60 later again, not 119 after that.
  std::array<double, 4> dark = {};
  std::array<std::array<size_t, 2>, 4> asked = {};
  const std::array<uint64_t, 4> steps = {1, 59, 1, 119};
  for (size_t step = 0; step < steps.size(); ++step) {
    dark[step] = traced(steps[step]);
    asked[step] = {refusing.asked[DXGI_FORMAT_R32G32_UINT], refusing.asked[DXGI_FORMAT_R16G16B16A16_FLOAT]};
  }
  PatchCreate(reinterpret_cast<void*>(refusing.body));
  const std::array<std::array<size_t, 2>, 4> wanted = {{{1, 1}, {1, 1}, {2, 2}, {2, 2}}};
  Bar(20, asked == wanted && !there().first && !there().second && *std::ranges::min_element(dark) > 0.5,
      Text("no memory: the planes asked for %zu, %zu, %zu, %zu times and the target %zu, %zu, %zu, %zu after 0, 59, 60 and 179 frames (1, 1, 2, 2 wanted); at least %.0f %% lit",
           asked[0][0], asked[1][0], asked[2][0], asked[3][0], asked[0][1], asked[1][1], asked[2][1], asked[3][1], *std::ranges::min_element(dark) * 100));
  const auto said = std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("could not create") != std::string::npos; });
  Bar(20, said == 2, Text("no memory: %d lines (one for each of the two wanted)", static_cast<int>(said)));
  traced(1);
  Bar(20, there().first && there().second, Text("memory again: planes %d, the Denoiser's target %d", there().first, there().second));
  runtime.denoise = false;
}

// ---- 22. The levels' part of a view below 100 % ----
void LevelsOfTheView() {
  const Scene scene = MakeScene({.width = 1024, .height = 768, .render_share = 0.58f, .scale = 1});
  auto& runtime = module::runtime;
  auto& objects = runtime.objects;
  const std::vector<float> camera = ProjectingCamera(scene);
  const auto current = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  runtime.settings.radius = 1.f;
  runtime.settings.units_per_metre = 1.f;
  runtime.settings.steps = 2.f;
  runtime.settings.slices = 1.f;
  const Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  SetForm(&light, module::FORM_PER_DRAW);
  const auto traced = [&] {
    ++runtime.frame;
    twattila::material_id::state = {};
    SetFrame(scene, light);
    Sun sun = ALL;
    sun.standard = true;
    sun.black = false;
    sun.camera = current.Get();
    DrawSun(scene, light, sun);
  };
  traced();  // makes the planes
  if (objects.prepared_planes.texture == nullptr) {
    Bar(22, false, "no planes made");
    return;
  }
  // Brighter than any drawn light (the pattern's most is 4).
  constexpr Float4 POISON = {64.f, 64.f, 64.f, 64.f};
  const auto words_of = [&](UINT level) {
    const Texture one = Make(std::max(1u, scene.width >> level), std::max(1u, scene.height >> level), DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE);
    context->CopySubresourceRegion(one.texture.Get(), 0, 0, 0, 0, objects.prepared_light.texture.Get(), level, nullptr);
    return Read<uint32_t>(one.texture.Get());
  };
  for (UINT level = 0; level < objects.prepared_levels; ++level) context->ClearRenderTargetView(objects.prepared_light.level_rtvs[level].Get(), POISON.data());
  const uint32_t poison = words_of(0).front();
  traced();
  size_t missing = 0;
  size_t past = 0;
  size_t inside = 0;
  for (UINT level = 0; level < objects.prepared_levels; ++level) {
    const auto words = words_of(level);
    const UINT width = std::max(1u, scene.width >> level);
    const UINT texel = 1u << level;
    for (size_t index = 0; index < words.size(); ++index) {
      const bool in_view = (index % width) * texel < scene.view_width && (index / width) * texel < scene.view_height;
      inside += in_view ? 1 : 0;
      missing += (in_view && words[index] == poison) ? 1 : 0;
      past += (!in_view && words[index] != poison) ? 1 : 0;
    }
  }
  Bar(22, objects.prepared_levels == 7 && inside > 200000 && missing == 0 && past == 0,
      Text("%u levels of a %u x %u view in %u x %u: %zu of %zu texels with a pixel of it not written, %zu past it written", objects.prepared_levels, scene.view_width,
           scene.view_height, scene.width, scene.height, missing, inside, past));
}

#if defined(RENODX_NRD_D3D11)
// ---- 18. NVIDIA's NRD as the trace's denoiser ----
// What the module is told of the main view's cameras (anti_aliasing.hpp HistoryCamerasNow's part), for the draw's own buffer alone.
struct ToldCameras {
  ID3D11Buffer* bound = nullptr;
  twattila::frame_history::HistoryNow now;
  size_t asked = 0;
} told_cameras;

// The draws' own stages, beside State's: the pointers alone.
struct DrawStages {
  ID3D11VertexShader* vertex = nullptr;
  ID3D11PixelShader* pixel = nullptr;
  ID3D11InputLayout* layout = nullptr;
  std::array<ID3D11Buffer*, 14> constants = {};
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  std::array<float, 6> viewport = {};
  UINT reference = 0;

  DrawStages() {
    const auto drop = [](IUnknown* object) {
      if (object != nullptr) object->Release();
    };
    context->VSGetShader(&vertex, nullptr, nullptr);
    drop(vertex);
    context->PSGetShader(&pixel, nullptr, nullptr);
    drop(pixel);
    context->IAGetInputLayout(&layout);
    drop(layout);
    context->PSGetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
    for (ID3D11Buffer* buffer : constants) drop(buffer);
    context->IAGetPrimitiveTopology(&topology);
    D3D11_VIEWPORT view = {};
    UINT count = 1;
    context->RSGetViewports(&count, &view);
    viewport = std::bit_cast<std::array<float, 6>>(view);
    ID3D11DepthStencilState* depth_state = nullptr;
    context->OMGetDepthStencilState(&depth_state, &reference);
    drop(depth_state);
  }
  bool operator==(const DrawStages&) const = default;
};

void Nrd() {
  const Scene scene = MakeScene({.width = 1024, .height = 768, .render_share = 0.75f, .scale = 2});
  auto& runtime = module::runtime;
  auto& objects = runtime.objects;
  // Every surface moved in the game's own draw (object_motion.hpp Targets), over the depth it was drawn at.
  constexpr std::array<float, 2> MOVED = {6.f, -4.f};
  const size_t pixels = size_t{scene.width} * scene.height;
  const std::vector<std::array<float, 2>> moves(pixels, MOVED);
  std::vector<float> depths;
  for (const uint32_t texel : Read<uint32_t>(scene.depth.texture.Get())) depths.push_back(static_cast<float>(texel & 0xFFFFFFu) / 16777215.f);
  auto& moving = twattila::object_motion::internal::state.objects;
  moving.drawn_motion_srv = Make(scene.width, scene.height, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE, moves.data(), 8).srv;
  moving.drawn_depth_srv = Make(scene.width, scene.height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depths.data(), 4).srv;
  // MakeScene's camera: places (ndc.xy, 1) / w at w = 0.2 depth + 0.1, so clip = (x, y, 5 - 0.5 z, z); it looks along the world's z.
  std::vector<float> camera = scene.camera_values;
  camera[6 * 4 + 1] = 1.f;  // the reach on screen
  constexpr std::array<float, 16> CLIP = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, -0.5f, 5.f, 0.f, 0.f, 1.f, 0.f};
  std::ranges::copy(CLIP, camera.begin() + 9 * 4);
  for (size_t index = 0; index < 4; ++index) camera[(13 + index) * 4 + index] = 1.f;
  const auto current = Constants(camera.data(), static_cast<UINT>(camera.size() * 4));
  // NRD's own: a near and a far plane before the camera (the depth's row is read by nothing else while nothing moves on its own).
  constexpr std::array<float, 16> SEEN = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1000.f / 999.9f, -100.f / 999.9f, 0.f, 0.f, 1.f, 0.f};
  told_cameras = {.bound = current.Get(),
                  .now = {.cameras = twattila::frame_history::HistoryCameras{.view_projection = SEEN, .previous_view_projection = SEEN}, .frame = 100}};
  module::history_cameras.store([](ID3D11Buffer* bound) {
    told_cameras.asked += bound == told_cameras.bound ? 1 : 0;
    return bound == told_cameras.bound ? told_cameras.now : twattila::frame_history::HistoryNow{};
  });
  runtime.nrd = true;
  runtime.rays = false;
  runtime.settings.radius = 1.f;
  runtime.settings.units_per_metre = 0.5f;
  runtime.settings.thickness = 0.2f;
  runtime.settings.steps = 16.f;
  runtime.settings.slices = 1.f;
  runtime.settings.backface = 0.f;
  // The game's standard sun draw with its light, the trace after it, then a black one over every pixel: that one's added light alone stays.
  Sun lit = ALL;
  lit.standard = true;
  lit.black = false;
  lit.camera = current.Get();
  Sun black = ALL;
  black.camera = current.Get();
  size_t frames = 0;
  float bounces = 1.f;
  const auto next_frame = [&] {
    ++frames;
    ++runtime.frame;
    ++told_cameras.now.frame;
    moving.motion_frame = told_cameras.now.frame;
    runtime.settings.bounces = bounces;  // a cut's draws take it away, a present brings it back (Update)
  };
  const std::array<UINT, 2> grid = {(scene.view_width + 1) / 2, (scene.view_height + 1) / 2};
  bool told_right = true;
  bool gap = false;  // frames without a trace before this one
  const auto frame = [&](int form, bool cut, const std::function<void(size_t)>& between = {}) {
    next_frame();
    const size_t told_before = told_nrd.count;
    twattila::camera_cut::frame_cut = cut;
    const Texture light = RunFrame(scene, {lit, black}, form, DXGI_FORMAT_R32G32B32A32_FLOAT, between);
    twattila::camera_cut::frame_cut = false;
    const nrd::CommonSettings& told = told_nrd.common;
    const bool restart = told.accumulationMode == nrd::AccumulationMode::CLEAR_AND_RESTART;
    const float metres = told_nrd.denoiser.hitDistanceParameters.A / 3.f;
    const bool right = told_nrd.count == told_before + 1 && told.frameIndex == static_cast<uint32_t>(told_cameras.now.frame) && restart == (cut || gap || frames == 1)
                       && told.rectSize[0] == grid[0] && told.rectSize[1] == grid[1] && told.resourceSize[0] == grid[0] && told.resourceSize[1] == grid[1]
                       && !told.isMotionVectorInWorldSpace && std::abs((metres / runtime.settings.units_per_metre) - 1.f) < 1e-5f;
    if (!right && told_right) {
      std::printf("  frame %zu: told %zu times, index %u, restart %d, rect %u x %u, world motion %d, a metre %g units\n", frames, told_nrd.count - told_before,
                  told.frameIndex, restart ? 1 : 0, told.rectSize[0], told.rectSize[1], told.isMotionVectorInWorldSpace ? 1 : 0, metres);
    }
    told_right = told_right && right;
    return Read<Float4>(light.texture.Get());
  };
  const auto in_view = [&](size_t index) { return index % scene.width < scene.view_width && index / scene.width < scene.view_height; };
  const size_t view_pixels = size_t{scene.view_width} * scene.view_height;
  const auto texture_of = [](ID3D11ShaderResourceView* view) {
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    view->GetResource(&resource);
    Need(SUCCEEDED(resource.As(&texture)), "a view's texture");
    return texture;
  };
  const auto colours = Read<std::array<uint8_t, 4>>(scene.gbuffer[1].texture.Get());
  for (const int form : {module::FORM_PER_DRAW, module::FORM_COMPOSITE}) {
    std::vector<Float4> added;
    for (int index = 0; index < 4; ++index) added = frame(form, false);
    size_t off = view_pixels;
    size_t with_light = 0;
    if (objects.resolved_bounce) {
      const auto resolved = Read<Half4>(texture_of(objects.resolved_bounce.Get()).Get());
      off = (resolved.size() == view_pixels) ? 0 : view_pixels;
      for (size_t index = 0; off != view_pixels && index < added.size(); ++index) {
        if (!in_view(index)) continue;
        const Half4& light = resolved[index / scene.width * scene.view_width + index % scene.width];
        bool same = true;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double colour = colours[index][channel] / 255.0;
          const double wanted = colour * colour * (1.0 - colours[index][3] / 255.0) * Un(light[channel]) * runtime.settings.strength;
          same = same && std::abs(added[index][channel] - wanted) <= 1e-4 * wanted + 1e-9;
        }
        off += same ? 0 : 1;
        with_light += Un(light[1]) > 0.f ? 1 : 0;
      }
    }
    Bar(18, off == 0 && with_light * 2 > view_pixels && !objects.nrd_failed,
        Text("%s: %zu of the view's %zu pixels off NRD's resolved light x their colour x the strength, %zu have some",
             form == module::FORM_COMPOSITE ? "composite" : "per draw", off, view_pixels, with_light));
  }
  Bar(18, objects.nrd != nullptr, "NRD is still there after the frame's other sun draws");
  if (objects.nrd) {
    const auto guide = Read<Half4>(texture_of(objects.nrd->Guides()[2]).Get());
    const auto off = std::ranges::count_if(guide, [&](const Half4& texel) { return Un(texel[0]) != MOVED[0] / 2.f || Un(texel[1]) != MOVED[1] / 2.f; });
    Bar(18, off == 0, Text("%td of %zu texels off the motion of the game's own draws", static_cast<ptrdiff_t>(off), guide.size()));
  }
  Bar(18, told_cameras.asked == frames, Text("the cameras asked %zu times in %zu frames for the traced draw's own", told_cameras.asked, frames));

  // The stages after the traced draw: with the module off, with it on.
  {
    const Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
    const Texture write = Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    const auto left = [&](float strength) {
      next_frame();
      const float kept = std::exchange(runtime.settings.strength, strength);
      SetForm(&light, module::FORM_PER_DRAW);
      SetFrame(scene, light);
      context->CSSetShader(shaders.read3.Get(), nullptr, 0);
      for (const UINT slot : {0u, 1u, 3u, 42u, 47u}) context->CSSetShaderResources(slot, 1, scene.share.srv.GetAddressOf());
      for (const UINT slot : {0u, 11u, 12u, 13u}) context->CSSetConstantBuffers(slot, 1, scene.camera.GetAddressOf());
      context->CSSetUnorderedAccessViews(1, 1, write.uav.GetAddressOf(), nullptr);
      DrawSun(scene, light, lit);
      runtime.settings.strength = kept;
      return std::pair{Now(1), DrawStages()};
    };
    const auto game = left(0.f);
    const auto ours = left(runtime.settings.strength);
    Bar(18, objects.traced_frame == runtime.frame && game.first == ours.first && game.second == ours.second,
        Text("after the traced draw: views, targets and the compute stage %s, the draw's own stages %s", game.first == ours.first ? "as before" : "CHANGED",
             game.second == ours.second ? "as before" : "CHANGED"));
  }

  // At 100 % every view before the tone mapper is taken for the main one (frame_history.hpp MainViewport).
  twattila::frame_history::render_width = 0;
  frame(module::FORM_PER_DRAW, false, [&](size_t index) {
    if (index != 0) return;
    const D3D11_VIEWPORT other = {0.f, 0.f, static_cast<float>(scene.view_width / 2), static_cast<float>(scene.view_height / 2), 0.f, 1.f};
    context->RSSetViewports(1, &other);
  });
  twattila::frame_history::render_width = scene.view_width;
  Bar(18, objects.nrd_view == std::array<uint32_t, 2>{scene.view_width, scene.view_height} && objects.traced_frame == runtime.frame,
      "a later sun draw of another view leaves NRD, its history and the frame's trace");
  // The prepared light without Multi-Bounce, then a cut and the frame after it: the same but for the cut frame's light.
  bounces = 0.f;
  frame(module::FORM_PER_DRAW, false);
  const auto without = Read<uint32_t>(objects.prepared_light.texture.Get());
  bounces = 1.f;
  frame(module::FORM_PER_DRAW, true);
  frame(module::FORM_PER_DRAW, false);
  const auto after_cut = Read<uint32_t>(objects.prepared_light.texture.Get());
  size_t brighter = 0;
  for (size_t index = 0; index < without.size(); ++index) brighter += without[index] != after_cut[index] ? 1 : 0;
  Bar(18, brighter * 100 > size_t{grid[0]} * grid[1], Text("after a camera cut Multi-Bounce changes %zu of the view's %u prepared texels (over 1 %%)", brighter, grid[0] * grid[1]));
  // Two frames that traced nothing (a loading screen), the frame behind them and the next one.
  runtime.frame += 2;
  told_cameras.now.frame += 2;
  std::array<size_t, 2> changed = {};
  for (size_t index = 0; index < changed.size(); ++index) {
    gap = (index == 0);
    frame(module::FORM_PER_DRAW, false);
    const auto prepared = Read<uint32_t>(objects.prepared_light.texture.Get());
    for (size_t texel = 0; texel < without.size(); ++texel) changed[index] += without[texel] != prepared[texel] ? 1 : 0;
  }
  Bar(18, changed[0] == 0 && changed[1] * 100 > size_t{grid[0]} * grid[1],
      Text("behind two frames without a trace Multi-Bounce changes %zu of the view's prepared texels (0), in the next one %zu (over 1 %%)", changed[0], changed[1]));
  Bar(18, told_right, "NRD ran in every frame and was told its view's grid, number, restarts, motion and metres");
  objects.nrd_refused = objects.nrd_view;
  const auto built_in = frame(module::FORM_PER_DRAW, false);
  size_t with_light = 0;
  for (size_t index = 0; index < built_in.size(); ++index) with_light += in_view(index) && built_in[index][1] > 0.f ? 1 : 0;
  Bar(18, !objects.nrd && !objects.resolved_bounce && with_light * 2 > view_pixels, Text("refused: the built-in passes light %zu of the view's %zu pixels", with_light, view_pixels));
  runtime.nrd = false;
  runtime.settings.bounces = 0.f;
  moving.motion_frame = UINT64_MAX;
  moving.drawn_motion_srv.Reset();
  moving.drawn_depth_srv.Reset();
  module::history_cameras.store(nullptr);
}
#endif

// ---- 10. Each lighting model's diffuse colour against the game's own shaders ----
constexpr const char* MODEL_SHADERS = R"(
#define LIGHT_BOUNCE_MODELS
#include "light_bounce.hlsli"
float4 OursPs(float4 v0 : SV_Position) : SV_Target0 { return float4(BounceDiffuseAlbedo(int2(v0.xy)), 1.f); }
Texture2D<float4> t_plain : register(t0);
float4 CopyPs(float4 v0 : SV_Position) : SV_Target0 { return t_plain.Load(int3(v0.xy, 0)); }
Texture2DMS<float4> t_samples : register(t1);
float4 SamplePs(float4 v0 : SV_Position) : SV_Target0 { return t_samples.Load(int2(v0.xy), 2); }
)";

// A constant buffer as a game shader declares it: its numbers 0.5, its integers 1 (no long loop), then `values` (register x 4 +
// component) over them.
ComPtr<ID3D11Buffer> FilledConstants(ID3D11ShaderReflectionConstantBuffer* declared, const std::map<size_t, float>& values) {
  D3D11_SHADER_BUFFER_DESC desc = {};
  Need(SUCCEEDED(declared->GetDesc(&desc)), "a constant buffer's description");
  std::vector<float> data((desc.Size + 15) / 16 * 4, 0.5f);
  for (UINT index = 0; index < desc.Variables; ++index) {
    ID3D11ShaderReflectionVariable* variable = declared->GetVariableByIndex(index);
    D3D11_SHADER_VARIABLE_DESC place = {};
    D3D11_SHADER_TYPE_DESC type = {};
    variable->GetDesc(&place);
    variable->GetType()->GetDesc(&type);
    if (type.Type == D3D_SVT_FLOAT) continue;
    std::fill_n(data.begin() + place.StartOffset / 4, place.Size / 4, std::bit_cast<float>(1u));
  }
  for (const auto& [at, value] : values) {
    if (at < data.size()) data[at] = value;
  }
  const D3D11_BUFFER_DESC buffer = {.ByteWidth = static_cast<UINT>(data.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA content = {.pSysMem = data.data()};
  ComPtr<ID3D11Buffer> made;
  Need(SUCCEEDED(device->CreateBuffer(&buffer, &content, &made)), "a constant buffer");
  return made;
}

void Models(const std::string& root, const std::string& dump) {
  // The table's rows, as addon.cpp has them.
  struct Row {
    std::string hash;
    bool standard = false;
    UINT gbuffer = 0;
    UINT camera = 0;
    UINT lighting = 2;
    float rule = 0.f;
    bool has_rule = false;
  };
  std::vector<Row> rows;
  {
    std::ifstream file(root + "\\src\\games\\twattila\\addon.cpp");
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    const size_t table = text.find("LIGHT_BOUNCE_DRAWS = {{");
    Need(table != std::string::npos, "addon.cpp's LIGHT_BOUNCE_DRAWS");
    const std::string body = text.substr(table, text.find("}};", table) - table);
    const std::regex row_form(R"(\{\.shader_hash = 0x([0-9A-F]{8})([^}]*)\})");
    const auto number = [](const std::string& fields, const char* name, float otherwise) {
      std::smatch found;
      return std::regex_search(fields, found, std::regex(std::string("\\.") + name + " = ([0-9.]+)")) ? std::stof(found[1]) : otherwise;
    };
    for (auto found = std::sregex_iterator(body.begin(), body.end(), row_form); found != std::sregex_iterator(); ++found) {
      const std::string fields = (*found)[2];
      rows.push_back({.hash = (*found)[1], .standard = fields.find(".standard = true") != std::string::npos,
                      .gbuffer = static_cast<UINT>(number(fields, "gbuffer_slot", 0)), .camera = static_cast<UINT>(number(fields, "camera_slot", 0)),
                      .lighting = static_cast<UINT>(number(fields, "lighting_slot", 2)), .rule = number(fields, "diffuse_rule", 0),
                      .has_rule = fields.find(".diffuse_rule") != std::string::npos});
    }
  }
  Bar(10, rows.size() == 50, Text("%zu rows in the table", rows.size()));

  constexpr UINT WIDTH = 256;
  constexpr UINT HEIGHT = 128;
  std::vector<uint32_t> normals(size_t{WIDTH} * HEIGHT, 0);
  std::vector<uint32_t> colours(normals.size());
  const auto any_byte = [] { return static_cast<uint32_t>(std::lround(Uniform(0.f, 255.f))); };
  for (size_t index = 0; index < normals.size(); ++index) {
    normals[index] = any_byte() | (any_byte() << 8) | ((any_byte() / 2) << 16) | (any_byte() << 24);  // z below 0: never no normal
    colours[index] = any_byte() | (any_byte() << 8) | (any_byte() << 16) | (any_byte() << 24);
  }
  const std::vector<uint32_t> none(normals.size(), 0);  // channel 3: no specular colour, no sky sheen, no overlay
  const std::vector<float> depths(normals.size(), 0.5f);
  const std::array gbuffer = {Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, normals.data(), 4),
                              Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, colours.data(), 4),
                              Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, none.data(), 4),
                              Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depths.data(), 4)};
  const float one = 1.f;
  const Texture white = Make(1, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, &one, 4);
  const auto ours_shader = Pixel(MODEL_SHADERS, "OursPs");
  const auto copy_shader = Pixel(MODEL_SHADERS, "CopyPs");
  const auto sample_shader = Pixel(MODEL_SHADERS, "SamplePs");
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
  const auto samples = [](UINT width, UINT height, DXGI_FORMAT format) {
    const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, format, {4, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
    Texture made;
    Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture)) && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))
             && SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv)),
         "a texture with samples");
    return made;
  };
  const auto draw = [](ID3D11RenderTargetView* into, ID3D11PixelShader* shader) {
    context->OMSetRenderTargets(1, &into, nullptr);
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
  };
  const auto clean = [] {
    context->ClearState();
    const D3D11_VIEWPORT viewport = {0.f, 0.f, WIDTH, HEIGHT, 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
  };
  std::array<Texture, 4> gbuffer_ms;
  for (size_t channel = 0; channel < gbuffer.size(); ++channel) {
    gbuffer_ms[channel] = samples(WIDTH, HEIGHT, channel == 3 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM);
    clean();
    context->PSSetShaderResources(0, 1, gbuffer[channel].srv.GetAddressOf());
    draw(gbuffer_ms[channel].rtv.Get(), copy_shader.Get());
  }
  const Texture target_ms = samples(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);

  std::array<std::vector<Float4>, 2> ours;  // by rule
  for (const float rule : {0.f, 1.f}) {
    const LightBounceConstants settings = {.diffuse_rule = rule};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(settings), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA content = {.pSysMem = &settings};
    ComPtr<ID3D11Buffer> constants;
    Need(SUCCEEDED(device->CreateBuffer(&desc, &content, &constants)), "our constants");
    clean();
    context->PSSetConstantBuffers(12, 1, constants.GetAddressOf());
    context->PSSetShaderResources(43, 1, gbuffer[1].srv.GetAddressOf());
    draw(target.rtv.Get(), ours_shader.Get());
    ours[rule == 1.f ? 1 : 0] = Read<Float4>(target.texture.Get());
  }

  constexpr float AMBIENT = 0.5f;  // the lowdef builds' saturate cuts nothing
  const bool table_has_rules = std::ranges::any_of(rows, &Row::has_rule);
  std::array<size_t, 2> right = {};
  std::array<size_t, 2> wrong_form_fails = {};
  double most = 0.0;
  bool rules_fit = true;
  for (const Row& row : rows) {
    std::vector<char> code;
    for (const char* target_name : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
      std::ifstream file(dump + "\\0x" + row.hash + "." + target_name + ".cso", std::ios::binary);
      if (!file) file = std::ifstream(dump + "\\" + row.hash + "." + target_name + ".cso", std::ios::binary);
      if (file) code.assign(std::istreambuf_iterator<char>(file), {});
    }
    Need(!code.empty(), ("the game's shader " + row.hash).c_str());
    ComPtr<ID3D11PixelShader> shader;
    ComPtr<ID3D11ShaderReflection> reflection;
    Need(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))
             && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))), row.hash.c_str());
    const size_t model = row.standard ? 0 : 1;
    for (const float hdr : {1.f, 0.f}) {
      clean();
      D3D11_SHADER_DESC desc = {};
      reflection->GetDesc(&desc);
      bool ms = false;
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D11_SHADER_INPUT_BIND_DESC bind = {};
        reflection->GetResourceBindingDesc(index, &bind);
        if (bind.Type == D3D_SIT_CBUFFER) {
          std::map<size_t, float> values;
          if (bind.BindPoint == row.lighting) {
            // No environment specular, no sun, a grey ambient, HDR or not.
            values[0] = 0.f;
            for (size_t at = 4; at < 7; ++at) values[at] = 0.f;
            for (size_t at = 8; at < 32; ++at) values[at] = AMBIENT;
            values[44] = hdr;
          } else if (bind.BindPoint == row.camera) {
            // A view at the origin, positions (ndc, 1, 1), pixels to the target's size.
            for (size_t at = 0; at < 120; ++at) values[at] = 0.f;
            for (const size_t matrix : {1, 5, 9, 13, 17, 21}) {
              for (size_t at = 0; at < 4; ++at) values[(matrix + at) * 4 + at] = 1.f;
            }
            values[104] = 0.5f;
            const std::array<float, 4> size = {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT};
            for (size_t at = 0; at < 4; ++at) values[27 * 4 + at] = values[29 * 4 + at] = size[at];
          }
          const auto constants = FilledConstants(reflection->GetConstantBufferByName(bind.Name), values);
          context->PSSetConstantBuffers(bind.BindPoint, 1, constants.GetAddressOf());
        } else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint >= row.gbuffer && bind.BindPoint < row.gbuffer + 4) {
          ms = ms || bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS;
          const auto& channels = (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS ? gbuffer_ms : gbuffer);
          context->PSSetShaderResources(bind.BindPoint, 1, channels[bind.BindPoint - row.gbuffer].srv.GetAddressOf());
        } else if (bind.Type == D3D_SIT_TEXTURE && std::string(bind.Name).starts_with("s_ssao")) {
          context->PSSetShaderResources(bind.BindPoint, 1, white.srv.GetAddressOf());
        }
      }
      draw((ms ? target_ms : target).rtv.Get(), shader.Get());
      if (ms) {
        clean();
        context->PSSetShaderResources(1, 1, target_ms.srv.GetAddressOf());
        draw(target.rtv.Get(), sample_shader.Get());
      }
      const auto game = Read<Float4>(target.texture.Get());
      // The game's grey ambient on this model: x 360 x 0.004 with HDR on; the skin model's own share 0.6 (0.8 without HDR).
      const double ambient = (hdr > 0.f ? 360.0 * 0.004 : 1.0) * (row.standard ? 1.0 : (hdr > 0.f ? 0.6 : 0.8)) * AMBIENT;
      const auto off = [&](size_t rule, double* furthest) {
        size_t count = 0;
        for (size_t index = 0; index < game.size(); ++index) {
          for (size_t channel = 0; channel < 3; ++channel) {
            const double apart = std::abs(game[index][channel] / ambient - double{ours[rule][index][channel]});
            if (!(apart <= 1e-5)) ++count;
            if (furthest != nullptr) *furthest = std::max(*furthest, std::isfinite(apart) ? apart : 1e9);
          }
        }
        return count;
      };
      const size_t missed = off(model, &most);
      const size_t missed_other = off(1 - model, nullptr);
      if (missed == 0) {
        ++right[model];
      } else {
        const auto& at = game[game.size() / 2];
        Bar(10, false, Text("%s (%s, HDR %.0f): %zu of %zu channels are not the game's diffuse colour (its middle pixel %.4f %.4f %.4f, ours %.4f)",
                            row.hash.c_str(), row.standard ? "standard" : "skin", hdr, missed, game.size() * 3, at[0], at[1], at[2], ours[model][game.size() / 2][0]));
      }
      if (missed_other * 2 > game.size() * 3) ++wrong_form_fails[model];
    }
    rules_fit = rules_fit && (!table_has_rules || row.rule == (row.standard ? 0.f : 1.f));
  }
  Bar(10, right[0] == 52, Text("the standard model: colour ^ 2 x (1 - reflectance) is the game's ambient in %zu of 52 draws (26 shaders, HDR on and off)", right[0]));
  Bar(10, right[1] == 48, Text("the skin model: the colour as it is is the game's ambient in %zu of 48 draws (24 shaders); furthest %.2e", right[1], most));
  Bar(10, wrong_form_fails[0] == 52 && wrong_form_fails[1] == 48,
      Text("control: with the other model's colour %zu + %zu draws miss at most channels (the old form on the skin model)", wrong_form_fails[0], wrong_form_fails[1]));
  Bar(10, rules_fit, table_has_rules ? "the table names each row's model right" : "OPEN: the table (addon.cpp) names no row's model yet");
  clean();
}

// ---- 13. Ray Reconstruction's guides ----
void Guides() {
  const Scene scene = MakeScene({.width = 1024, .height = 768});
  ComPtr<ID3D11ComputeShader> shader;
  Need(SUCCEEDED(device->CreateComputeShader(__aa_rr_guides_models.data(), __aa_rr_guides_models.size(), nullptr, &shader)), "the guides' shader");
  std::vector<uint32_t> bytes(size_t{scene.width} * scene.height, 0x00FFFFFFu);
  const Texture white = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, bytes.data(), 4);  // F0 = channel 2's alpha, no flags
  for (uint32_t& texel : bytes) texel = static_cast<uint32_t>(random());
  const Texture masks = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, bytes.data(), 4);
  std::array guides = {Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS), Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS),
                       Make(scene.width, scene.height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS), Make(scene.width, scene.height, DXGI_FORMAT_R8_UNORM, ALL_BINDS)};
  const auto albedo_bytes = [](const Texture& guide) { return tw_test::AlbedoBytes<std::array<uint8_t, 4>>(Read<std::array<float, 4>>(guide.texture.Get())); };
  std::array<float, 32> camera = {};
  for (size_t index = 0; index < 4; ++index) camera[index * 5] = 1.f;
  const auto constants = Constants(camera.data(), sizeof(camera));
  const auto colours = Read<std::array<uint8_t, 4>>(scene.gbuffer[1].texture.Get());
  const auto dispatch = [&](const Texture& channel_2, const Texture& channel_3, ID3D11ShaderResourceView* stencil) {
    context->ClearState();
    const std::array<ID3D11ShaderResourceView*, 3> inputs = {scene.gbuffer[0].srv.Get(), channel_2.srv.Get(), channel_3.srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 4> outputs = {guides[0].uav.Get(), guides[1].uav.Get(), guides[2].uav.Get(), guides[3].uav.Get()};
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->CSSetShaderResources(0, 3, inputs.data());
    context->CSSetShaderResources(11, 1, &stencil);
    context->CSSetUnorderedAccessViews(0, 4, outputs.data(), nullptr);
    context->Dispatch((scene.width + 7) / 8, (scene.height + 7) / 8, 1);
  };
  dispatch(scene.gbuffer[1], white, nullptr);
  const auto grey = albedo_bytes(guides[1]);
  const auto plain_roughness = Read<uint8_t>(guides[3].texture.Get());
  for (const bool bound : {true, false}) {
    dispatch(scene.gbuffer[1], masks, bound ? twattila::material_id::Stencil(device.Get(), scene.depth_view.Get()) : nullptr);
    const auto got = albedo_bytes(guides[0]);
    const auto specular = albedo_bytes(guides[1]);
    const auto roughness = Read<uint8_t>(guides[3].texture.Get());
    // Standard, skin; the skin whose mask has the water flag's bit.
    std::array<size_t, 2> right = {};
    std::array<size_t, 2> pixels = {};
    std::array<size_t, 2> flagged = {};
    for (size_t index = 0; index < got.size(); ++index) {
      const uint32_t game_model = scene.stencil[index] & 15u;
      const size_t skin = game_model == 3 ? 1 : 0;
      const bool flag = ((bytes[index] >> 24) & 4u) != 0;
      const bool water = flag && (!bound || game_model <= 1);
      double furthest = 0;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double colour = colours[index][channel] / 255.0;
        const double standard = water ? 0.0 : colour * colour * (1.0 - colours[index][3] / 255.0);
        const double wanted = (skin != 0 ? colour : standard);
        furthest = std::max(furthest, std::abs(got[index][channel] - wanted * 255.0));
      }
      const bool own = (skin != 0 ? specular[index] == grey[index] && roughness[index] == plain_roughness[index] : (roughness[index] == 8) == water);
      const size_t fits = (furthest <= 0.6 && own) ? 1 : 0;
      ++pixels[skin];
      right[skin] += fits;
      if (skin != 0 && flag) {
        ++flagged[0];
        flagged[1] += fits;
      }
    }
    if (bound) {
      Bar(13, right == pixels && flagged[0] > 1000, Text("the guides: %zu of %zu standard and %zu of %zu skin pixels hold the game's surface; of %zu skin pixels with the water flag's bit in their mask %zu",
                                                         right[0], pixels[0], right[1], pixels[1], flagged[0], flagged[1]));
    } else {
      Bar(13, right[0] == pixels[0] && right[1] * 2 < pixels[1], Text("control: without the stencil %zu of %zu skin pixels do", right[1], pixels[1]));
    }
  }
  constexpr std::array<uint8_t, 8> DARK = {0, 0, 0, 0, 1, 2, 11, 200};
  std::vector<std::array<uint8_t, 4>> dark(bytes.size());
  for (auto& texel : dark) {
    const uint32_t bits = random();
    texel = {DARK[bits & 7u], DARK[(bits >> 3) & 7u], DARK[(bits >> 6) & 7u], DARK[(bits >> 9) & 7u]};
    if ((bits & 0x7000u) == 0) {
      texel = {};
    }
  }
  const Texture blacks = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, dark.data(), 4);
  for (size_t guide = 0; guide < 2; ++guide) guides[guide] = Make(scene.width, scene.height, DXGI_FORMAT_R11G11B10_FLOAT, ALL_BINDS);
  dispatch(blacks, masks, twattila::material_id::Stencil(device.Get(), scene.depth_view.Get()));
  const auto unpacked = [](const Texture& guide) {
    const auto words = Read<uint32_t>(guide.texture.Get());
    std::vector<DirectX::XMFLOAT3> values(words.size());
    std::ranges::transform(words, values.begin(), [](uint32_t word) {
      const DirectX::PackedVector::XMFLOAT3PK packed(word);
      DirectX::XMFLOAT3 value = {};
      DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed));
      return value;
    });
    return values;
  };
  const auto diffuse = unpacked(guides[0]);
  const auto specular = unpacked(guides[1]);
  size_t both_black = 0;
  size_t both_zero = 0;
  size_t raised = 0;
  size_t off = 0;
  for (size_t index = 0; index < diffuse.size(); ++index) {
    const uint32_t game_model = scene.stencil[index] & 15u;
    const bool skin = game_model == 3;
    const bool water = game_model <= 1 && ((bytes[index] >> 24) & 4u) != 0;
    const std::array<double, 3> got = {diffuse[index].x, diffuse[index].y, diffuse[index].z};
    const std::array<double, 3> beside = {specular[index].x, specular[index].y, specular[index].z};
    std::array<double, 3> own = {};
    double mean = 0;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double colour = dark[index][channel] / 255.0;
      own[channel] = skin ? colour : (water ? 0.0 : colour * colour * (1.0 - dark[index][3] / 255.0));
      mean += (own[channel] + beside[channel]) / 3.0;
    }
    both_black += (mean == 0.0) ? 1 : 0;
    both_zero += (got == std::array<double, 3>{} && beside == std::array<double, 3>{}) ? 1 : 0;
    if (std::abs(mean - 0.0001) < 0.000004) continue;  // the specular one is read after its rounding
    const double added = (mean < 0.0001) ? 0.0001 : 0.0;
    raised += (added != 0.0) ? 1 : 0;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double wanted = own[channel] + added;
      // One step of the format at this value: 6 bits of mantissa (blue 5) under the value's power of 2, whose least is 2^-14.
      const double step = std::ldexp(1.0, std::ilogb(std::max(wanted, 0x1p-14)) - (channel == 2 ? 5 : 6));
      off += ((wanted == 0.0) ? got[channel] == 0.0 : std::abs(got[channel] - wanted) <= step) ? 0 : 1;
    }
  }
  Bar(13, both_black > 1000 && both_zero == 0 && raised >= both_black && off == 0,
      Text("the guides in R11G11B10_FLOAT: %zu black surfaces without a reflectance, %zu pixels with both albedos 0, %zu raised, %zu channels off", both_black, both_zero, raised, off));
  context->ClearState();
}

// ---- 23. The campaign's painted overlay ----
void PaintedOverlays() {
  auto& share = twattila::view_share::internal::frame_share_x;
  auto& display_width = twattila::view_share::internal::display_width;
  auto& display_height = twattila::view_share::internal::display_height;
  const float game_share = share.load();
  const std::array<uint32_t, 2> game_display = {display_width.load(), display_height.load()};
  const D3D11_SAMPLER_DESC nearest = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Need(SUCCEEDED(device->CreateSamplerState(&nearest, &sampler)), "the overlay's sampler");
  D3D11_SAMPLER_DESC wrapping = nearest;
  wrapping.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
  ComPtr<ID3D11SamplerState> game_sampler;
  Need(SUCCEEDED(device->CreateSamplerState(&wrapping, &game_sampler)), "the game's sampler");

  for (const float render_share : {1.f, 0.5f}) {
    Scene scene = MakeScene({.render_share = render_share});
    share.store(render_share < 1.f ? render_share : 0.f);
    display_width.store(scene.width);
    display_height.store(scene.height);
    // Ground at random, and a world whose x and z are the view's plane, its height the depth's: below 0 in the picture's upper third.
    // Three of four pixels are ground (chosen before the first run, by the count): at half the render scale only 23 of the view's 72 rows
    // lie above 0 and one of the two draws has the overlay, so with half of the pixels ground 8 % of the lit ones could change at all.
    std::vector<uint32_t> flags(size_t{scene.width} * scene.height);
    for (uint32_t& texel : flags) {
      texel = static_cast<uint32_t>(random());
      texel |= (texel >> 1) & (1u << 24);
    }
    scene.gbuffer[2] = Make(scene.width, scene.height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, flags.data(), 4);
    scene.camera_values[21 * 4 + 0] = 1.f;
    scene.camera_values[22 * 4 + 2] = 1.f;
    scene.camera_values[22 * 4 + 3] = -0.55f;
    scene.camera_values[23 * 4 + 1] = 1.f;
    scene.camera_values[24 * 4 + 3] = 1.f;
    scene.camera = Constants(scene.camera_values.data(), static_cast<UINT>(scene.camera_values.size() * 4));
    // Projected onto itself: the overlay covers the view (registers: columns). Whole: 8 x 8 texels; at half the render scale a texel a pixel.
    std::vector<float> projection(4 * 5, 0.f);
    projection[0 * 4 + 0] = 1.f;
    projection[1 * 4 + 2] = 1.f;
    projection[3 * 4 + 3] = 1.f;
    const auto constants = Constants(projection.data(), static_cast<UINT>(projection.size() * 4));
    projection[0] = 0.f;
    const auto other_constants = Constants(projection.data(), static_cast<UINT>(projection.size() * 4));
    const UINT columns = render_share < 1.f ? scene.width : 8;
    const UINT rows = render_share < 1.f ? scene.height : 8;
    struct Painted {
      std::vector<uint32_t> texels;
      Texture texture;
      Overlay bound;
    };
    std::array<Painted, 2> painted;
    for (Painted& one : painted) {
      one.texels.resize(size_t{columns} * rows);
      for (uint32_t& texel : one.texels) texel = static_cast<uint32_t>(random());
      one.texture = Make(columns, rows, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, one.texels.data(), 4);
      one.bound = {.view = one.texture.srv.Get(), .sampler = sampler.Get(), .constants = constants.Get()};
    }
    const auto light_of = [&](std::vector<Sun> suns, int form, const std::function<void(size_t)>& between = {}) {
      for (Sun& sun : suns) sun.black = true;
      return Read<Float4>(RunFrame(scene, suns, form, DXGI_FORMAT_R32G32B32A32_FLOAT, between).texture.Get());
    };
    // The share of the added light the overlay of the pixel's draw leaves there.
    const auto kept = [&](const std::vector<Sun>& suns, UINT x, UINT y) {
      const size_t at = size_t{y} * scene.width + x;
      if (((flags[at] >> 24) & 1u) == 0u || y <= scene.height / 3) return 1.f;
      for (const Sun& sun : suns) {
        if (sun.overlay == nullptr || !Covered(sun, scene.stencil[at])) continue;
        const Painted& one = painted[sun.overlay == &painted[1].bound ? 1 : 0];
        const UINT column = render_share < 1.f ? x : x * columns / scene.view_width;
        const UINT row = render_share < 1.f ? y : y * rows / scene.view_height;
        return static_cast<float>(one.texels[size_t{row} * columns + column] >> 24) / 255.f;
      }
      return 1.f;
    };
    Sun slm_painted = SLM;
    slm_painted.overlay = &painted[0].bound;
    Sun skin_painted = SKINLM;
    skin_painted.overlay = &painted[1].bound;
    const auto plain = light_of({SLM, SKINLM}, module::FORM_TWIN);
    const auto plain_composite = light_of({SLM, SKINLM}, module::FORM_COMPOSITE);
    struct Case {
      const char* name;
      std::vector<Sun> suns;
    };
    const std::vector<Case> cases = {{"on the run's first draw", {slm_painted, SKINLM}},
                                     {"on its second", {SKINLM, slm_painted}},
                                     {"on both", {slm_painted, skin_painted}},
                                     {"on one that ends a run without any", {SLM, slm_painted, SKINLM}}};
    for (const Case& one : cases) {
      for (const int form : {module::FORM_TWIN, module::FORM_COMPOSITE}) {
        // RunFrame ends the last run itself: a run ended by a draw is not counted there, the light says it.
        const auto light = light_of(one.suns, form);
        const auto& without = form == module::FORM_TWIN ? plain : plain_composite;
        double most = 0;
        size_t lit = 0;
        size_t changed = 0;
        for (UINT y = 0; y < scene.view_height; ++y) {
          for (UINT x = 0; x < scene.view_width; ++x) {
            const size_t at = size_t{y} * scene.width + x;
            if (!Covered(SLM, scene.stencil[at]) && !Covered(SKINLM, scene.stencil[at])) continue;
            const float wanted = kept(one.suns, x, y);
            ++lit;
            changed += wanted < 1.f ? 1 : 0;
            for (size_t channel = 0; channel < 3; ++channel) {
              const double before = without[at][channel];
              most = std::max(most, std::abs(light[at][channel] - before * wanted) / std::max(before, 1e-6));
            }
          }
        }
        Bar(23, most <= 1e-5 && changed * 10 >= lit && lit > 0,
            Text("share %.2f, %s, %s: %.1e from the light x the overlay's share at most, %zu of %zu lit pixels change", render_share, one.name,
                 form == module::FORM_TWIN ? "per draw" : "composite", most, changed, lit));
      }
    }
    // Nothing painted.
    const std::vector<uint32_t> clear(size_t{columns} * rows, 0xFF336699u);
    const Texture unpainted = Make(columns, rows, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, clear.data(), 4);
    constexpr uint32_t STAND_IN = 0u;
    const Texture stand_in = Make(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS, &STAND_IN, 4);
    const std::vector<std::pair<const char*, Overlay>> nothing = {
        {"an alpha of 1", {unpainted.srv.Get(), sampler.Get(), constants.Get()}},
        {"the 1 x 1 stand-in", {stand_in.srv.Get(), sampler.Get(), constants.Get()}},
        {"an empty slot", {nullptr, sampler.Get(), constants.Get()}},
        {"no constants", {painted[0].texture.srv.Get(), sampler.Get(), nullptr}}};
    for (const auto& [name, overlay] : nothing) {
      Sun sun = SLM;
      sun.overlay = &overlay;
      Bar(23, light_of({sun, SKINLM}, module::FORM_TWIN) == plain && light_of({sun, SKINLM}, module::FORM_COMPOSITE) == plain_composite,
          Text("share %.2f, %s: the light without an overlay", render_share, name));
    }
    // Its constants written after the run's last draw, as the game may before the run ends.
    const auto expected = light_of({slm_painted, SKINLM}, module::FORM_COMPOSITE);
    const auto written = light_of({slm_painted, SKINLM}, module::FORM_COMPOSITE, [&](size_t index) {
      if (index == 1) context->CopyResource(constants.Get(), other_constants.Get());
    });
    Bar(23, written == expected && expected != plain_composite, Text("share %.2f: its constants written after the run's last draw change nothing", render_share));
    // The slots; the constants hold the other projection from here on, only the state counts.
    for (const int form : {module::FORM_TWIN, module::FORM_COMPOSITE}) {
      Texture light = Make(scene.width, scene.height, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
      SetForm(&light, form);
      twattila::material_id::Update();
      SetFrame(scene, light);
      context->PSSetShaderResources(53, 1, scene.share.srv.GetAddressOf());
      context->PSSetSamplers(15, 1, game_sampler.GetAddressOf());
      context->PSSetConstantBuffers(8, 1, scene.camera.GetAddressOf());
      context->CSSetShaderResources(53, 1, scene.share.srv.GetAddressOf());
      context->CSSetSamplers(15, 1, game_sampler.GetAddressOf());
      context->CSSetConstantBuffers(8, 1, scene.camera.GetAddressOf());
      DrawSun(scene, light, slm_painted);
      const bool ran = End();
      std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
      std::array<ComPtr<ID3D11SamplerState>, 2> samplers;
      std::array<ComPtr<ID3D11Buffer>, 2> buffers;
      context->PSGetShaderResources(53, 1, &views[0]);
      context->PSGetSamplers(15, 1, &samplers[0]);
      context->PSGetConstantBuffers(8, 1, &buffers[0]);
      context->CSGetShaderResources(53, 1, &views[1]);
      context->CSGetSamplers(15, 1, &samplers[1]);
      context->CSGetConstantBuffers(8, 1, &buffers[1]);
      bool same = ran == (form == module::FORM_COMPOSITE);
      for (size_t stage = 0; stage < 2; ++stage) {
        same = same && views[stage] == scene.share.srv && samplers[stage] == game_sampler && buffers[stage] == scene.camera;
      }
      Bar(23, same, Text("share %.2f, %s: t53, s15 and b8 are the game's", render_share, form == module::FORM_TWIN ? "per draw" : "composite"));
    }
  }
  share.store(game_share);
  display_width.store(game_display[0]);
  display_height.store(game_display[1]);
}

#include "moving.hpp"

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash loses no line
  Need(argc > 2, "tests.exe <repository root> <the game's shader dump> [moving [<row> | debug]]");
  const bool moving_alone = argc > 3;
  const std::string moving_row = (argc > 4 ? argv[4] : "");
  // False where the embed folder is older than the history that follows what moves: every bar would judge the build before.
  Need(twattila::light_bounce::internal::OWN_MOTION_BUILT, "OWN_MOTION_BUILT: light_bounce_resolve_motion among the embedded shaders");
  const std::string root(argv[1]);
  attila_folder = std::wstring(root.begin(), root.end()) + L"\\src\\games\\twattila\\";
  const auto adapter = tw_test::Adapter();
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  Need(adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (moving_row == "debug" ? D3D11_CREATE_DEVICE_DEBUG : 0u), &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context)),
       "a D3D11.1 device");
  mock_device.native = device;
  commands.owner = &mock_device;
  commands.native = context;
  Need(SUCCEEDED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, &shaders.full_screen)), "the vertex shader");
  shaders.sun = Pixel(SHADERS, "SunPs");
  shaders.colour = Pixel(SHADERS, "DepthPs");
  shaders.read1 = Pixel(SHADERS, "Read1Ps");
  shaders.read6 = Pixel(SHADERS, "Read6Ps");
  shaders.copy_depth = Pixel(SHADERS, "CopyDepthPs");
  const auto read3 = Compile(SHADERS, "Read3Cs", "cs_5_0");
  Need(SUCCEEDED(device->CreateComputeShader(read3->GetBufferPointer(), read3->GetBufferSize(), nullptr, &shaders.read3)), "Read3Cs");
  shaders.references = {Pixel(REFERENCE, "main"), Pixel((std::string("#define SKIN\n") + REFERENCE).c_str(), "main")};

  if (moving_alone) {
    constexpr std::string_view CALLERS = "callers=";
    if (moving_row.starts_with(CALLERS)) return moving::FaultyCallers(moving_row.substr(CALLERS.size()));
    moving::Run(moving_row);
    Need(device->GetDeviceRemovedReason() == S_OK, "the device");
    std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
  }
  OneTexel();
  Forms();
  NextCommand();
  OrderAndCamera();
  Ends();
  Twin();
  Prepared();
  Faces();
  Finished();
  SurfacesAlone();
  Levels();
  OnDemand();
  LevelsOfTheView();
  PaintedOverlays();

#if defined(RENODX_NRD_D3D11)
  Nrd();
#endif
  Models(root, argv[2]);
  Guides();
  Plants();  // last but for the later bars: the ones before it keep their random scenes
  SampledColour();
  // ---- 9. The bounce rays' reach ----
  const auto& preset = twattila::graphics_page::RAYS_PRESET;
  const auto reach = std::ranges::find(preset, "PathTracedUnifiedRange", &twattila::graphics_page::Values::value_type::first);
  Bar(9, reach != preset.end() && reach->second == 0.f, Text("the preset's Range is at place %.0f (0: no limit)", reach != preset.end() ? reach->second : -1.f));
  module::DropRun();
  Need(device->GetDeviceRemovedReason() == S_OK, "the device");
  std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
