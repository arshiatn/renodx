// Bar 27 of the Light Bounce composite's test (tests.cpp): the light buffer's twin with the game's MSAA, under the real ReShade with the
// resource upgrade's own events. The game's side here draws, resolves, copies, binds and lets go of its textures as the game does; the
// module (light_bounce.hpp) hears it through ReShade alone, but for TorchesJoinLight, which a sun or torch draw calls.
// The form is NVIDIA's [KickstartRT_Sample_Main.cpp:135-163, :4501-4522]: the light RGBA16F with samples, drawn into, one resolve into an
// RGBA16F picture, everything after it reads that. Written before any number, for 2, 4 and 8 samples:
//  R1. After the first present the light's clone is RGBA16F with the light's samples, quality level 0 and no unordered access; a slot that held
//      the game's view, or target 3 beside three G-buffer targets and a depth with samples, holds the clone's, and a draw into the target that
//      nobody bound anew arrives in it.
//  R2. Light from 1/64 to 8 under eight additive layers of 0.1 to 1 % of it: at least 95 % of their sum arrives in the resolved picture in every
//      channel, mean error of the picture under 0.05 %, largest under 0.5 %; in the game's own format under half arrives (the control).
//  R3. An edge (half of a pixel's samples of another surface): the resolved pixel is the samples' mean within one 16-bit step.
//  R4. The first frame after the switch, the resolved picture held in a slot since the frame before: before the resolve the slot reads last
//      frame's picture bit for bit, after it this frame's in RGBA16F. A second picture that comes three frames later, held as a target with a
//      one-sample depth over the resolve: a blended draw into it, and one with it bound anew, are both in what the next reader's slot reads.
//      A resolve into a one-sample light that had a twin, and into a picture that is no render target: RGBA16F, no refusal.
//  R5. (a) The Light Bounce off: the game's resolved picture holds the twin's last one within its format's step, every slot the game's own; on
//      again: the twin on again. (b) Other samples, new textures and no swap chain event, with the Light Bounce on and off: one present later
//      both old clones are gone, and a one-sample light gets its composite. (c) A refused light let go: no refusal a present later.
//      (e) The resolved picture alone made anew: the light's twin stays, the next resolve is RGBA16F.
//      (f) A light let go between its last draw and the present: not looked at, no line.
//  R6. A negative light in half of the samples: printed, no bar (the game's format cuts it at 0 in each sample).
//  R7. A light of another quality level, or one the game copies: one line, the picture as the game's own. Copied after the switch: one line, from
//      the next frame on the game's own. No resolve for two frames: no line, the third frame's resolve is RGBA16F.
//  D3D11's debug layer silent in all of it (warnings and worse). The video memory at 3840 x 2160 is printed (365 MB with 4 samples, 630 MB with
//  8 of the design's, 33 MB of them the Light Bounce's own copy, which is not made here).
// samples.exe: beside a ReShade64.dll named dxgi.dll, whose ReShade.log it reads (named d3d11.dll it takes the place of the one whose
// D3D11Core* exports the debug layer imports: no device). samples.exe time: the cost instead (for a quiet PC alone).
#define RENODX_TW_TRACED_GI_FORM
#define ImTextureID ImU64
// Every assert below comes to CheckFell: the C library's own ends the program at once, past the crash filter in main, and the rows after it are
// never judged. The add-on's build has none (NDEBUG) and goes on.
#define _wassert CheckFell
extern "C" void __cdecl CheckFell(const wchar_t* check, const wchar_t* file, unsigned line);

#include <windows.h>
#include <d3d11_4.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "src/games/twattila/light_bounce.hpp"
#include "src/utils/resource_upgrade.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Light Bounce samples test";

using Microsoft::WRL::ComPtr;
namespace bounce = twattila::light_bounce;
namespace module = twattila::light_bounce::internal;
namespace resource = renodx::utils::resource;
namespace upgrade = renodx::utils::resource::upgrade;

namespace {

using Float4 = std::array<float, 4>;
constexpr UINT SIDE = 64;
constexpr UINT LAYERS = 8;
constexpr UINT HELD_SLOT = 5;   // the resolved picture's, over the frame's end
constexpr UINT LIGHT_SLOT = 6;  // the light's own, with samples
constexpr float OTHER_SURFACE = 3.f;

ComPtr<ID3D11Device> native_device;
resource::ResourceUpgradeInfo rule = {
    .old_format = reshade::api::format::r11g11b10_float,
    .new_format = reshade::api::format::r16g16b16a16_float,
    .ignore_size = true,
    .use_resource_view_cloning = true,
    .use_resource_view_hot_swap = true,
    .usage_set = static_cast<uint32_t>(reshade::api::resource_usage::unordered_access),
    .usage_include = reshade::api::resource_usage::render_target | reshade::api::resource_usage::resolve_dest,
};

void OnInitDevice(reshade::api::device* device) {
  native_device = reinterpret_cast<ID3D11Device*>(device->get_native());
  upgrade::SetUpgradeInfos(device, {&rule, 1});
}

int failures = 0;
std::atomic<int> checks_fallen = 0;
void Bar(bool passed, const std::string& what) {
  failures += passed ? 0 : 1;
  std::printf("%s bar 27: %s\n", passed ? "PASS" : "FAIL", what.c_str());
}
void Need(bool made, const char* what) {
  if (made) return;
  std::printf("SETUP FAILED: %s\n", what);
  std::exit(2);
}
std::string Text(const char* format, auto... values) {
  std::array<char, 512> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

// How often ReShade's log has `text`.
int Lines(const std::string& text) {
  std::ifstream file("ReShade.log");
  Need(file.is_open(), "ReShade.log beside this program");
  int count = 0;
  for (std::string line; std::getline(file, line);) count += line.find(text) != std::string::npos ? 1 : 0;
  return count;
}

ComPtr<ID3D11Device> game;  // ReShade's proxy, as the game has it
ComPtr<ID3D11DeviceContext> game_context;
ComPtr<ID3D11DeviceContext> native;
ComPtr<ID3D11InfoQueue> messages;
mock::Device mock_device;
mock::Swapchain swapchain;

constexpr const char* SHADERS = R"(
Texture2D<float4> t_light : register(t0);
Texture2D<float4> t_added : register(t1);
cbuffer Frame : register(b0) { float scale; };
float4 FullScreen(uint vertex : SV_VertexID) : SV_Position { return float4(vertex == 2 ? 3.f : -1.f, vertex == 1 ? 3.f : -1.f, 0.f, 1.f); }
float4 Sun(float4 position : SV_Position) : SV_Target0 { return float4(t_light.Load(int3(position.xy, 0)).rgb * scale, 1.f); }
float4 Added(float4 position : SV_Position) : SV_Target0 { return float4(t_added.Load(int3(position.xy, 0)).rgb * scale, 1.f); }
void River(float4 position : SV_Position, out float4 o0 : SV_Target0, out float4 o1 : SV_Target1, out float4 o2 : SV_Target2, out float4 o3 : SV_Target3) {
  o0 = o1 = o2 = 0.f;
  o3 = float4(t_added.Load(int3(position.xy, 0)).rgb * scale, 1.f);
}
float4 Flat(float4 position : SV_Position) : SV_Target0 { return float4(scale.xxx, 1.f); }
)";
// Every sample of a picture as fp32, a pixel's beside each other.
constexpr const char* READER = R"(
#ifdef SAMPLES
Texture2DMS<float4> t_picture : register(t0);
#else
Texture2D<float4> t_picture : register(t0);
#endif
RWStructuredBuffer<float4> u_texels : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint width, height, count = 1;
#ifdef SAMPLES
  t_picture.GetDimensions(width, height, count);
#else
  t_picture.GetDimensions(width, height);
#endif
  for (uint index = 0; index < count; ++index) {
#ifdef SAMPLES
    u_texels[(id.y * width + id.x) * count + index] = t_picture.Load(id.xy, index);
#else
    u_texels[id.y * width + id.x] = t_picture.Load(int3(id.xy, 0));
#endif
  }
}
)";

