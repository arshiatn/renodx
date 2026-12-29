// R-1994 A1 (d_r1994_rtao_1217 rev 2.3: 4.2 step 0, S5, S6; 9 G-1): anti_aliasing.hpp's kept G-buffer, the guides at the
// trace point (TraceGuides), the sun light draws' write after it, G-1, and dlaa_bridge TraceScene leaving rt_guides as it
// was. On the GPU (a shared ticket of tools\tw's GPU lock) at 3840 x 2160: the real
// anti_aliasing Update / OnSunDraw / OnCopyResource / TraceGuides / ArmGuidesCheck and dlaa_bridge TraceScene over a mock
// command list, the bridge's guides as plain textures and a fake helper thread. run.ps1 builds it twice: this tree
// (TW_TRACE_GUIDES_NEW: every part) and the base's src (634f4893e: part T5 alone). Bars set before any data (12-18 09:4x):
// K1 the keep: the frame's first main-view one-sample sun light draw keeps its four G-buffer views and channel 4's texture
//    under a temporal method with no guides reader (no Ray Reconstruction, no paths); a later draw that frame keeps nothing
//    new.
// K2 S5: under SMAA with Settings::main_focal (the sun draws watched) the same keep; the camera noted that frame, as under
//    every watching method (the camera cut, R-700), but no scene depth and no main camera (a temporal method's); without
//    main_focal (not watched, anti_aliasing.hpp OnSunDraw's first test) none of it. (12-19: the bar before R-700 wanted no
//    camera noted under SMAA.)
// K3 the one-sample and main-view tests: a 4-sample depth, or a depth not at the display's size: no keep.
// K4 the release: held over a present after a frame that kept them; gone (kept_depth 0) after a frame without a sun draw. In Rome II's and
//    Thrones' form so is the depth-stencil texture whose stencil the guides read (12-25, bar before its data).
// T2 the trace point: the game's copy of channel 4 this frame (OnCopyResource), TraceGuides on the copy: the bridge's four
//    guides' FNV-1a digests equal WriteGuides' from this frame's G-buffer into scratch textures; guides_frame this frame,
//    sun_guides_frame not; a sun draw after it without a guides reader writes nothing (digests unchanged).
// T3 refusals (digests unchanged, guides_frame not this frame): no copy this frame (last frame's); a texture not copied
//    from channel 4; a copy from another texture; trace_guides off; the kept views released. One log line until a write.
// T3b a trace at a sun light draw (channel 4 itself, after the keep): written, sun_guides_frame this frame.
// T3c (A1 + H1 Opus check M2, bar set 12-18 11:1x before its data) a trace on channel 4 itself before this frame's keep
//    (rt_scene's sun draws registered first: Rome 2, Thrones, Troy, Pharaoh, WH1 / WH2; Rome 2's AO pass reads the sun
//    draws' own depth copy), the frame before kept: written from the kept views (digests = WriteGuides' of this frame's
//    G-buffer), guides_frame this frame, sun_guides_frame not; under Ray Reconstruction the keep's sun draw then writes
//    again (digests unchanged, sun_guides_frame this frame). Two frames after a keep: refused (kept_depth 0).
// T4 the decal: the G-buffer's channel 1 changed after the trace point: under Ray Reconstruction the sun draw writes again
//    (digests = WriteGuides' of the changed G-buffer); without a reader it does not (the trace point's stay).
// T5 the off path (both builds): Ray-Traced AO off, 6 frames each with its own G-buffer, Ray Reconstruction on in frames
//    1-4 and off in 5-6; after each frame's sun draw the bridge's four digests as "T5 frame k: ..." lines; run.ps1: the new
//    build's lines equal the base's. Control C5 (the new build's "control" mode): frame 3's channel 1 with one texel
//    inverted: that line differs from the base's, the other five equal.
// G1 G-1: armed, a trace-point write, then the frame's first sun draw: the control's line "differ (valid)" and "PASS";
//    with a decal between: the control valid and "FAIL"; the game's channel 1 unchanged by the check (digest); with
//    trace_guides off: the "needs" line, nothing armed; a frame traced at its sun draw: "nothing to check".
// G2 (12-25, OLBR's review; bars before their data) below 100 %, at 1920 x 1080 and 2227 x 1253: the guides in the render size are, bit for
//    bit, those of the same shader and constants over the whole display (the form before), by G-1's own digests; nothing is
//    written beyond the last 8 x 8 group; over the whole display the two differ.
// L1 the lighting models (12-22, R-2610; bars before their data), a stencil of 1, 3, 2, 0x83, 0xFF (a ship's inside, 12-25: no skin and no
//    plant) by columns, on the skin (& 15 = 3) channel 3's alpha 0xFF (its mask, the water flag's bit in it): at the trace point, that depth-stencil texture the target
//    then, every skin pixel's diffuse albedo is channel 2's rgb byte for byte and its roughness not water's; the target and
//    compute t11 are after it what they were; the stencil read from the game's texture, no copy of it made.
//    Its normals' fourth channel is GUIDE_LIT_BEHIND (material_id.hlsli) where the sun of rt_sun lights it, every other pixel's 0 (12-24, bars before
//    their data), by rows: turned 96 degrees from the sun with the whole of the wrap light (channel 3's g): the bit; so turned without wrap
//    light, seen where its highlight is 0: none; the same skin facing the sun: the bit. Compute t12 is after it what it was.
// L2 the same at the sun light draw's write; G-1 over the two: PASS.
// L3 water drawn over the left half since (the stencil 1 there, as all of the game's water draws leave it; the flag): at the
//    reflection pass (RewriteGuides) all of that half is water (no diffuse albedo), the other half's skin as before, with a stencil one less
//    than before the sea (12-25: a ship's body round it; its alpha has the water flag's bit).
// E1 what glows (12-25, R-3078; bars before their data), Pharaoh's guides' shader and Settings::glow_guide, columns of a unit banner
//    (flags 2 + 8) and of an ordinary surface: the sun light draw writes the bridge's rr_diffuse_albedo at every pixel, RTXPT's mix on
//    the banner (within 2e-3; the rays' guide 0.0001 there) and the rays' guide bit for bit elsewhere; the reflection pass's write
//    (RewriteGuides) again, with water drawn over the left half since; G-1's scratch textures leave it alone.
// E3 the water of Warhammer I and II (12-26; bars before their data), their guides' shader, channels 1-3 the bed, water drawn over the left half
//    behind the sun light draw: after the exposure meter's RewriteReconstructionGuides all four guides are, bit for bit, those of the G-buffer
//    with the water in it, with the reflections' rewrite (Ray-Traced Water Reflections) before it and without; without Ray Reconstruction the
//    meter writes nothing.
// E3b before that write the game's GPU waits for the helper's reads of a request that had no result (dlaa_bridge deferred).
// S1 the materials NRD reads (12-23, R-2809; bars before their data): real draws through material_id.hpp's own callback, a column
//    each, over the ground's reference 129: every pixel's id in the guide's fourth channel is its last draw's (a leaf, grass and a
//    ship's skinned sail 2, a soldier 3, a solid 0, also over a leaf; GUIDE_LIT_BEHIND more on the skin, which the sun lights, 12-24), the game's bits 0 to 3, 6 and 7 of the stencil are what its own
//    draws leave without the marks, and after each draw the game's reference is bound again.
// S2 never marked: a reference that takes decals (0x80), a stencil test that asks the reference, every draw while NRD is off
//    (all ids 0 then, as before, skin's bit alone there). Report: what one marked draw costs the processor.
// S3 the marks themselves (12-25, R-2900; bars before their data): bits 0x30 of the stencil. For the rays 0x10 on grass and leaves, 0x20
//    on units, both on branches and on a ship's skinned sail, whichever of the sail's two rows comes first. For the Light Bounce's
//    Back-Face Rejection alone 0x10 on grass and leaves, none on a branch, a sail or a unit.
// X1 (R-2535, 12-25; bars before its data) the shared set exchanged between two frames for one of half the size: the next frame's
//    guides, at the trace point and at Ray Reconstruction's sun light draw, are the G-buffer's in every texel of it (each guide = the
//    top left quarter of the reference's, none of them empty). CONTROL: the set exchanged behind the frame's writes leaves them empty.
// R1 (R-1994 H1 read MUST-1): a TraceScene request leaves rt_guides as it was (0 and 1: Coloured Shadows read the last
//    bounce / reflections request's value) and carries RT_SCENE_AO_HALF | RT_SCENE_AO_GUIDES in rt_scene_flags as sent
//    (run.ps1's static bar: rt_core sets RT_SCENE_AO_GUIDES only with Half and this frame's guides).
// N1 (12-23) the session's first 3D frame, before anything prepared anti_aliasing's device: a sun light draw the Light Bounce's
//    composite takes writes that frame's lighting models (material_id.hpp) with the game's device; one it does not take
//    writes none.
// Built with RENODX_TW_SKIN_STENCIL besides (12-25): Rome II's and Thrones' form of the same host code, over Thrones' aa_rr_guides; every
//    bar but N1, whose plane only Attila writes.
// tests.exe [control]: the exit code is the failures' count (0: all passed).
#include <windows.h>

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(TW_TRACE_GUIDES_NEW) && !defined(RENODX_TW_SKIN_STENCIL)
#define RENODX_TW_TRACED_GI_FORM  // as Attila's 64-bit add-on
#endif
#include "../tw_device.hpp"
#include "../tw_guide_albedo.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Trace guides test";

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }

namespace {

using Microsoft::WRL::ComPtr;
namespace aa = twattila::anti_aliasing;
namespace bridge_ns = twattila::dlaa_bridge;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr uint16_t HALF_GUIDE_LIT_BEHIND = 0x4400;  // material_id.hlsli GUIDE_LIT_BEHIND, 4, as a half
// Skin under a sun that stands behind the camera, (0, 0, -1): channel 1's normals across it, a little away (N.L -0.1), and toward it.
constexpr uint32_t NORMAL_TURNED = 0x80FE808Cu;
constexpr uint32_t NORMAL_TO_SUN = 0x80808000u;
constexpr uint32_t SKIN_WRAPPED = 0xFF10FF30u;  // channel 3: its g the wrap light's share, its b the light through from behind
constexpr uint32_t SKIN_BARE = 0xFF100000u;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, UINT samples = 1, const uint32_t* texels = nullptr) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = samples}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * 4};
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, texels != nullptr ? &data : nullptr, texture.GetAddressOf()))) return nullptr;
  return texture;
}

ComPtr<ID3D11ShaderResourceView> View(ID3D11Texture2D* texture, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
      .Format = format,
      .ViewDimension = (desc.SampleDesc.Count > 1) ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture, (format == DXGI_FORMAT_UNKNOWN) ? nullptr : &view_desc, view.GetAddressOf());
  return view;
}

// A depth-stencil texture as the game's channel 4 (R24G8, f44), its read-only depth view (the sun draws bind it beside
// its shader view) and its shader view.
struct Depth {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> dsv;
  ComPtr<ID3D11ShaderResourceView> srv;
};

Depth MakeDepth(UINT width, UINT height, UINT samples = 1, const uint32_t* texels = nullptr) {
  Depth depth;
  depth.texture = Texture(width, height, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, samples, texels);
  if (!depth.texture) return depth;
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {
      .Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
      .ViewDimension = (samples > 1) ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D,
      .Flags = D3D11_DSV_READ_ONLY_DEPTH};
  device->CreateDepthStencilView(depth.texture.Get(), &dsv_desc, depth.dsv.GetAddressOf());
  depth.srv = View(depth.texture.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  return depth;
}

// The G-buffer: channels 1-3 (B8G8R8A8, f87, as Attila's) and channel 4.
struct GBuffer {
  std::array<ComPtr<ID3D11Texture2D>, 3> colour;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
  Depth depth;
  std::array<ID3D11ShaderResourceView*, 4> Bound() const { return {views[0].Get(), views[1].Get(), views[2].Get(), depth.srv.Get()}; }
};

GBuffer MakeGBuffer() {
  GBuffer gbuffer;
  for (size_t index = 0; index < 3; ++index) {
    gbuffer.colour[index] = Texture(W, H, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    if (gbuffer.colour[index]) gbuffer.views[index] = View(gbuffer.colour[index].Get());
  }
  gbuffer.depth = MakeDepth(W, H);
  return gbuffer;
}

// Channels 1-3 with `seed`'s pattern (channel 1's xyz a normal x 0.5 + 0.5, its alpha gloss; channel 3's alpha no flags).
void Fill(const GBuffer& gbuffer, uint32_t seed) {
  std::vector<uint32_t> texels(size_t{W} * H);
  for (size_t channel = 0; channel < 3; ++channel) {
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        uint32_t value = (x * 73856093u) ^ (y * 19349663u) ^ (seed * 83492791u) ^ (static_cast<uint32_t>(channel) * 2654435761u);
        value ^= value >> 13;
        value *= 0x5bd1e995u;
        value ^= value >> 15;
        if (channel == 2) value &= 0x00FFFFFFu;
        texels[size_t{y} * W + x] = value;
      }
    }
    context->UpdateSubresource(gbuffer.colour[channel].Get(), 0, nullptr, texels.data(), W * 4, 0);
  }
}

// One texel of channel 1 inverted at (x, y): a decal's write (T4, G1) or C5's change.
void Invert(const GBuffer& gbuffer, UINT x, UINT y) {
  const D3D11_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
  const D3D11_TEXTURE2D_DESC staging_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_B8G8R8A8_UNORM,
                                             .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf());
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, gbuffer.colour[0].Get(), 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  uint32_t texel = 0;
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(&texel, mapped.pData, 4);
    context->Unmap(staging.Get(), 0);
  }
  texel = ~texel;
  context->UpdateSubresource(gbuffer.colour[0].Get(), 0, &box, &texel, 4, 4);
}

// Every row's texels (`bytes` a texel).
std::vector<uint8_t> Texels(ID3D11Texture2D* texture, UINT bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {};
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  const size_t row_bytes = size_t{desc.Width} * bytes;
  std::vector<uint8_t> texels(row_bytes * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[y * row_bytes], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), row_bytes);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// FNV-1a 64 over them.
uint64_t Digest(ID3D11Texture2D* texture, UINT bytes) {
  uint64_t digest = 0xcbf29ce484222325ull;
  for (const uint8_t byte : Texels(texture, bytes)) digest = (digest ^ byte) * 0x100000001b3ull;
  return digest;
}

// The guides' four textures (the bridge's formats: RGBA8, RGBA8, RGBA16F, R8) and UAVs.
struct Guides {
  std::array<ComPtr<ID3D11Texture2D>, 4> textures;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 4> uavs;
};

constexpr std::array<DXGI_FORMAT, 4> GUIDE_FORMATS = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                      DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM};
constexpr std::array<UINT, 4> GUIDE_BYTES = {8, 8, 8, 1};