ComPtr<ID3DBlob> Compile(const char* text, const char* entry, const char* target, const char* define = nullptr) {
  const std::array<D3D_SHADER_MACRO, 2> defines = {{{define, "1"}, {nullptr, nullptr}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text, std::strlen(text), nullptr, define != nullptr ? defines.data() : nullptr, nullptr, entry, target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    Need(false, entry);
  }
  return code;
}

struct Pipeline {
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> sun;
  ComPtr<ID3D11PixelShader> added;
  ComPtr<ID3D11PixelShader> river;
  ComPtr<ID3D11PixelShader> flat;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11Buffer> constants;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> inputs;  // the light, a layer
  std::array<ComPtr<ID3D11ComputeShader>, 2> readers;      // of one sample, of more
} pipeline;
std::vector<Float4> light_values;
std::vector<Float4> layer_values;

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> read;
};
Picture Make(DXGI_FORMAT format, UINT samples, UINT quality = 0, UINT width = SIDE, UINT height = SIDE) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, format, {samples, quality}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  Picture made;
  Need(SUCCEEDED(game->CreateTexture2D(&desc, nullptr, &made.texture)) && SUCCEEDED(game->CreateRenderTargetView(made.texture.Get(), nullptr, &made.target))
           && SUCCEEDED(game->CreateShaderResourceView(made.texture.Get(), nullptr, &made.read)),
       "a picture");
  return made;
}
ComPtr<ID3D11DepthStencilView> MakeDepth(UINT samples, UINT quality = 0) {
  const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_D24_UNORM_S8_UINT, {samples, quality}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> view;
  Need(SUCCEEDED(game->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(game->CreateDepthStencilView(texture.Get(), nullptr, &view)), "a depth");
  return view;
}

// The game's pictures of one anti-aliasing setting.
struct Game {
  UINT samples;
  UINT quality = 0;
  Picture light = Make(DXGI_FORMAT_R11G11B10_FLOAT, samples, quality);
  Picture resolved = Make(DXGI_FORMAT_R11G11B10_FLOAT, 1);
  std::array<Picture, 3> gbuffer = {Make(DXGI_FORMAT_R8G8B8A8_UNORM, samples, quality), Make(DXGI_FORMAT_R8G8B8A8_UNORM, samples, quality),
                                    Make(DXGI_FORMAT_R8G8B8A8_UNORM, samples, quality)};
  ComPtr<ID3D11DepthStencilView> depth = MakeDepth(samples, quality);
  ComPtr<ID3D11DepthStencilView> overlay_depth = MakeDepth(1);
};

void Draw(ID3D11PixelShader* shader, float scale, bool adds, UINT sample_mask = UINT_MAX) {
  const Float4 constants = {scale, 0.f, 0.f, 0.f};
  game_context->UpdateSubresource(pipeline.constants.Get(), 0, nullptr, constants.data(), 0, 0);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, SIDE, SIDE, 0.f, 1.f};
  game_context->RSSetViewports(1, &viewport);
  game_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  game_context->VSSetShader(pipeline.full_screen.Get(), nullptr, 0);
  game_context->PSSetShader(shader, nullptr, 0);
  game_context->PSSetConstantBuffers(0, 1, pipeline.constants.GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 2> inputs = {pipeline.inputs[0].Get(), pipeline.inputs[1].Get()};
  game_context->PSSetShaderResources(0, 2, inputs.data());
  game_context->OMSetBlendState(adds ? pipeline.add.Get() : nullptr, nullptr, sample_mask);
  game_context->OMSetDepthStencilState(pipeline.no_depth.Get(), 0);
  game_context->Draw(3, 0);
}
void BindSlot(UINT slot, const Picture* picture) {
  ID3D11ShaderResourceView* const view = picture != nullptr ? picture->read.Get() : nullptr;
  game_context->PSSetShaderResources(slot, 1, &view);
}
void BindRiver(const Game& scene) {
  const std::array<ID3D11RenderTargetView*, 4> targets = {scene.gbuffer[0].target.Get(), scene.gbuffer[1].target.Get(), scene.gbuffer[2].target.Get(),
                                                          scene.light.target.Get()};
  game_context->OMSetRenderTargets(4, targets.data(), scene.depth.Get());
}

// The card's work so far is done.
void WaitForCard() {
  const D3D11_QUERY_DESC desc = {D3D11_QUERY_EVENT, 0};
  ComPtr<ID3D11Query> done;
  Need(SUCCEEDED(native_device->CreateQuery(&desc, &done)), "a query");
  native->End(done.Get());
  native->Flush();
  while (native->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) Sleep(1);
}

// A frame's light: cleared, the sun, eight layers, the last half of them beside the G-buffer. `split`: half of each pixel's samples from another
// surface, OTHER_SURFACE times as bright.
// The waits: without them the driver (595.79) lets the light's draws as target 0 and as target 3 overtake each other in pictures this small and
// loses some, in the game's format and in RGBA16F, on a plain device too (1024 x 1024: none lost).
void DrawLight(const Game& scene, float scale, bool split = false) {
  WaitForCard();
  BindSlot(LIGHT_SLOT, nullptr);
  constexpr Float4 NOTHING = {0.f, 0.f, 0.f, 0.f};
  game_context->ClearRenderTargetView(scene.light.target.Get(), NOTHING.data());
  game_context->OMSetRenderTargets(1, scene.light.target.GetAddressOf(), scene.depth.Get());
  const UINT half = (1u << (scene.samples / 2)) - 1u;
  Draw(pipeline.sun.Get(), scale, false, split ? half : UINT_MAX);
  if (split) Draw(pipeline.sun.Get(), scale * OTHER_SURFACE, false, ~half);
  bounce::TorchesJoinLight(native.Get());
  for (UINT layer = 0; layer < LAYERS / 2; ++layer) Draw(pipeline.added.Get(), scale, true);
  WaitForCard();
  BindRiver(scene);
  for (UINT layer = LAYERS / 2; layer < LAYERS; ++layer) Draw(pipeline.river.Get(), scale, true);
}
void Resolve(const Game& scene, const Picture& into) {
  game_context->ResolveSubresource(into.texture.Get(), 0, scene.light.texture.Get(), 0, DXGI_FORMAT_R11G11B10_FLOAT);
}
void Present(bool light_bounce_on = true) { bounce::Update(&swapchain, {.strength = light_bounce_on ? 1.f : 0.f}); }

ComPtr<ID3D11Texture2D> CloneOf(const Picture& picture, bool* on = nullptr) {
  ComPtr<ID3D11Texture2D> clone;
  resource::GetResourceInfo({reinterpret_cast<uint64_t>(picture.texture.Get())}, [&](const resource::ResourceInfo& info) {
    clone = reinterpret_cast<ID3D11Texture2D*>(info.clone.handle);
    if (on != nullptr) *on = info.clone_enabled;
  });
  return clone;
}
bool IsOn(const Picture& picture) {
  bool on = false;
  return CloneOf(picture, &on) != nullptr && on;
}
D3D11_TEXTURE2D_DESC DescOf(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  if (texture != nullptr) texture->GetDesc(&desc);
  return desc;
}

// The native device's word: what is bound, and a picture's texels, with no event for the add-on.
ComPtr<ID3D11Texture2D> InSlot(UINT slot) {
  ComPtr<ID3D11ShaderResourceView> view;
  native->PSGetShaderResources(slot, 1, &view);
  ComPtr<ID3D11Resource> bound;
  if (view) view->GetResource(&bound);
  ComPtr<ID3D11Texture2D> texture;
  if (bound) bound.As(&texture);
  return texture;
}
std::vector<Float4> Read(ID3D11Texture2D* texture) {
  if (texture == nullptr) return {};
  D3D11_TEXTURE2D_DESC desc = DescOf(texture);
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  desc.MiscFlags = 0;
  const size_t count = size_t{desc.Width} * desc.Height * desc.SampleDesc.Count;
  const D3D11_BUFFER_DESC texels = {static_cast<UINT>(count * sizeof(Float4)), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                                    D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Float4)};
  D3D11_BUFFER_DESC back = {static_cast<UINT>(count * sizeof(Float4)), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  ComPtr<ID3D11Texture2D> copy;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11Buffer> staging;
  ComPtr<ID3D11UnorderedAccessView> write;
  Need(SUCCEEDED(native_device->CreateTexture2D(&desc, nullptr, &copy)) && SUCCEEDED(native_device->CreateShaderResourceView(copy.Get(), nullptr, &view))
           && SUCCEEDED(native_device->CreateBuffer(&texels, nullptr, &buffer)) && SUCCEEDED(native_device->CreateBuffer(&back, nullptr, &staging))
           && SUCCEEDED(native_device->CreateUnorderedAccessView(buffer.Get(), nullptr, &write)),
       "a reader's objects");
  native->CopyResource(copy.Get(), texture);
  native->CSSetShader(pipeline.readers[desc.SampleDesc.Count > 1 ? 1 : 0].Get(), nullptr, 0);
  native->CSSetShaderResources(0, 1, view.GetAddressOf());
  native->CSSetUnorderedAccessViews(0, 1, write.GetAddressOf(), nullptr);
  native->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
  ID3D11ShaderResourceView* const no_view = nullptr;
  ID3D11UnorderedAccessView* const no_write = nullptr;
  native->CSSetShaderResources(0, 1, &no_view);
  native->CSSetUnorderedAccessViews(0, 1, &no_write, nullptr);
  native->CSSetShader(nullptr, nullptr, 0);
  native->CopyResource(staging.Get(), buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Need(SUCCEEDED(native->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "a map");
  std::vector<Float4> read(count);
  std::memcpy(read.data(), mapped.pData, count * sizeof(Float4));
  native->Unmap(staging.Get(), 0);
  return read;
}

double Step(double value) {
  const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(value));
  return std::ldexp(1.0, std::max((half >> 10) & 31, 1) - 25);
}
// What a frame of `scale` holds in 64 bits.
double Truth(size_t pixel, size_t channel, double scale) {
  return scale * (double{light_values[pixel][channel]} + LAYERS * double{layer_values[pixel][channel]});
}
// The largest relative distance of a one-sample picture from that; 1 where it is no such picture.
double Apart(const std::vector<Float4>& picture, double scale) {
  if (picture.size() != light_values.size()) return 1.;
  double most = 0;
  for (size_t pixel = 0; pixel < picture.size(); ++pixel) {
    for (size_t channel = 0; channel < 3; ++channel) {
      const double truth = Truth(pixel, channel, scale);
      most = std::max(most, std::abs(picture[pixel][channel] - truth) / truth);
    }
  }
  return most;
}
constexpr double NEAR_FULL = 0.005;  // R2's largest error of an RGBA16F picture
constexpr double NEAR_GAME = 0.2;    // an R11G11B10F one's: every layer lost (8 %) and its step (3 %); another frame's is 25 % or more off at some pixel
bool IsFull(ID3D11Texture2D* texture) { return DescOf(texture).Format == DXGI_FORMAT_R16G16B16A16_FLOAT; }

// Everything the game let go of ends: the device's own list of what waits, its work done.
void Settle() {
  for (int round = 0; round < 3; ++round) WaitForCard();
}
void Reset() {
  game_context->ClearState();
  bounce::OnDestroySwapchain(&swapchain, true);
  Settle();
}
// Holds on to nothing: told when the object it was given to ends. Never freed: an object that a fault keeps lets go of it later.
struct Witness : IUnknown {
  std::atomic<ULONG> references = 1u;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override { return --references; }
  void Watch(ID3D11Texture2D* texture) {
    constexpr GUID WATCHED = {0x6d1f5a02, 0x2b7e, 0x4c1d, {0x9a, 0x55, 0x10, 0x27, 0x3c, 0x4e, 0x88, 0x01}};
    if (texture != nullptr) texture->SetPrivateDataInterface(WATCHED, this);
  }
  bool Ended() const { return references == 1u; }
};

// R1 to R4.
void Frames(UINT samples) {
  Reset();
  // The game's light of the frames without anti-aliasing before it: its twin stays on beside the next one.
  const Picture plain = Make(DXGI_FORMAT_R11G11B10_FLOAT, 1);
  game_context->OMSetRenderTargets(1, plain.target.GetAddressOf(), nullptr);
  Draw(pipeline.sun.Get(), 1.f, false);
  bounce::TorchesJoinLight(native.Get());
  Present();
  Bar(IsOn(plain) && module::runtime.twin.write != nullptr, Text("%u samples: the one-sample light before them has its twin and its composite", samples));

  const int switched = Lines("samples).");
  const int resolved_lines = Lines("its resolved picture too.");
  const int refusals = Lines("stays R11G11B10");
  const Game scene = {.samples = samples};
  const Picture second = Make(DXGI_FORMAT_R11G11B10_FLOAT, 1);
  DrawLight(scene, 1.f);
  Resolve(scene, scene.resolved);
  BindSlot(HELD_SLOT, &scene.resolved);
  if (samples == 2) {
    game_context->OMSetRenderTargets(0, nullptr, nullptr);
    BindSlot(LIGHT_SLOT, &scene.light);
  }
  const auto last_frame = Read(scene.resolved.texture.Get());
  Present();

  const auto twin = CloneOf(scene.light);
  const D3D11_TEXTURE2D_DESC desc = DescOf(twin.Get());
  Bar(IsOn(scene.light) && module::runtime.twin.texture == twin && module::runtime.twin.write == nullptr && desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT
          && desc.SampleDesc.Count == samples && desc.SampleDesc.Quality == 0 && (desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) == 0
          && (desc.BindFlags & D3D11_BIND_RENDER_TARGET) != 0 && Lines("samples).") == switched + 1,
      Text("R1, %u samples: the light's clone on, format %d with %u samples of quality %u, bind flags %x, one line", samples, static_cast<int>(desc.Format),
           desc.SampleDesc.Count, desc.SampleDesc.Quality, desc.BindFlags));
  if (samples == 2) {
    Bar(twin && InSlot(LIGHT_SLOT) == twin, "R1, 2 samples: the slot that held the light holds its clone");
  } else {
    std::array<ComPtr<ID3D11RenderTargetView>, 4> bound;
    std::array<ID3D11RenderTargetView*, 4> pointers = {};
    ComPtr<ID3D11DepthStencilView> depth;
    native->OMGetRenderTargets(4, pointers.data(), &depth);
    for (size_t index = 0; index < bound.size(); ++index) bound[index].Attach(pointers[index]);
    ComPtr<ID3D11Resource> target;
    if (bound[3]) bound[3]->GetResource(&target);
    // Nobody bound it anew: the river's draw alone.
    Draw(pipeline.river.Get(), 32.f, false);
    const auto drawn = Read(twin.Get());
    double most = drawn.empty() ? 1. : 0.;
    for (size_t index = 0; index < drawn.size(); ++index) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const double wanted = 32. * layer_values[index / samples][channel];
        most = std::max(most, std::abs(drawn[index][channel] - wanted) / wanted);
      }
    }
    Bar(target && twin && target.Get() == static_cast<ID3D11Resource*>(twin.Get()) && bound[0] == scene.gbuffer[0].target && bound[2] == scene.gbuffer[2].target
            && depth == scene.depth && most < NEAR_FULL,
        Text("R1, %u samples: target 3 beside the G-buffer is the clone's, a draw into it arrives in every sample (%.4f %% off at most)", samples, most * 100.));
  }

  constexpr float SCALE = 1.37f;
  DrawLight(scene, SCALE);
  Bar(InSlot(HELD_SLOT) == scene.resolved.texture && !last_frame.empty() && Read(scene.resolved.texture.Get()) == last_frame && Apart(last_frame, 1.) < NEAR_GAME,
      Text("R4, %u samples: before the resolve the held slot reads last frame's picture, bit for bit", samples));
  Resolve(scene, scene.resolved);
  const auto shown_texture = InSlot(HELD_SLOT);
  const auto shown = Read(shown_texture.Get());
  Bar(IsFull(shown_texture.Get()) && shown_texture == CloneOf(scene.resolved) && Apart(shown, SCALE) < NEAR_FULL && Lines("its resolved picture too.") == resolved_lines + 1,
      Text("R4, %u samples: after the resolve it reads this frame's in RGBA16F (format %d, %.4f %% off at most), one line", samples,
           static_cast<int>(DescOf(shown_texture.Get()).Format), Apart(shown, SCALE) * 100.));
  // R2: the layers' share that is there, over the light alone.
  if (shown.size() == light_values.size()) {
    std::array<double, 3> arrived = {};
    std::array<double, 3> arrived_before = {};
    std::array<double, 3> sent = {};
    double mean = 0;
    for (size_t pixel = 0; pixel < shown.size(); ++pixel) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const double light = light_values[pixel][channel];
        sent[channel] += LAYERS * double{layer_values[pixel][channel]};
        arrived[channel] += (shown[pixel][channel] / double{SCALE}) - light;
        // The sun's draw alone into the game's format loses up to a step too: this frame's share without it is at most this.
        arrived_before[channel] += last_frame[pixel][channel] - light;
        mean += (shown[pixel][channel] / Truth(pixel, channel, SCALE)) - 1.;
      }
    }
    mean /= static_cast<double>(shown.size() * 3);
    bool enough = std::abs(mean) < 0.0005 && Apart(shown, SCALE) < NEAR_FULL;
    bool control = true;
    for (size_t channel = 0; channel < 3; ++channel) {
      arrived[channel] /= sent[channel];
      arrived_before[channel] /= sent[channel];
      enough = enough && arrived[channel] >= 0.95 && arrived[channel] <= 1.05;
      control = control && arrived_before[channel] < 0.5;
    }
    Bar(enough, Text("R2, %u samples: %.2f / %.2f / %.2f %% of eight layers of 0.1 to 1 %% arrive in red / green / blue, the picture %.4f %% off in the mean", samples,
                     arrived[0] * 100., arrived[1] * 100., arrived[2] * 100., mean * 100.));
    Bar(control, Text("R2, %u samples, CONTROL the game's own format: %.2f / %.2f / %.2f %%", samples, arrived_before[0] * 100., arrived_before[1] * 100.,
                      arrived_before[2] * 100.));
  } else {
    Bar(false, "R2: no resolved picture");
  }
  Present();

  // R3, the next frame.
  DrawLight(scene, 1.f, true);
  Resolve(scene, scene.resolved);
  const auto samples_drawn = Read(CloneOf(scene.light).Get());
  const auto edge = Read(CloneOf(scene.resolved).Get());
  double steps = (samples_drawn.size() == edge.size() * samples && !edge.empty()) ? 0. : 1e9;
  double apart = steps;
  for (size_t pixel = 0; steps < 1e9 && pixel < edge.size(); ++pixel) {
    for (size_t channel = 0; channel < 3; ++channel) {
      double mean = 0;
      for (UINT index = 0; index < samples; ++index) mean += samples_drawn[pixel * samples + index][channel];
      mean /= samples;
      const double truth = (light_values[pixel][channel] * (1. + OTHER_SURFACE) * 0.5) + (LAYERS * double{layer_values[pixel][channel]});
      steps = std::max(steps, std::abs(edge[pixel][channel] - mean) / Step(mean));
      apart = std::max(apart, std::abs(edge[pixel][channel] - truth) / truth);
    }
  }
  Bar(steps <= 1. && apart < NEAR_FULL, Text("R3, %u samples: an edge's resolved pixel is its samples' mean within %.2f 16-bit steps, %.4f %% off the two surfaces' own", samples, steps, apart * 100.));
  Present();

  // R4's second picture, the third frame after the switch: the target held over the resolve, then bound anew.
  BindSlot(HELD_SLOT, nullptr);
  DrawLight(scene, SCALE);
  game_context->OMSetRenderTargets(1, second.target.GetAddressOf(), scene.overlay_depth.Get());
  Resolve(scene, second);
  Draw(pipeline.added.Get(), SCALE, true);
  game_context->OMSetRenderTargets(0, nullptr, nullptr);
  game_context->OMSetRenderTargets(1, second.target.GetAddressOf(), scene.overlay_depth.Get());
  Draw(pipeline.added.Get(), SCALE, true);
  game_context->OMSetRenderTargets(0, nullptr, nullptr);
  BindSlot(HELD_SLOT, &second);
  const auto tone_mapped = InSlot(HELD_SLOT);
  const auto with_overlays = Read(tone_mapped.Get());
  // What it was resolved from: every sample of a pixel is the same here. The overlays are held against it: ten roundings to 16 bits alone are
  // 0.50 % at the worst, all of NEAR_FULL.
  auto below = Read(CloneOf(scene.light).Get());
  for (size_t pixel = 0; pixel < below.size() / samples; ++pixel) below[pixel] = below[pixel * samples];
  below.resize(below.size() / samples);
  // One layer of 0.1 % that is missing shows in the mean alone.
  double most_apart = (with_overlays.size() == below.size() && !below.empty()) ? 0. : 1.;
  double gained = 0;
  double wanted = 0;
  for (size_t pixel = 0; most_apart < 1. && pixel < with_overlays.size(); ++pixel) {
    for (size_t channel = 0; channel < 3; ++channel) {
      const double overlays = 2. * SCALE * layer_values[pixel][channel];
      const double truth = below[pixel][channel] + overlays;
      most_apart = std::max(most_apart, std::abs(with_overlays[pixel][channel] - truth) / truth);
      gained += with_overlays[pixel][channel] - below[pixel][channel];
      wanted += overlays;
    }
  }
  Bar(IsFull(tone_mapped.Get()) && Apart(below, SCALE) < NEAR_FULL && most_apart < NEAR_FULL && gained > 0.9 * wanted && gained < 1.1 * wanted,
      Text("R4, %u samples: a second picture, held as a target over its first resolve: RGBA16F (format %d), %.1f %% of both overlays in it", samples,
           static_cast<int>(DescOf(tone_mapped.Get()).Format), 100. * gained / std::max(wanted, 1e-9)));
  Present();

  BindSlot(HELD_SLOT, nullptr);
  DrawLight(scene, 1.f);
  Resolve(scene, plain);
  Bar(IsOn(plain) && IsFull(CloneOf(plain).Get()) && Apart(Read(CloneOf(plain).Get()), 1.) < NEAR_FULL && Lines("stays R11G11B10") == refusals,
      Text("R4, %u samples: a resolve into the one-sample light that had a twin: RGBA16F, no refusal", samples));
  Present();
}

// R5.
void Lifetimes(UINT samples) {
  Reset();
  const UINT others = samples == 8 ? 4 : 8;
  Game scene = {.samples = samples};
  const auto frame = [](const Game& of, float scale) {
    BindSlot(HELD_SLOT, nullptr);
    DrawLight(of, scale);
    Resolve(of, of.resolved);
    BindSlot(HELD_SLOT, &of.resolved);
  };
  frame(scene, 1.f);
  Present();
  frame(scene, 1.37f);
  const auto last = Read(CloneOf(scene.resolved).Get());
  Bar(IsOn(scene.light) && IsOn(scene.resolved), Text("R5, %u samples: both twins on", samples));
  Present(false);
  const auto back = Read(scene.resolved.texture.Get());
  bool kept = last.size() == back.size() && !last.empty();
  for (size_t pixel = 0; kept && pixel < back.size(); ++pixel) {
    for (size_t channel = 0; channel < 3; ++channel) {
      // Its step: 6 bits of a value, blue 5.
      kept = kept && std::abs(back[pixel][channel] - last[pixel][channel]) <= last[pixel][channel] / (channel == 2 ? 32.f : 64.f);
    }
  }
  Bar(kept && !IsOn(scene.light) && !IsOn(scene.resolved) && !module::runtime.twin.texture && !module::runtime.twin.refused && InSlot(HELD_SLOT) == scene.resolved.texture,
      Text("R5a, %u samples: the Light Bounce off: the clones off, the game's own holds the last picture within its step, its slot the game's", samples));
  frame(scene, 0.8f);
  Bar(InSlot(HELD_SLOT) == scene.resolved.texture && Apart(Read(scene.resolved.texture.Get()), 0.8) < NEAR_GAME,
      Text("R5a, %u samples: the frame after it is the game's own", samples));
  const int switched = Lines("samples).");
  Present(false);
  Bar(!IsOn(scene.light) && !module::runtime.twin.texture && Lines("samples).") == switched, Text("R5a, %u samples: a light seen while it is off gets no twin", samples));
  frame(scene, 0.8f);
  Present(true);
  frame(scene, 1.37f);
  Bar(IsOn(scene.light) && IsFull(InSlot(HELD_SLOT).Get()) && Apart(Read(InSlot(HELD_SLOT).Get()), 1.37) < NEAR_FULL, Text("R5d, %u samples: on again: the twin on again", samples));
  Present();

  // (e)
  const ID3D11Texture2D* const twin = module::runtime.twin.texture.Get();
  Witness& old_resolved = *new Witness;
  old_resolved.Watch(CloneOf(scene.resolved).Get());
  BindSlot(HELD_SLOT, nullptr);
  scene.resolved = Make(DXGI_FORMAT_R11G11B10_FLOAT, 1);
  Settle();
  Present();
  const bool light_stays = module::runtime.twin.texture.Get() == twin && twin != nullptr && IsOn(scene.light);
  Settle();
  const bool one_went = old_resolved.Ended();
  frame(scene, 0.8f);
  Bar(light_stays && one_went && module::runtime.twin.texture.Get() == twin && IsFull(InSlot(HELD_SLOT).Get()) && Apart(Read(InSlot(HELD_SLOT).Get()), 0.8) < NEAR_FULL,
      Text("R5e, %u samples: the resolved picture alone made anew: its old clone gone (%d), the light's twin stays, the next resolve RGBA16F", samples, one_went ? 1 : 0));
  Present();

  // (b)
  for (const bool on : {true, false}) {
    Witness* const clones = new Witness[2];
    clones[0].Watch(CloneOf(scene.light).Get());
    clones[1].Watch(CloneOf(scene.resolved).Get());
    const bool were_on = IsOn(scene.light) && IsOn(scene.resolved) && !clones[0].Ended() && !clones[1].Ended();
    {
      const UINT next = (on ? others : samples);
      const Game made = {.samples = next};
      scene = made;
    }
    BindSlot(HELD_SLOT, &scene.resolved);
    BindRiver(scene);
    Settle();
    Present(on);
    const bool forgotten = !module::runtime.twin.texture && !module::runtime.twin.refused && module::runtime.twin.resolved.empty();
    Settle();
    Bar(were_on && forgotten && clones[0].Ended() && clones[1].Ended(),
        Text("R5b, %u samples made anew with others, the Light Bounce %s: a present later both old clones are gone (%d %d) and forgotten (%d)", samples, on ? "on" : "off",
             clones[0].Ended() ? 1 : 0, clones[1].Ended() ? 1 : 0, forgotten ? 1 : 0));
    frame(scene, 1.f);
    Present();
    frame(scene, 1.37f);
    Bar(IsFull(InSlot(HELD_SLOT).Get()) && Apart(Read(InSlot(HELD_SLOT).Get()), 1.37) < NEAR_FULL, Text("R5b, %u samples: the new pictures get their twins", samples));
    Present();
  }
  BindSlot(HELD_SLOT, nullptr);
  const Picture plain = Make(DXGI_FORMAT_R11G11B10_FLOAT, 1);
  scene = {.samples = samples};
  game_context->OMSetRenderTargets(1, plain.target.GetAddressOf(), nullptr);
  Settle();
  Draw(pipeline.sun.Get(), 1.f, false);
  bounce::TorchesJoinLight(native.Get());
  Present();
  Bar(module::runtime.twin.write != nullptr && module::takes_runs.load(), Text("R5b, %u samples: without anti-aliasing the light gets its composite", samples));
}