Guides MakeGuides() {
  Guides guides;
  for (size_t index = 0; index < 4; ++index) {
    guides.textures[index] = Texture(W, H, GUIDE_FORMATS[index], D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    if (guides.textures[index]) device->CreateUnorderedAccessView(guides.textures[index].Get(), nullptr, guides.uavs[index].GetAddressOf());
  }
  return guides;
}

using Digests = std::array<uint64_t, 4>;

Digests DigestsOf(const std::array<ID3D11Texture2D*, 4>& textures) {
  Digests digests = {};
  for (size_t index = 0; index < 4; ++index) digests[index] = Digest(textures[index], GUIDE_BYTES[index]);
  return digests;
}

Digests BridgeDigests() {
  auto& bridge = bridge_ns::bridge;
  return DigestsOf({bridge.diffuse_albedo.texture.Get(), bridge.specular_albedo.texture.Get(), bridge.normals.texture.Get(),
                    bridge.roughness.texture.Get()});
}

void Clear(const Guides& guides) {
  constexpr std::array<UINT, 4> ZERO = {};
  for (const auto& uav : guides.uavs) context->ClearUnorderedAccessViewUint(uav.Get(), ZERO.data());
}

void ClearBridge() {
  auto& bridge = bridge_ns::bridge;
  constexpr std::array<UINT, 4> ZERO = {};
  for (auto* uav : {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(), bridge.normals.uav.Get(), bridge.roughness.uav.Get()}) {
    context->ClearUnorderedAccessViewUint(uav, ZERO.data());
  }
}

bool LogHas(size_t from, const char* text) {
  for (size_t index = from; index < log_lines.size(); ++index) {
    if (log_lines[index].find(text) != std::string::npos) return true;
  }
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  const bool control = argc > 1 && std::string(argv[1]) == "control";
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock::Device mock_device;
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = W;
  mock_device.back_buffer.texture.height = H;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;

  // The main view's camera: its buffer (the sun draws' b0) and the upload the camera watch noted.
  const std::array<float, 4 * 36> camera_values = {};
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = sizeof(camera_values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA camera_data = {.pSysMem = camera_values.data()};
  ComPtr<ID3D11Buffer> camera;
  device->CreateBuffer(&camera_desc, &camera_data, camera.GetAddressOf());
  aa::internal::Camera main_camera = {.valid = true};
  for (size_t index = 0; index < 4; ++index) {
    main_camera.view_projection[index * 5] = 1.f;
    main_camera.inverse_view_projection[index * 5] = 1.f;
    main_camera.projection[index * 5] = 1.f;
    main_camera.inverse_projection[index * 5] = 1.f;
  }
  main_camera.position = {0.f, 0.f, -5.f};

  // The bridge's guides as plain textures (the albedos': tw_guide_albedo.hpp).
  auto& bridge = bridge_ns::bridge;
  const Guides bridge_guides = MakeGuides();
  bridge.width = W;
  bridge.height = H;
#ifdef TW_TRACE_GUIDES_NEW
  bridge.input_width = W;
  bridge.input_height = H;
#endif
  bridge.guides = true;
  bridge.diffuse_albedo = {.texture = bridge_guides.textures[0], .uav = bridge_guides.uavs[0]};
  bridge.specular_albedo = {.texture = bridge_guides.textures[1], .uav = bridge_guides.uavs[1]};
  bridge.normals = {.texture = bridge_guides.textures[2], .uav = bridge_guides.uavs[2]};
  bridge.roughness = {.texture = bridge_guides.textures[3], .uav = bridge_guides.uavs[3]};
  ClearBridge();

  const GBuffer gbuffer = MakeGBuffer();
  const Depth copy = MakeDepth(W, H);
  const Depth other = MakeDepth(W, H);
  if (!gbuffer.depth.dsv || !gbuffer.depth.srv || !copy.srv || !other.srv || !camera || !bridge_guides.uavs[3]) {
    std::printf("FAIL setup: the test's textures\n");
    return 1;
  }
  auto& runtime = aa::internal::runtime;
  static const twattila::light_bounce::SunDraw SUN = {.gbuffer_slot = 0, .camera_slot = 0};

  // A present: anti_aliasing's Update with these settings, the camera upload noted again (Update forgets it unwatched).
  const auto present = [&](const aa::Settings& settings) {
    aa::Update(&swapchain, settings);
    const std::unique_lock lock(runtime.mutex);
    runtime.uploads.clear();
    runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
  };
  // A sun light draw with this depth-stencil view and these G-buffer views bound.
  const auto sun_draw = [&](ID3D11DepthStencilView* dsv, const std::array<ID3D11ShaderResourceView*, 4>& views) {
    context->OMSetRenderTargets(0, nullptr, dsv);
    context->PSSetShaderResources(0, 4, views.data());
    context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
    aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    constexpr std::array<ID3D11ShaderResourceView*, 4> NONE = {};
    context->PSSetShaderResources(0, 4, NONE.data());
    context->OMSetRenderTargets(0, nullptr, nullptr);
  };
  const aa::Settings dlaa = {.method = aa::Method::DLAA};
  present(dlaa);
#ifdef RENODX_TW_TRACED_GI_FORM
  // N1.
  CHECK("N1", runtime.objects.device == nullptr);
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  CHECK("N1", twattila::material_id::View() == nullptr);
  present(dlaa);
  auto& takes_runs = twattila::light_bounce::internal::takes_runs;
  takes_runs.store(true);
  // A null device ends the program there: named, so that run.ps1 reads which bar it was.
  const auto stop_filter = SetUnhandledExceptionFilter([](EXCEPTION_POINTERS*) -> LONG {
    std::printf("FAIL N1 line %d: the program stopped at the first frame's sun draw\n", __LINE__);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    return EXCEPTION_EXECUTE_HANDLER;
  });
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  SetUnhandledExceptionFilter(stop_filter);
  takes_runs.store(false);
  CHECK("N1", runtime.objects.device == nullptr && twattila::material_id::View() != nullptr);
  present(dlaa);
#endif
  if (!aa::internal::PrepareDevice(device.Get())) {
    std::printf("FAIL setup: anti_aliasing's objects\n");
    return 1;
  }

  // T5 (both builds): the off path.
  for (uint32_t frame = 1; frame <= 6; ++frame) {
    present({.method = aa::Method::DLAA, .ray_reconstruction = frame <= 4});
    Fill(gbuffer, 100 + frame);
    if (control && frame == 3) Invert(gbuffer, 1234, 567);
#ifdef TW_TRACE_GUIDES_NEW
    aa::internal::OnCopyResource(&commands, {reinterpret_cast<uint64_t>(gbuffer.depth.texture.Get())},
                                 {reinterpret_cast<uint64_t>(copy.texture.Get())});
    aa::TraceGuides(context.Get(), copy.srv.Get());  // Ray-Traced AO off: nothing
#endif
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    const Digests digests = BridgeDigests();
    std::printf("T5 frame %u: %016llx %016llx %016llx %016llx\n", frame, digests[0], digests[1], digests[2], digests[3]);
  }
#ifdef TW_TRACE_GUIDES_NEW
  if (control) {
    std::printf("control mode: T5 alone\n");
    return failures;
  }
  const Guides scratch = MakeGuides();
  const std::array<ID3D11UnorderedAccessView*, 4> scratch_uavs = {scratch.uavs[0].Get(), scratch.uavs[1].Get(), scratch.uavs[2].Get(),
                                                                  scratch.uavs[3].Get()};
  // WriteGuides' guides from the G-buffer as it is now, into the scratch textures.
  const auto reference = [&] {
    Clear(scratch);
    aa::internal::WriteGuides(context.Get(), {gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get()}, &scratch_uavs);
    return DigestsOf({scratch.textures[0].Get(), scratch.textures[1].Get(), scratch.textures[2].Get(), scratch.textures[3].Get()});
  };
  const auto copy_depth = [&](ID3D11Texture2D* source, ID3D11Texture2D* destination) {
    context->CopyResource(destination, source);
    aa::internal::OnCopyResource(&commands, {reinterpret_cast<uint64_t>(source)}, {reinterpret_cast<uint64_t>(destination)});
  };
  const auto kept_views = [&] {
    return std::array<ID3D11ShaderResourceView*, 4>{runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get(),
                                                    runtime.guides_gbuffer[2].Get(), runtime.guides_gbuffer[3].Get()};
  };
  const auto kept_depth = [] { return aa::internal::kept_depth.load(); };
  const auto depth_id = reinterpret_cast<uintptr_t>(gbuffer.depth.texture.Get());
  const aa::Settings half = {.method = aa::Method::DLAA, .trace_guides = true};
  const aa::Settings half_rr = {.method = aa::Method::DLAA, .ray_reconstruction = true, .trace_guides = true};

  // K1.
  present(dlaa);
  ClearBridge();
  const Digests zeros = BridgeDigests();
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  CHECK("K1", kept_views() == gbuffer.Bound() && runtime.gbuffer_frame == runtime.frame && kept_depth() == depth_id);
  CHECK("K1", runtime.objects.guides_frame != runtime.frame && BridgeDigests() == zeros);
  sun_draw(other.dsv.Get(), {gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get(), other.srv.Get()});
  CHECK("K1", kept_views() == gbuffer.Bound() && kept_depth() == depth_id);
  // K4: held over the present.
  present(dlaa);
  CHECK("K4", kept_views() == gbuffer.Bound() && kept_depth() == depth_id && runtime.gbuffer_frame + 1 == runtime.frame);
#ifdef RENODX_TW_SKIN_STENCIL
  CHECK("K4", twattila::material_id::state.depth == gbuffer.depth.texture);  // T5's guides read it
#endif
  // K4: a frame without a sun draw, then the present: released.
  present(dlaa);
  CHECK("K4", runtime.guides_gbuffer[0] == nullptr && runtime.guides_gbuffer[3] == nullptr && kept_depth() == 0);
#ifdef RENODX_TW_SKIN_STENCIL
  CHECK("K4", twattila::material_id::state.depth == nullptr);
#endif
  // K2: SMAA with main_focal (watched): kept, the camera noted, not a temporal method's depth and main camera.
  present({.method = aa::Method::SMAA, .main_focal = true});
  const auto* main_camera_before = runtime.main_camera;
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  CHECK("K2", kept_views() == gbuffer.Bound() && runtime.gbuffer_frame == runtime.frame && runtime.camera_frame == runtime.frame);
  CHECK("K2", !runtime.scene_depth && runtime.main_camera == main_camera_before);
  // K2: SMAA, not watched: none.
  present({.method = aa::Method::SMAA});
  present({.method = aa::Method::SMAA});
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  CHECK("K2", runtime.gbuffer_frame != runtime.frame && runtime.guides_gbuffer[0] == nullptr && runtime.camera_frame != runtime.frame);
  // K3: two samples, or not the display's size: none.
  {
    const Depth msaa = MakeDepth(W, H, 4);
    const Depth half_size = MakeDepth(W / 2, H / 2);
    CHECK("setup", msaa.dsv != nullptr && half_size.dsv != nullptr);
    present(dlaa);
    present(dlaa);
    sun_draw(msaa.dsv.Get(), gbuffer.Bound());
    CHECK("K3", runtime.gbuffer_frame != runtime.frame);
    sun_draw(half_size.dsv.Get(), gbuffer.Bound());
    CHECK("K3", runtime.gbuffer_frame != runtime.frame);
  }

  // T2: frame A keeps; frame B's AO pass reads the game's copy.
  present(half);
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  present(half);
  Fill(gbuffer, 7);
  ClearBridge();
  copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
  aa::TraceGuides(context.Get(), copy.srv.Get());
  const Digests frame_b = reference();
  CHECK("T2", BridgeDigests() == frame_b && runtime.objects.guides_frame == runtime.frame && runtime.objects.sun_guides_frame != runtime.frame);
  CHECK("T2", aa::GuidesWritten());
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  CHECK("T2", BridgeDigests() == frame_b && runtime.objects.sun_guides_frame != runtime.frame);

  // T3: last frame's copy, an uncopied texture, a copy from another texture, trace_guides off, the views released.
  {
    const size_t logged = log_lines.size();
    present(half);
    Fill(gbuffer, 8);
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("T3", BridgeDigests() == frame_b && runtime.objects.guides_frame != runtime.frame);
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), other.srv.Get());
    CHECK("T3", BridgeDigests() == frame_b && runtime.objects.guides_frame != runtime.frame);
    size_t lines = 0;
    for (size_t index = logged; index < log_lines.size(); ++index) {
      lines += (log_lines[index].find("is not the kept G-buffer's") != std::string::npos) ? 1 : 0;
    }
    CHECK("T3", lines == 1);
    // Each case's frame after a frame that kept the G-buffer (its sun draw at the end, after the case).
    ClearBridge();
    const Digests cleared = BridgeDigests();
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    present(half);
    CHECK("T3", kept_depth() == depth_id);
    copy_depth(other.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("T3", BridgeDigests() == cleared && runtime.objects.guides_frame != runtime.frame);
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    present(dlaa);
    CHECK("T3", kept_depth() == depth_id);
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("T3", BridgeDigests() == cleared && runtime.objects.guides_frame != runtime.frame);
    present(half);  // the frame before kept nothing (no sun draw): released
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("T3", BridgeDigests() == cleared && runtime.objects.guides_frame != runtime.frame && kept_depth() == 0);
  }
  // T3b: a trace at the sun draw, after the keep.
  present(half);
  Fill(gbuffer, 9);
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  aa::TraceGuides(context.Get(), gbuffer.depth.srv.Get());
  CHECK("T3b", BridgeDigests() == reference() && runtime.objects.sun_guides_frame == runtime.frame);
  // X1.
  {
    const std::array sized = {&bridge.diffuse_albedo, &bridge.specular_albedo, &bridge.normals, &bridge.roughness};
    const std::array whole = {bridge.diffuse_albedo, bridge.specular_albedo, bridge.normals, bridge.roughness};
    const auto exchange = [&](UINT width, UINT height) {
      for (size_t index = 0; index < sized.size(); ++index) {
        *sized[index] = {};
        sized[index]->texture = Texture(width, height, GUIDE_FORMATS[index], D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
        device->CreateUnorderedAccessView(sized[index]->texture.Get(), nullptr, sized[index]->uav.GetAddressOf());
      }
      ClearBridge();
      bridge.input_width = width;
      bridge.input_height = height;
    };
    // How many guides hold the reference's top left part, and how many hold nothing.
    const auto held = [&] {
      reference();
      std::array<int, 2> counts = {};
      for (size_t index = 0; index < sized.size(); ++index) {
        const std::vector<uint8_t> all = Texels(scratch.textures[index].Get(), GUIDE_BYTES[index]);
        const std::vector<uint8_t> part = Texels(sized[index]->texture.Get(), GUIDE_BYTES[index]);
        const size_t row_bytes = size_t{bridge.input_width} * GUIDE_BYTES[index];
        bool same = part.size() == row_bytes * bridge.input_height;
        for (UINT y = 0; same && y < bridge.input_height; ++y) {
          same = std::memcmp(&part[y * row_bytes], &all[size_t{y} * W * GUIDE_BYTES[index]], row_bytes) == 0;
        }
        counts[0] += same ? 1 : 0;
        counts[1] += std::ranges::all_of(part, [](uint8_t byte) { return byte == 0; }) ? 1 : 0;
      }
      return counts;
    };
    constexpr std::array<int, 2> ALL_RIGHT = {4, 0};
    present(half_rr);
    exchange(W / 2, H / 2);
    Fill(gbuffer, 21);
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("X1", runtime.objects.guides_frame == runtime.frame && held() == ALL_RIGHT);
    Invert(gbuffer, 100, 50);
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    CHECK("X1", runtime.objects.sun_guides_frame == runtime.frame && held() == ALL_RIGHT);
    exchange(W / 4, H / 4);
    CHECK("X1", runtime.objects.guides_frame == runtime.frame && held() == (std::array<int, 2>{0, 4}));
    for (size_t index = 0; index < sized.size(); ++index) *sized[index] = whole[index];
    bridge.input_width = W;
    bridge.input_height = H;
    present(half);
    Fill(gbuffer, 9);
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  }
  // T3c: a trace on channel 4 before this frame's keep (T3b's frame kept), under Ray Reconstruction; then two frames on.
  present(half_rr);
  Fill(gbuffer, 14);
  ClearBridge();
  aa::TraceGuides(context.Get(), gbuffer.depth.srv.Get());
  const Digests before_keep = reference();
  CHECK("T3c", BridgeDigests() == before_keep && runtime.objects.guides_frame == runtime.frame
                   && runtime.objects.sun_guides_frame != runtime.frame && runtime.gbuffer_frame + 1 == runtime.frame);
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  CHECK("T3c", BridgeDigests() == before_keep && runtime.objects.sun_guides_frame == runtime.frame);
  present(half);
  present(half);
  ClearBridge();
  {
    const Digests cleared = BridgeDigests();
    aa::TraceGuides(context.Get(), gbuffer.depth.srv.Get());
    CHECK("T3c", BridgeDigests() == cleared && runtime.objects.guides_frame != runtime.frame && kept_depth() == 0);
  }
  sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());  // T4's frame before keeps

  // T4: the decal after the trace point, with Ray Reconstruction and without.
  for (const bool reconstruction : {true, false}) {
    present(reconstruction ? half_rr : half);
    Fill(gbuffer, reconstruction ? 10 : 11);
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    const Digests traced = reference();
    CHECK("T4", BridgeDigests() == traced);
    Invert(gbuffer, 2000, 1000);
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    const Digests decal = reference();
    CHECK("T4", decal[2] != traced[2]);
    if (reconstruction) {
      CHECK("T4", BridgeDigests() == decal && runtime.objects.sun_guides_frame == runtime.frame);
    } else {
      CHECK("T4", BridgeDigests() == traced && runtime.objects.sun_guides_frame != runtime.frame);
    }
  }

  // G2.
  for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{2227u, 1253u}}) {
    present(half);
    Fill(gbuffer, width);
    runtime.render_width = width;
    runtime.render_height = height;
    ClearBridge();
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("G2", runtime.objects.guides_frame == runtime.frame);
    Clear(scratch);
    const std::array<ID3D11ShaderResourceView*, 3> views = {gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get()};
    ID3D11ShaderResourceView* stencil = twattila::material_id::Stencil(runtime.objects.device.Get(), runtime.guides_gbuffer[3].Get());
    context->CSSetShader(runtime.objects.rr_guides.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, runtime.objects.guides_camera.GetAddressOf());
    context->CSSetShaderResources(0, 3, views.data());
    context->CSSetShaderResources(11, 1, &stencil);
    context->CSSetUnorderedAccessViews(0, 4, scratch_uavs.data(), nullptr);
    context->Dispatch(W / 8, H / 8, 1);
    context->ClearState();
    const std::array<ID3D11Texture2D*, 4> written = {bridge.diffuse_albedo.texture.Get(), bridge.specular_albedo.texture.Get(),
                                                     bridge.normals.texture.Get(), bridge.roughness.texture.Get()};
    const std::array<ID3D11Texture2D*, 4> whole = {scratch.textures[0].Get(), scratch.textures[1].Get(), scratch.textures[2].Get(),
                                                   scratch.textures[3].Get()};
    CHECK("G2", aa::internal::GuidesDigests(context.Get(), written) == aa::internal::GuidesDigests(context.Get(), whole));
    const Digests bridge_digests = BridgeDigests();
    const Digests whole_digests = DigestsOf(whole);
    size_t beyond = 0;
    const std::vector<uint8_t> normals = Texels(bridge.normals.texture.Get(), 8);
    for (size_t index = 0; index < size_t{W} * H; ++index) {
      if (index % W < (width + 7) / 8 * 8 && index / W < (height + 7) / 8 * 8) continue;
      beyond += std::any_of(&normals[index * 8], &normals[index * 8] + 8, [](uint8_t byte) { return byte != 0; }) ? 1 : 0;
    }
    std::printf("  G2 %u x %u: %zu normals beyond the render size's groups\n", width, height, beyond);
    CHECK("G2", beyond == 0);
    for (size_t index = 0; index < 4; ++index) CHECK("G2", bridge_digests[index] != whole_digests[index]);
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
  }

  // G1.
  for (const bool decal : {false, true}) {
    present(half);
    Fill(gbuffer, decal ? 13 : 12);
    aa::ArmGuidesCheck();
    copy_depth(gbuffer.depth.texture.Get(), copy.texture.Get());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    CHECK("G1", runtime.guides_check_frame == runtime.frame);
    if (decal) Invert(gbuffer, 3000, 2000);
    const uint64_t normal_before = Digest(gbuffer.colour[0].Get(), 4);
    const size_t logged = log_lines.size();
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    CHECK("G1", LogHas(logged, "differ (valid)") && !LogHas(logged, "VOID"));
    CHECK("G1", decal ? (LogHas(logged, ": FAIL (") && !LogHas(logged, ": PASS (")) : (LogHas(logged, ": PASS (") && !LogHas(logged, ": FAIL (")));
    CHECK("G1", Digest(gbuffer.colour[0].Get(), 4) == normal_before && runtime.guides_check_frame == UINT64_MAX);
    for (size_t index = logged; index < log_lines.size(); ++index) std::printf("  log: %s\n", log_lines[index].c_str());
  }
  {
    present(dlaa);
    const size_t logged = log_lines.size();
    aa::ArmGuidesCheck();
    CHECK("G1", LogHas(logged, "needs Ray-Traced AO at Half Resolution (NVIDIA)") && !runtime.guides_check_armed);
    present(half);
    aa::ArmGuidesCheck();
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    aa::TraceGuides(context.Get(), gbuffer.depth.srv.Get());
    CHECK("G1", LogHas(logged, "nothing to check") && !runtime.guides_check_armed && runtime.guides_check_frame == UINT64_MAX);
  }

  // The sun the rays take (rt_sun.cs), for the skin of L1 - L3 and S1.
  const ComPtr<ID3D11Texture2D> sun = Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  constexpr std::array<std::array<float, 4>, 16> SUN_TEXELS = {{{0.f, 0.f, -1.f, 1.f}}};
  context->UpdateSubresource(sun.Get(), 0, nullptr, SUN_TEXELS.data(), sizeof(SUN_TEXELS), 0);
  bridge.rt_sun = {.texture = sun, .srv = View(sun.Get())};
  CHECK("setup", bridge.rt_sun.srv != nullptr);

  // Channel 2 without a black: black skin has no light.
  const auto never_black = [&]() {
    std::vector<uint8_t> colours = Texels(gbuffer.colour[1].Get(), 4);
    for (uint8_t& value : colours) value |= 0x10;
    context->UpdateSubresource(gbuffer.colour[1].Get(), 0, nullptr, colours.data(), W * 4, 0);
  };

  // L1 - L3: the lighting models.
  {
    constexpr std::array<uint32_t, 5> MODELS = {1, 3, 2, 0x83, 0xFF};
    const auto is_skin = [&](size_t index) { return (MODELS[(index % W) / 8 % MODELS.size()] & 15) == 3; };
    const auto is_left = [](size_t index) { return index % W < W / 2; };
    const auto row_of = [](size_t index) { return index / W / 8 % 3; };  // turned, turned without wrap light, that facing the sun
    std::vector<uint32_t> stencil(size_t{W} * H);
    std::vector<uint32_t> channel_1(stencil.size());
    std::vector<uint32_t> channel_3(stencil.size());
    for (size_t index = 0; index < stencil.size(); ++index) {
      stencil[index] = (MODELS[(index % W) / 8 % MODELS.size()] << 24) | 0x800000u;
      channel_3[index] = is_skin(index) ? ((row_of(index) == 0) ? SKIN_WRAPPED : SKIN_BARE) : 0x00405060u;
      channel_1[index] = (row_of(index) == 2) ? NORMAL_TO_SUN : NORMAL_TURNED;
    }
    GBuffer modelled = gbuffer;
    modelled.depth = MakeDepth(W, H, 1, stencil.data());
    for (size_t index = 0; index < stencil.size(); ++index) {
      stencil[index] = is_left(index) ? ((1u << 24) | 0x900000u) : (stencil[index] - (1u << 24));
    }
    const Depth with_water = MakeDepth(W, H, 1, stencil.data());
    CHECK("setup", modelled.depth.srv != nullptr && with_water.srv != nullptr);
    // The pixels that miss: skin without channel 2's rgb, water with a diffuse albedo or without its roughness (0.03: 8), the skin bit wrong.
    const auto missed = [&](bool water) {
      const std::vector<uint8_t> colour = Texels(gbuffer.colour[1].Get(), 4);
      const std::vector<uint8_t> diffuse = tw_test::AlbedoBytes<uint8_t>(Texels(bridge.diffuse_albedo.texture.Get(), 8));
      const std::vector<uint8_t> roughness = Texels(bridge.roughness.texture.Get(), 1);
      const std::vector<uint8_t> normals = Texels(bridge.normals.texture.Get(), 8);
      std::array<size_t, 3> misses = {};  // the skin's, the water's, the skin bit's
      for (size_t index = 0; index < roughness.size(); ++index) {
        const uint8_t* const wanted = &colour[index * 4];  // blue first
        const uint8_t* const got = &diffuse[index * 4];
        uint16_t bit = 0;
        std::memcpy(&bit, &normals[(index * 8) + 6], 2);
        misses[2] += (bit == ((is_skin(index) && row_of(index) != 1 && !(water && is_left(index))) ? HALF_GUIDE_LIT_BEHIND : 0)) ? 0 : 1;
        if (water && is_left(index)) {
          misses[1] += (got[0] == 0 && got[1] == 0 && got[2] == 0 && roughness[index] == 8) ? 0 : 1;
        } else if (is_skin(index)) {
          misses[0] += (got[0] == wanted[2] && got[1] == wanted[1] && got[2] == wanted[0]) ? 0 : 1;
        }
      }
      return misses;
    };
    const auto report = [&](const char* bar, const std::array<size_t, 3>& misses) {
      std::printf("  %s: %zu skin and %zu water pixels miss, %zu with a wrong skin bit\n", bar, misses[0], misses[1], misses[2]);
      CHECK(bar, misses[0] == 0 && misses[1] == 0 && misses[2] == 0);
    };
    present(half_rr);
    sun_draw(modelled.depth.dsv.Get(), modelled.Bound());
    present(half_rr);
    Fill(gbuffer, 15);
    context->UpdateSubresource(gbuffer.colour[0].Get(), 0, nullptr, channel_1.data(), W * 4, 0);
    never_black();
    context->UpdateSubresource(gbuffer.colour[2].Get(), 0, nullptr, channel_3.data(), W * 4, 0);
    ClearBridge();
    aa::ArmGuidesCheck();
    copy_depth(modelled.depth.texture.Get(), copy.texture.Get());
    context->OMSetRenderTargets(0, nullptr, modelled.depth.dsv.Get());
    const std::array<ID3D11ShaderResourceView*, 2> game_views = {other.srv.Get(), copy.srv.Get()};
    context->CSSetShaderResources(11, 2, game_views.data());
    aa::TraceGuides(context.Get(), copy.srv.Get());
    ComPtr<ID3D11DepthStencilView> bound_target;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> bound_views;
    context->OMGetRenderTargets(0, nullptr, bound_target.GetAddressOf());
    context->CSGetShaderResources(11, 1, bound_views[0].GetAddressOf());
    context->CSGetShaderResources(12, 1, bound_views[1].GetAddressOf());
    CHECK("L1", bound_target == modelled.depth.dsv && bound_views[0] == other.srv && bound_views[1] == copy.srv);
    CHECK("L1", !twattila::material_id::state.uav);
    report("L1", missed(false));
    ClearBridge();
    const size_t logged = log_lines.size();
    sun_draw(modelled.depth.dsv.Get(), modelled.Bound());
    report("L2", missed(false));
    CHECK("L2", LogHas(logged, ": PASS (") && !LogHas(logged, ": FAIL ("));
    for (size_t index = 0; index < channel_3.size(); ++index) {
      if (is_left(index)) channel_3[index] = 0x04405060u;
    }
    context->UpdateSubresource(gbuffer.colour[2].Get(), 0, nullptr, channel_3.data(), W * 4, 0);
    context->CopyResource(modelled.depth.texture.Get(), with_water.texture.Get());
    context->PSSetShaderResources(0, 4, modelled.Bound().data());
    context->PSSetShaderResources(8, 1, modelled.depth.srv.GetAddressOf());
    aa::RewriteGuides(context.Get());
    report("L3", missed(true));
    context->ClearState();
  }

  // E1: what glows.
  {
    const auto shader_file = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src/games/twpharaohdynasties/aa_rr_guides.cs_5_0.hlsl";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11ComputeShader> pharaoh;
    CHECK("setup", SUCCEEDED(D3DCompileFromFile(shader_file.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), nullptr))
                       && SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, pharaoh.GetAddressOf())));
    const auto own_shader = std::exchange(runtime.objects.rr_guides, pharaoh);
    bridge.rr_diffuse_albedo.texture = Texture(W, H, GUIDE_FORMATS[0], D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    device->CreateUnorderedAccessView(bridge.rr_diffuse_albedo.texture.Get(), nullptr, bridge.rr_diffuse_albedo.uav.GetAddressOf());
    const auto clear = [&] {
      constexpr std::array<UINT, 4> ZERO = {};
      ClearBridge();
      context->ClearUnorderedAccessViewUint(bridge.rr_diffuse_albedo.uav.Get(), ZERO.data());
    };
    const auto is_banner = [](size_t index) { return index % W / 8 % 2 == 0; };
    const auto is_left = [](size_t index) { return index % W < W / 2; };
    std::array<std::vector<uint32_t>, 3> channels;  // blue lowest
    for (auto& channel : channels) channel.resize(size_t{W} * H);
    for (size_t index = 0; index < channels[0].size(); ++index) {
      channels[0][index] = 0x80804060u;
      channels[1][index] = is_banner(index) ? 0xFF804000u : 0xFF305070u;
      channels[2][index] = is_banner(index) ? 0x0A000000u : 0x000A0A0Au;
    }
    const auto upload = [&] {
      for (size_t channel = 0; channel < 3; ++channel) context->UpdateSubresource(gbuffer.colour[channel].Get(), 0, nullptr, channels[channel].data(), W * 4, 0);
    };
    constexpr double RED = 128. / 255.;
    constexpr double GREEN = 64. / 255.;
    const auto mixed = tw_test::GlowAlbedo({}, {4. * RED, 4. * GREEN, 0.}, {});
    // The pixels that miss: a banner, any other.
    const auto missed = [&](bool water) {
      using Halves = std::array<uint16_t, 4>;
      const std::vector<uint8_t> rays = Texels(bridge.diffuse_albedo.texture.Get(), 8);
      const std::vector<uint8_t> own = Texels(bridge.rr_diffuse_albedo.texture.Get(), 8);
      std::array<size_t, 2> misses = {};
      for (size_t index = 0; index < channels[0].size(); ++index) {
        Halves rays_texel = {};
        Halves own_texel = {};
        std::memcpy(rays_texel.data(), &rays[index * 8], 8);
        std::memcpy(own_texel.data(), &own[index * 8], 8);
        const auto value = [](uint16_t half) { return DirectX::PackedVector::XMConvertHalfToFloat(half); };
        if (is_banner(index) && !(water && is_left(index))) {
          bool holds = true;
          for (size_t channel = 0; channel < 3; ++channel) {
            holds = holds && std::abs(value(own_texel[channel]) - mixed[channel]) <= 2e-3 && std::abs(value(rays_texel[channel]) - 0.0001f) <= 1e-6f;
          }
          misses[0] += holds ? 0 : 1;
        } else {
          misses[1] += (own_texel == rays_texel && value(own_texel[3]) == 1.f) ? 0 : 1;
        }
      }
      return misses;
    };
    const auto report = [&](const char* when, const std::array<size_t, 2>& misses) {
      std::printf("  E1 %s: %zu banner and %zu other pixels miss\n", when, misses[0], misses[1]);
      CHECK("E1", misses[0] == 0 && misses[1] == 0);
    };
    present({.method = aa::Method::DLAA, .ray_reconstruction = true, .glow_guide = true});
    upload();
    clear();
    sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
    report("the sun light draw", missed(false));
    for (size_t index = 0; index < channels[0].size(); ++index) {
      if (!is_left(index)) continue;
      channels[1][index] = 0xFFFFFFFFu;
      channels[2][index] = 0x40000000u;
    }
    upload();
    clear();
    context->PSSetShaderResources(0, 4, gbuffer.Bound().data());
    aa::RewriteGuides(context.Get());
    report("after the water", missed(true));
    clear();
    const uint64_t cleared = Digest(bridge.rr_diffuse_albedo.texture.Get(), 8);
    reference();
    CHECK("E1", Digest(bridge.rr_diffuse_albedo.texture.Get(), 8) == cleared);
    context->ClearState();
    bridge.rr_diffuse_albedo = {};
    runtime.objects.rr_guides = own_shader;
  }

  // E3: water behind the sun light draw.
  for (const char* const game : {"twwarhammer", "twwarhammer2"}) {
    const auto shader_file = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src/games" / game / "aa_rr_guides.cs_5_0.hlsl";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11ComputeShader> warhammer;
    CHECK("setup", SUCCEEDED(D3DCompileFromFile(shader_file.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), nullptr))
                       && SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, warhammer.GetAddressOf())));
    const auto own_shader = std::exchange(runtime.objects.rr_guides, warhammer);
    const auto upload = [&](bool water) {
      const std::array<uint32_t, 3> bed = {0x80804060u, 0xFF305070u, 0x000A0A0Au};
      std::vector<uint32_t> texels(size_t{W} * H);
      for (size_t channel = 0; channel < 3; ++channel) {
        for (size_t index = 0; index < texels.size(); ++index) {
          texels[index] = (water && index % W < W / 2) ? std::array<uint32_t, 3>{0x80708010u, 0xFF000000u, 0x40000000u}[channel] : bed[channel];
        }
        context->UpdateSubresource(gbuffer.colour[channel].Get(), 0, nullptr, texels.data(), W * 4, 0);
      }
    };
    ComPtr<ID3D11Device5> device5;
    ComPtr<ID3D11DeviceContext4> context4;
    CHECK("setup", SUCCEEDED(device.As(&device5)) && SUCCEEDED(context.As(&context4)));
    struct Case {
      const char* name;
      bool reconstruct;
      bool water_rays;
    };
    for (const auto& [name, reconstruct, water_rays] : {Case{"no water reflections", true, false}, Case{"water reflections", true, true}, Case{"no Ray Reconstruction", false, false}}) {
      present({.method = aa::Method::DLAA, .ray_reconstruction = reconstruct, .ray_traced_guides = true});
      upload(false);
      ClearBridge();
      sun_draw(gbuffer.depth.dsv.Get(), gbuffer.Bound());
      const Digests bed = BridgeDigests();
      upload(true);
      if (water_rays) aa::RewriteSunGuides(context.Get());
      // The last request had no result: its value is waited for before the next write (here the fence has it already).
      CHECK("setup", SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf())))
                         && SUCCEEDED(context4->Signal(bridge.fence.Get(), 1)));
      bridge.deferred = 1;
      aa::RewriteReconstructionGuides(context.Get());
      const bool waited = bridge.deferred == 0;
      bridge.deferred = 0;
      bridge.fence.Reset();
      const Digests after = BridgeDigests();
      const Digests with_water = reference();
      std::printf("  E3 %s, %s: the guides hold %s, waited %d\n", game, name, after == with_water ? "the water" : (after == bed ? "the bed" : "neither"), waited ? 1 : 0);
      CHECK("E3", bed != with_water && after == (reconstruct ? with_water : bed));
      CHECK("E3b", waited == reconstruct);
    }
    context->ClearState();
    runtime.objects.rr_guides = own_shader;
  }

  // S1, S2: the marks.
  {
    namespace marks = twattila::material_id;
    using Marked = marks::MarkedShader;
    static constexpr Marked STRAND = {.mark = marks::MARK_STRAND};
    static constexpr Marked UNIT = {.mark = marks::MARK_UNIT};
    static constexpr Marked ONE_SIDED = {.mark = marks::MARK_STRAND_ONE_SIDED};
    static constexpr Marked SHEET = {.mark = marks::MARK_SHEET};
    static constexpr float LIGHT_THROUGH = 1.f;
    static constexpr float NO_LIGHT_THROUGH = 0.f;
    static constexpr Marked BANNER_LIT = {.mark = marks::MARK_STRAND_ONE_SIDED, .sheet_row = &LIGHT_THROUGH};
    static constexpr Marked FLAG = {.mark = marks::MARK_SHEET, .when_written = true};
    static constexpr Marked BANNER_SOLID = {.mark = marks::MARK_STRAND_ONE_SIDED, .sheet_row = &NO_LIGHT_THROUGH};
    constexpr char VERTEX[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * 2.f - 1.f, 0.5f, 1.f); }";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11VertexShader> vertex_shader;
    CHECK("setup", SUCCEEDED(D3DCompile(VERTEX, sizeof(VERTEX) - 1, "marks", nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr))
                       && SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
    // As the game's scene draws: masks FF, the reference written where the depth passes; `asks`: only over that reference.
    const auto state_of = [&](D3D11_COMPARISON_FUNC asks) {
      const D3D11_DEPTH_STENCILOP_DESC face = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, asks};
      const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL,
                                             .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF, .FrontFace = face, .BackFace = face};
      ComPtr<ID3D11DepthStencilState> state;
      device->CreateDepthStencilState(&desc, state.GetAddressOf());
      return state;
    };
    const ComPtr<ID3D11DepthStencilState> writes = state_of(D3D11_COMPARISON_ALWAYS);
    const ComPtr<ID3D11DepthStencilState> asks_less = state_of(D3D11_COMPARISON_LESS);
    const D3D11_RASTERIZER_DESC both_sides_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    ComPtr<ID3D11RasterizerState> both_sides;
    device->CreateRasterizerState(&both_sides_desc, both_sides.GetAddressOf());
    struct Draw {
      UINT reference = 0;
      std::vector<const Marked*> marked;  // the table's rows its shaders have
      ID3D11DepthStencilState* state = nullptr;
      ID3D11Buffer* vertices = nullptr;
    };
    struct Column {
      const char* name = "";
      const char* bar = "";
      std::vector<Draw> draws;
      float id = 0.f;
      uint8_t mark = 0;           // every asker's
      uint8_t backface_mark = 0;  // the Back-Face Rejection's alone
      bool skin = false;          // the game's own bits, marked or not
      uint8_t lost = 0;           // those its mark takes out of the byte
    };
    const auto vertices_of = [&](D3D11_USAGE usage) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = 64, .Usage = usage, .BindFlags = D3D11_BIND_VERTEX_BUFFER, .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC) ? D3D11_CPU_ACCESS_WRITE : 0u};
      ComPtr<ID3D11Buffer> buffer;
      CHECK("setup", SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf())));
      return buffer;
    };
    const ComPtr<ID3D11Buffer> written_vertices = vertices_of(D3D11_USAGE_DYNAMIC);
    const ComPtr<ID3D11Buffer> fixed_vertices = vertices_of(D3D11_USAGE_DEFAULT);
    const std::vector<Column> columns = {
        {"a solid", "S1", {{129, {}, writes.Get()}}, 0.f},
        {"a leaf", "S1", {{1, {&STRAND}, writes.Get()}}, 2.f, 0x10, 0x10},
        {"grass", "S1", {{65, {&STRAND}, writes.Get()}}, 2.f, 0x10, 0x10},
        {"a branch", "S1", {{1, {&ONE_SIDED}, writes.Get()}}, 2.f, 0x30, 0},
        {"a branch on the grass' reference", "S1", {{65, {&ONE_SIDED}, writes.Get()}}, 2.f, 0x30, 0, false, 0x40},
        {"a soldier's skin", "S1", {{3, {&UNIT}, writes.Get()}}, 3.f, 0x20, 0, true},
        {"a soldier's cloth", "S1", {{1, {&UNIT}, writes.Get()}}, 3.f, 0x20, 0},
        {"a ship's skinned sail", "S1", {{1, {&UNIT, &ONE_SIDED}, writes.Get()}}, 2.f, 0x30, 0},
        {"the sail, its cloth's row first", "S1", {{1, {&ONE_SIDED, &UNIT}, writes.Get()}}, 2.f, 0x30, 0},
        {"a sail light goes through", "S1", {{1, {&SHEET}, writes.Get()}}, 2.f, 0x70, 0},
        {"a ship's such sail", "S1", {{1, {&UNIT, &SHEET}, writes.Get()}}, 2.f, 0x70, 0},
        {"that sail, its cloth's row first", "S1", {{1, {&SHEET, &UNIT}, writes.Get()}}, 2.f, 0x70, 0},
        {"a sail on the grass' reference", "S1", {{65, {&SHEET}, writes.Get()}}, 2.f, 0x70, 0},
        {"a unit banner, its row on", "S1", {{1, {&BANNER_LIT}, writes.Get()}}, 2.f, 0x70, 0},
        {"a unit banner, its row off", "S1", {{1, {&BANNER_SOLID}, writes.Get()}}, 2.f, 0x30, 0},
        {"a flag, its vertices written by the game", "S1", {{1, {&FLAG}, writes.Get(), written_vertices.Get()}}, 2.f, 0x70, 0},
        {"a house by the flag's shader", "S2", {{1, {&FLAG}, writes.Get(), fixed_vertices.Get()}}, 0.f},
        {"a solid over a leaf", "S1", {{1, {&STRAND}, writes.Get()}, {1, {}, writes.Get()}}, 0.f},
        {"a leaf over a soldier", "S1", {{3, {&UNIT}, writes.Get()}, {1, {&STRAND}, writes.Get()}}, 2.f, 0x10, 0x10},
        {"cloth that takes decals", "S2", {{129, {&STRAND}, writes.Get()}}, 0.f},
        {"a test that asks the reference", "S2", {{1, {&STRAND}, asks_less.Get()}}, 0.f},
    };
    using Arguments = renodx::utils::command_action::DrawArguments;
    using Context = renodx::utils::command_action::CommandContext<Arguments>;
    // The scene's draws write its depth; the sun draws bind the read-only view beside its shader view, which D3D11 drops beside `written`.
    const Depth target = MakeDepth(W, H);
    ComPtr<ID3D11DepthStencilView> written;
    const D3D11_DEPTH_STENCIL_VIEW_DESC written_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    device->CreateDepthStencilView(target.texture.Get(), &written_desc, written.GetAddressOf());
    // A draw as command_action runs it: the callbacks, the draw, their finalizers from the last.
    const auto draw = [&](const Draw& one, bool drawn) {
      context->OMSetDepthStencilState(one.state, one.reference);
      constexpr UINT STRIDE = 16;
      constexpr UINT OFFSET = 0;
      context->IASetVertexBuffers(0, 1, &one.vertices, &STRIDE, &OFFSET);
      std::vector<std::pair<renodx::utils::command_action::CallbackResult<Context>, const Marked*>> results;
      Context command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
      for (const Marked* const marked : one.marked) {
        command.callback_data = marked;
        results.emplace_back(marks::OnMarkedDraw.template operator()<Marked>(command), marked);
      }
      if (drawn) context->Draw(3, 0);
      for (auto result = results.rbegin(); result != results.rend(); ++result) {
        command.callback_data = result->second;
        if (result->first.finalize_callback != nullptr) result->first.finalize_callback(command, result->first.post_data);
      }
      ComPtr<ID3D11DepthStencilState> state;
      UINT reference = 0;
      context->OMGetDepthStencilState(state.GetAddressOf(), &reference);
      return state.Get() == one.state && reference == one.reference;
    };
    const UINT column_width = W / static_cast<UINT>(columns.size());
    const std::vector<uint32_t> turned(size_t{W} * H, NORMAL_TURNED);
    const std::vector<uint32_t> wrapped(turned.size(), SKIN_WRAPPED & 0x00FFFFFFu);  // no water flag on the solids
    std::vector<uint8_t> plain_stencil;  // without the marks
    for (const uint32_t asker : {uint32_t{0}, marks::MARKS_RAYS, marks::MARKS_BACKFACE}) {
      const bool wanted = asker != 0;
      const bool backface = asker == marks::MARKS_BACKFACE;
      present(half_rr);
      Fill(gbuffer, 16);
      never_black();
      context->UpdateSubresource(gbuffer.colour[0].Get(), 0, nullptr, turned.data(), W * 4, 0);
      context->UpdateSubresource(gbuffer.colour[2].Get(), 0, nullptr, wrapped.data(), W * 4, 0);
      ClearBridge();
      marks::SetMarks(marks::MARKS_RAYS, asker == marks::MARKS_RAYS);
      marks::SetMarks(marks::MARKS_BACKFACE, backface);
      context->ClearState();
      context->ClearDepthStencilView(written.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 129);
      context->OMSetRenderTargets(0, nullptr, written.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->RSSetState(both_sides.Get());
      for (size_t index = 0; index < columns.size(); ++index) {
        const D3D11_VIEWPORT viewport = {.TopLeftX = static_cast<float>(index * column_width), .Width = static_cast<float>(column_width), .Height = H, .MaxDepth = 1.f};
        context->RSSetViewports(1, &viewport);
        for (const Draw& one : columns[index].draws) CHECK("S1", draw(one, true));
      }
      if (asker == marks::MARKS_RAYS) {
        constexpr int DRAWS = 100000;
        const auto time = [&](const Draw& one) {
          LARGE_INTEGER from;
          LARGE_INTEGER to;
          LARGE_INTEGER rate;
          QueryPerformanceFrequency(&rate);
          QueryPerformanceCounter(&from);
          for (int count = 0; count < DRAWS; ++count) draw(one, false);
          QueryPerformanceCounter(&to);
          return static_cast<double>(to.QuadPart - from.QuadPart) * 1e9 / static_cast<double>(rate.QuadPart) / DRAWS;
        };
        const double plain = time({.reference = 3, .marked = {}, .state = writes.Get()});
        std::printf("  S2 cost: a marked draw takes %.0f ns more than an unmarked one's %.0f (report)\n", time({.reference = 3, .marked = {&UNIT}, .state = writes.Get()}) - plain, plain);
      }
      context->ClearState();
      const std::vector<uint8_t> stencil = Texels(target.texture.Get(), 4);
      if (!wanted) {
        plain_stencil = stencil;
      }
      GBuffer marked = gbuffer;
      marked.depth = target;
      sun_draw(marked.depth.dsv.Get(), marked.Bound());
      const std::vector<uint8_t> normals = Texels(bridge.normals.texture.Get(), 8);
      for (size_t index = 0; index < columns.size(); ++index) {
        const uint8_t expected_mark = wanted ? (backface ? columns[index].backface_mark : columns[index].mark) : uint8_t{0};
        const uint8_t lost = (expected_mark != 0) ? columns[index].lost : uint8_t{0};
        const float expected = (expected_mark != 0) ? columns[index].id : 0.f;
        const char* const bar = !wanted ? "S2" : (backface ? "S3" : columns[index].bar);
        // 66 a sheet's: NRD's 2 and GUIDE_SHEET.
        const uint16_t expected_half = (expected_mark == marks::MARK_SHEET) ? 0x5420 : columns[index].skin ? ((expected != 0.f) ? 0x4700 : HALF_GUIDE_LIT_BEHIND) : ((expected == 0.f) ? 0 : ((expected == 2.f) ? 0x4000 : 0x4200));
        size_t misses = 0;
        size_t changed = 0;
        size_t wrong_marks = 0;
        for (size_t y = 0; y < H; ++y) {
          for (size_t x = index * column_width; x < (index + 1) * column_width; ++x) {
            uint16_t id = 0;
            std::memcpy(&id, &normals[((y * W) + x) * 8 + 6], 2);
            misses += (id != expected_half) ? 1 : 0;
            const uint8_t byte = stencil[(((y * W) + x) * 4) + 3];
            const uint8_t plain = plain_stencil[(((y * W) + x) * 4) + 3];
            changed += (((byte ^ plain) & ~(expected_mark | lost)) != 0) ? 1 : 0;
            wrong_marks += (byte != ((plain & ~lost) | expected_mark)) ? 1 : 0;
          }
        }
        std::printf("  %s %s, %s: id %.0f%s, %zu pixels miss, %zu with the game's bits changed; mark 0x%02X, %zu without it\n", bar, columns[index].name,
                    !wanted ? "marks off" : (backface ? "marks for Back-Face Rejection" : "marks on"), expected, columns[index].skin ? " + skin" : "", misses, changed, expected_mark, wrong_marks);
        CHECK(bar, misses == 0 && changed == 0);
        CHECK("S3", wrong_marks == 0);
      }
    }
    marks::SetMarks(marks::MARKS_BACKFACE, false);
    context->ClearState();
  }

  // R1: TraceScene over a fake helper (the bounce test's: it answers each request at once, never steady).
  {
    static bridge_ns::Shared shared = {};
    shared.ready = 1;
    bridge.shared = &shared;
    bridge.ray_tracing = true;
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ComPtr<ID3D11Device5> device5;
    CHECK("setup", SUCCEEDED(device.As(&device5))
                       && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf()))));
    std::atomic<bool> stop = false;
    std::thread helper([&] {
      while (!stop.load()) {
        if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
        shared.evaluated = 1;
        shared.done_value = shared.value;
        SetEvent(bridge.done);
      }
    });
    constexpr uint32_t HALF_FLAGS = bridge_ns::RT_SCENE_AO_HALF | bridge_ns::RT_SCENE_AO_GUIDES;
    for (const uint32_t before : {0u, 1u}) {
      for (const uint32_t flags : {0u, HALF_FLAGS}) {
        shared.rt_guides = before;
        const bool answered = bridge_ns::TraceScene(context.Get(), {.scene_flags = flags});
        CHECK("R1", answered && shared.rt_guides == before && shared.rt_scene_flags == (flags | bridge_ns::RT_SCENE_JITTER));  // TraceScene's own
        std::printf("  R1 rt_guides before %u, scene flags 0x%X: rt_guides %u, rt_scene_flags 0x%X (answered %d)\n", before, flags,
                    shared.rt_guides, shared.rt_scene_flags, answered ? 1 : 0);
      }
    }
    stop.store(true);
    helper.join();
    bridge.shared = nullptr;
  }
#endif
  std::printf(failures == 0 ? "TRACE GUIDES (%s): ALL PASSED\n" : "TRACE GUIDES (%s): %d FAILED\n",
#if defined(RENODX_TW_SKIN_STENCIL)
              "skin by the stencil",
#elif defined(TW_TRACE_GUIDES_NEW)
              control ? "new, control" : "new",
#else
              "base",
#endif
              failures);
  return failures;
}