// R5c and R7.
void Refusals(UINT samples) {
  Reset();
  constexpr const char* COPIED_FIRST = "the light buffer stays R11G11B10: the game copies it.";
  constexpr const char* COPIED_LATER = "the light buffer is R11G11B10 again: the game copies it.";
  constexpr const char* QUALITY = "the light buffer stays R11G11B10: its samples have a quality level.";
  const auto frame = [](const Game& of, float scale) {
    BindSlot(HELD_SLOT, nullptr);
    DrawLight(of, scale);
    Resolve(of, of.resolved);
    BindSlot(HELD_SLOT, &of.resolved);
  };
  const auto games_own = [](const Game& of, double scale) {
    return !IsOn(of.light) && !IsOn(of.resolved) && InSlot(HELD_SLOT) == of.resolved.texture && Apart(Read(of.resolved.texture.Get()), scale) < NEAR_GAME;
  };
  {
    Game scene = {.samples = samples};
    Picture copy = Make(DXGI_FORMAT_R11G11B10_FLOAT, samples);
    const int before = Lines(COPIED_FIRST);
    frame(scene, 1.f);
    game_context->CopyResource(copy.texture.Get(), scene.light.texture.Get());
    Present();
    frame(scene, 1.37f);
    const bool own = games_own(scene, 1.37);
    Present();
    frame(scene, 0.8f);
    Present();
    Bar(own && games_own(scene, 0.8) && module::runtime.twin.refused && Lines(COPIED_FIRST) == before + 1,
        Text("R7, %u samples: a light the game copies: one line, the picture the game's own", samples));
    // (c) The refused one goes, and nothing asks for another.
    game_context->ClearState();
    scene = {.samples = 1};
    Settle();
    Present();
    Bar(!module::runtime.twin.refused && !module::runtime.twin.texture, Text("R5c, %u samples: a refused light let go: no refusal a present later", samples));
  }
  Reset();
  {
    // (f) A light let go between its last draw and the present.
    Game scene = {.samples = samples};
    const int refusals = Lines("stays R11G11B10");
    DrawLight(scene, 1.f);
    game_context->ClearState();
    scene = {.samples = 1};
    Settle();
    Present();
    Bar(!module::runtime.twin.refused && !module::runtime.twin.texture && module::refused_light.load() == nullptr && Lines("stays R11G11B10") == refusals,
        Text("R5f, %u samples: a light let go between its last draw and the present: nothing refused", samples));
  }
  Reset();
  {
    const Game scene = {.samples = samples};
    const Picture copy = Make(DXGI_FORMAT_R11G11B10_FLOAT, samples);
    const int before = Lines(COPIED_LATER);
    frame(scene, 1.f);
    Present();
    frame(scene, 1.37f);
    const bool on = IsOn(scene.light) && IsOn(scene.resolved);
    game_context->CopySubresourceRegion(copy.texture.Get(), 0, 0, 0, 0, scene.light.texture.Get(), 0, nullptr);
    Present();
    frame(scene, 0.8f);
    Present();
    Bar(on && games_own(scene, 0.8) && module::runtime.twin.refused && Lines(COPIED_LATER) == before + 1,
        Text("R7, %u samples: copied after the switch: one line, from the next frame on the game's own", samples));
  }
  Reset();
  {
    const Game scene = {.samples = samples, .quality = static_cast<UINT>(D3D11_STANDARD_MULTISAMPLE_PATTERN)};
    const int before = Lines(QUALITY);
    frame(scene, 1.f);
    Present();
    frame(scene, 1.37f);
    Present();
    Bar(games_own(scene, 1.37) && module::runtime.twin.refused && Lines(QUALITY) == before + 1,
        Text("R7, %u samples of another quality level: one line, the picture the game's own", samples));
  }
  Reset();
  {
    const Game scene = {.samples = samples};
    const int refusals = Lines("stays R11G11B10");
    const int again = Lines("R11G11B10 again");
    frame(scene, 1.f);
    Present();
    for (int without = 0; without < 2; ++without) {
      DrawLight(scene, 0.8f);
      Present();
    }
    const bool quiet = IsOn(scene.light) && !IsOn(scene.resolved) && Lines("stays R11G11B10") == refusals && Lines("R11G11B10 again") == again;
    frame(scene, 1.37f);
    Bar(quiet && IsFull(InSlot(HELD_SLOT).Get()) && Apart(Read(InSlot(HELD_SLOT).Get()), 1.37) < NEAR_FULL,
        Text("R7, %u samples: two frames without a resolve: no line, the third one's is RGBA16F", samples));
    Present();
  }
}

// R4, a resolved picture that is no render target.
void ResolvedWithoutTarget(UINT samples) {
  Reset();
  Game scene = {.samples = samples};
  D3D11_TEXTURE2D_DESC desc = DescOf(scene.resolved.texture.Get());
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  scene.resolved = {};
  Need(SUCCEEDED(game->CreateTexture2D(&desc, nullptr, &scene.resolved.texture))
           && SUCCEEDED(game->CreateShaderResourceView(scene.resolved.texture.Get(), nullptr, &scene.resolved.read)),
       "a picture that is no target");
  const int refusals = Lines("stays R11G11B10");
  for (const float scale : {1.f, 1.37f}) {
    BindSlot(HELD_SLOT, nullptr);
    DrawLight(scene, scale);
    Resolve(scene, scene.resolved);
    BindSlot(HELD_SLOT, &scene.resolved);
    if (scale == 1.f) Present();
  }
  Bar(IsOn(scene.resolved) && IsFull(InSlot(HELD_SLOT).Get()) && Apart(Read(InSlot(HELD_SLOT).Get()), 1.37) < NEAR_FULL && Lines("stays R11G11B10") == refusals,
      Text("R4, %u samples: a resolved picture that is no render target: RGBA16F, no refusal", samples));
  Present();
}

// R6: +1 in half of a pixel's samples, -0.5 in the others; the frame before the switch and the one after it.
void Negative(UINT samples) {
  Reset();
  const Game scene = {.samples = samples};
  std::array<float, 2> red = {};
  for (size_t twin_on = 0; twin_on < 2; ++twin_on) {
    game_context->OMSetRenderTargets(1, scene.light.target.GetAddressOf(), scene.depth.Get());
    const UINT half = (1u << (samples / 2)) - 1u;
    Draw(pipeline.flat.Get(), 1.f, false, half);
    Draw(pipeline.flat.Get(), -0.5f, false, ~half);
    bounce::TorchesJoinLight(native.Get());
    game_context->OMSetRenderTargets(0, nullptr, nullptr);
    Resolve(scene, scene.resolved);
    BindSlot(HELD_SLOT, &scene.resolved);
    if (const auto picture = Read(InSlot(HELD_SLOT).Get()); !picture.empty()) red[twin_on] = picture[0][0];
    BindSlot(HELD_SLOT, nullptr);
    Present();
  }
  std::printf("  R6, %u samples: +1 and -0.5 in one pixel: %.4f in the game's format, %.4f in the twin's (no bar)\n", samples, red[0], red[1]);
}

ComPtr<IDXGIAdapter3> Adapter() {
  ComPtr<IDXGIDevice> dxgi;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIAdapter3> memory;
  Need(SUCCEEDED(native_device.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter.As(&memory)), "the adapter");
  return memory;
}
void Memory(UINT samples) {
  Reset();
  const auto adapter = Adapter();
  const auto used = [&] {
    Settle();
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    return static_cast<double>(info.CurrentUsage) / (1024. * 1024.);
  };
  const Picture light = Make(DXGI_FORMAT_R11G11B10_FLOAT, samples, 0, 3840, 2160);
  const Picture resolved = Make(DXGI_FORMAT_R11G11B10_FLOAT, 1, 0, 3840, 2160);
  double before = 0;
  for (int frame = 0; frame < 2; ++frame) {
    constexpr Float4 LIGHT = {0.5f, 0.25f, 0.125f, 1.f};
    game_context->OMSetRenderTargets(1, light.target.GetAddressOf(), nullptr);
    game_context->ClearRenderTargetView(light.target.Get(), LIGHT.data());
    bounce::TorchesJoinLight(native.Get());
    game_context->OMSetRenderTargets(0, nullptr, nullptr);
    game_context->ResolveSubresource(resolved.texture.Get(), 0, light.texture.Get(), 0, DXGI_FORMAT_R11G11B10_FLOAT);
    if (frame == 0) before = used();
    Present();
  }
  std::printf("  3840 x 2160, %u samples: %.0f MB more video memory with the twins on (%d %d)\n", samples, used() - before, IsOn(light) ? 1 : 0, IsOn(resolved) ? 1 : 0);
}

// The cost, for a quiet PC: 1 and 8 full-screen additive layers and the resolve, in the game's format and in the twin's, by the card's clock.
void Time() {
  constexpr int ROUNDS = 64;
  const D3D11_VIEWPORT viewport = {0.f, 0.f, 3840.f, 2160.f, 0.f, 1.f};
  const D3D11_QUERY_DESC stamp = {D3D11_QUERY_TIMESTAMP, 0};
  const D3D11_QUERY_DESC clock = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
  std::array<ComPtr<ID3D11Query>, 3> stamps;
  ComPtr<ID3D11Query> disjoint;
  for (auto& one : stamps) Need(SUCCEEDED(native_device->CreateQuery(&stamp, &one)), "a time stamp");
  Need(SUCCEEDED(native_device->CreateQuery(&clock, &disjoint)), "a clock");
  for (const UINT samples : {4u, 8u}) {
    for (const DXGI_FORMAT format : {DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT}) {
      const auto make = [&](UINT count) {
        const D3D11_TEXTURE2D_DESC desc = {3840, 2160, 1, 1, format, {count, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
        ComPtr<ID3D11Texture2D> texture;
        Need(SUCCEEDED(native_device->CreateTexture2D(&desc, nullptr, &texture)), "a picture to time");
        return texture;
      };
      const auto light = make(samples);
      const auto resolved = make(1);
      ComPtr<ID3D11RenderTargetView> target;
      Need(SUCCEEDED(native_device->CreateRenderTargetView(light.Get(), nullptr, &target)), "its target");
      for (const int layers : {1, 8}) {
        std::array<std::vector<double>, 2> times;  // the layers, the resolve
        for (int round = 0; round < ROUNDS; ++round) {
          const Float4 constants = {0.01f, 0.f, 0.f, 0.f};
          native->ClearState();
          native->UpdateSubresource(pipeline.constants.Get(), 0, nullptr, constants.data(), 0, 0);
          native->ClearRenderTargetView(target.Get(), constants.data());
          native->RSSetViewports(1, &viewport);
          native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          native->VSSetShader(pipeline.full_screen.Get(), nullptr, 0);
          native->PSSetShader(pipeline.flat.Get(), nullptr, 0);
          native->PSSetConstantBuffers(0, 1, pipeline.constants.GetAddressOf());
          native->OMSetBlendState(pipeline.add.Get(), nullptr, UINT_MAX);
          native->OMSetDepthStencilState(pipeline.no_depth.Get(), 0);
          native->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
          native->Begin(disjoint.Get());
          native->End(stamps[0].Get());
          for (int layer = 0; layer < layers; ++layer) native->Draw(3, 0);
          native->End(stamps[1].Get());
          native->ResolveSubresource(resolved.Get(), 0, light.Get(), 0, format);
          native->End(stamps[2].Get());
          native->End(disjoint.Get());
          native->Flush();
          D3D11_QUERY_DATA_TIMESTAMP_DISJOINT rate = {};
          while (native->GetData(disjoint.Get(), &rate, sizeof(rate), 0) == S_FALSE) Sleep(0);
          std::array<UINT64, 3> ticks = {};
          for (size_t index = 0; index < stamps.size(); ++index) {
            while (native->GetData(stamps[index].Get(), &ticks[index], sizeof(UINT64), 0) == S_FALSE) Sleep(0);
          }
          if (rate.Disjoint != FALSE) continue;
          for (size_t index = 0; index < times.size(); ++index) {
            times[index].push_back(static_cast<double>(ticks[index + 1] - ticks[index]) * 1000. / static_cast<double>(rate.Frequency));
          }
        }
        for (auto& one : times) std::ranges::sort(one);
        Need(!times[0].empty(), "a steady clock");
        std::printf("TIME 3840 x 2160, %u samples, %s: %d layer(s) %.3f ms, the resolve %.3f ms (medians of %zu)\n", samples,
                    format == DXGI_FORMAT_R11G11B10_FLOAT ? "R11G11B10F" : "RGBA16F", layers, times[0][times[0].size() / 2], times[1][times[1].size() / 2], times[0].size());
      }
    }
  }
}

// The debug layer's warnings and worse since the last call.
void Silent(const std::string& part) {
  if (!messages) return;
  size_t told = 0;
  const UINT64 count = messages->GetNumStoredMessagesAllowedByRetrievalFilter();
  for (UINT64 index = 0; index < count; ++index) {
    SIZE_T size = 0;
    messages->GetMessage(index, nullptr, &size);
    std::vector<uint8_t> bytes(size);
    auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
    messages->GetMessage(index, message, &size);
    if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
    if (++told <= 5) std::printf("  debug layer: severity %d, id %d: %s\n", static_cast<int>(message->Severity), static_cast<int>(message->ID), message->pDescription);
  }
  messages->ClearStoredMessages();
  Bar(told == 0, Text("%s: the debug layer has %zu words", part.c_str(), told));
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const bool times = argc > 1 && std::strcmp(argv[1], "time") == 0;
  LoadLibraryW(L"dxgi.dll");
  const HMODULE d3d11 = LoadLibraryW(L"d3d11.dll");
  Need(reshade::register_addon(GetModuleHandleW(nullptr)), "dxgi.dll beside this program is not ReShade");
  // The add-on's own order: the run's ends and the resolve before the resource upgrade's events (InstallRunEnds).
  upgrade::use_resource_cloning = true;
  resource::use_resource_erase = true;
  bounce::InstallRunEnds();
  upgrade::Use(DLL_PROCESS_ATTACH);
  bounce::Install({});
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(bounce::OnDestroyDevice);

  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  const auto create = reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(d3d11, "D3D11CreateDevice"));
  Need(SUCCEEDED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, times ? 0u : static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG), &LEVEL, 1, D3D11_SDK_VERSION, &game, nullptr,
                        &game_context))
           && native_device != nullptr,
       "no device under ReShade");
  native_device->GetImmediateContext(&native);
  if (!times) {
    Need(SUCCEEDED(native_device.As(&messages)), "the debug layer");
    messages->SetMessageCountLimit(static_cast<UINT64>(-1));
  }
  mock_device.native = native_device;
  mock_device.back_buffer.texture.width = SIDE;
  mock_device.back_buffer.texture.height = SIDE;
  swapchain.owner = &mock_device;

  const auto pixel = [](const char* entry, ComPtr<ID3D11PixelShader>* made) {
    const auto code = Compile(SHADERS, entry, "ps_5_0");
    Need(SUCCEEDED(game->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, made->ReleaseAndGetAddressOf())), entry);
  };
  pixel("Sun", &pipeline.sun);
  pixel("Added", &pipeline.added);
  pixel("River", &pipeline.river);
  pixel("Flat", &pipeline.flat);
  const auto vertex = Compile(SHADERS, "FullScreen", "vs_5_0");
  Need(SUCCEEDED(game->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &pipeline.full_screen)), "the vertex shader");
  for (size_t index = 0; index < pipeline.readers.size(); ++index) {
    const auto code = Compile(READER, "main", "cs_5_0", index == 1 ? "SAMPLES" : nullptr);
    Need(SUCCEEDED(native_device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &pipeline.readers[index])), "a reader");
  }
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  const D3D11_DEPTH_STENCIL_DESC no_depth = {};
  const D3D11_BUFFER_DESC constants = {sizeof(Float4), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  Need(SUCCEEDED(game->CreateBlendState(&blend, &pipeline.add)) && SUCCEEDED(game->CreateDepthStencilState(&no_depth, &pipeline.no_depth))
           && SUCCEEDED(game->CreateBuffer(&constants, nullptr, &pipeline.constants)),
       "the states");
  // Light over nine powers of two along a row, a layer's share of it 0.1 to 1 % down a column, each channel at places of its own.
  for (UINT index = 0; index < SIDE * SIDE; ++index) {
    Float4 light = {0.f, 0.f, 0.f, 1.f};
    Float4 layer = light;
    for (UINT channel = 0; channel < 3; ++channel) {
      const float along = static_cast<float>((index * 7u + channel * 1723u + (index * index) % 911u) % 4096u) / 4096.f;
      const float down = static_cast<float>((index * 13u + channel * 977u) % 4093u) / 4093.f;
      light[channel] = std::exp2(along * 9.f - 6.f);
      layer[channel] = light[channel] * (0.001f + 0.009f * down);
    }
    light_values.push_back(light);
    layer_values.push_back(layer);
  }
  for (size_t index = 0; index < pipeline.inputs.size(); ++index) {
    const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA data = {(index == 0 ? light_values : layer_values).data(), SIDE * sizeof(Float4), 0};
    ComPtr<ID3D11Texture2D> texture;
    Need(SUCCEEDED(game->CreateTexture2D(&desc, &data, &texture)) && SUCCEEDED(game->CreateShaderResourceView(texture.Get(), nullptr, &pipeline.inputs[index])), "an input");
  }

  if (times) {
    Time();
    return 0;
  }
  // A crash is this bar's fault, said as one: a texture that is gone and asked all the same.
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* pointers) -> LONG {
    std::printf("FAIL bar 27: crashed, code %08lX\n", pointers->ExceptionRecord->ExceptionCode);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    return EXCEPTION_EXECUTE_HANDLER;
  });
  Silent("the setup");
  for (const UINT samples : {2u, 4u, 8u}) {
    Frames(samples);
    Silent(Text("R1 to R4, %u samples", samples));
    Lifetimes(samples);
    Silent(Text("R5, %u samples", samples));
    ResolvedWithoutTarget(samples);
    Refusals(samples);
    Silent(Text("R5c and R7, %u samples", samples));
    Negative(samples);
    if (samples > 2) Memory(samples);
    Silent(Text("R6 and the memory, %u samples", samples));
  }
  Reset();
  Need(native_device->GetDeviceRemovedReason() == S_OK, "the device");
  std::printf("%s: %d failed, %d asserts\n", failures == 0 && checks_fallen == 0 ? "PASS" : "FAIL", failures, checks_fallen.load());
  std::fflush(stdout);
  // The device's own end is bar 12's. An assert alone is no row's word, and no pass either: abort's code.
  TerminateProcess(GetCurrentProcess(), failures != 0 ? 1 : (checks_fallen != 0 ? 3 : 0));
  return 1;
}

extern "C" void __cdecl CheckFell(const wchar_t* check, const wchar_t* file, unsigned line) {
  if (++checks_fallen <= 20) std::printf("  an assert fell: %ls, %ls:%u\n", check, file, line);
}
