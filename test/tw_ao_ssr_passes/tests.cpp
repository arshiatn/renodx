// The host side of twattila's AO pass (ao_pass.hpp), AO filter (ao_filter.hpp) and reflections' pyramid and resolve
// (ssr_hiz.hpp) on a D3D11 device, with ReShade's command list mocked:
// 1. Reflections, the depth at t1 (Rome II's slot) and nothing at t3: between the hooks the draw has the pyramid at t10 and
//    the hit target third; after them the game's view at t10, all 8 of its targets and its depth-stencil are bound again,
//    the resolve ran (it found the depth at t1), the compute stage holds what it held and no game object gained a
//    reference. With the march off t10 is empty in the draw and the game's again after it. The resolve's history is kept
//    from one frame to the next and starts again at another render size. Its cameras from this frame's eye (V16) where the
//    main view's are known at it (b0 one of their uploads this frame) and were at the last frame's resolve: over 10 frames
//    known no, yes, yes, yes, no, yes, yes, then b0 an older upload, then yes, yes:
//    b2 says 0 0 1 1 0 0 1, 0, 0 1, its rows from this frame's eye the inverse of this frame's rows as uploaded and the last
//    frame's as uploaded (anti_aliasing.hpp HistoryCamerasNow), bit for bit. OnReflectionDrawn without its draw changes
//    nothing; a draw without its OnReflectionDrawn holds the game's objects until OnDestroyDevice, also with
//    the march off in that draw or since.
// 2. The AO filter: the compute stage's bindings (t0-t2, b0-b3, u0, s0) and the references as before, with and without a
//    sun mapping. At a sun draw the game's view is held (no other view can get its address) until the next present.
// 3. The AO pass, settings of 20 bytes against a page that cannot be read: the buffer at b13 holds them and zeros; the
//    game's shader, b13 and targets are back after the draw.
//    OWN: what the Light Bounce's history asks of anti_aliasing.hpp at that camera (OwnMotionNow; run.ps1 -Mutants T6, T7).
// 1-3 also leave early once or more each (a target that is multisampled or not alone, no depth, a depth of another size,
//    no camera) with every reference count as before: a regression check, the headers before these fixes pass it too.
// 4. A shader that the device refuses: the game's draw as it was, one line in the log with the HRESULT over 3 draws, no
//    entry kept; then the right bytes are drawn.
// 5. B4 (d_ao_noise.md 5.1): Update's truth table, section 3.1: Ray Reconstruction x NRD x scale {1, 4/3, 2, 4} x Temporal
//    Smoothing x Denoiser x bitmask; white noise (a whole code below 0) only under RR at Full, NRD asked changes nothing; the
//    raw shader's own test of the addon's target (drawn with each row's settings) agrees with Update's in every row; a host
//    with both rows false (Pharaoh, Troy) gets no filter and no history.
// 6. ssao00 (the replaced HBAO): its test of the rays' ambient occlusion branches and returns before the first loop;
//    drawn over a step in the depth it writes 1 everywhere with the rays' ambient occlusion, below 1 beside the step
//    without.
// 7. The AO pass's history (d_ao_noise.md 3.6, B3's resets, B4's answers): the kind it binds at b11 each present: the
//    cameras known (KNOWN, with or without jitter), none without jitter (GAME: b0 and the kept b10), none under jitter
//    (NONE); NONE at the first frame and after a gap, Temporal Smoothing or Ray Reconstruction at Full toggled, another
//    render size or AO scale, a camera cut; another view's draw, after the main view's or before it, has none and keeps the
//    main view's; b0 an upload of the camera from an earlier frame: GAME (b0 and b10); a view that does not start at texel 0
//    (TopLeftX or TopLeftY 16) gets the game's AO. The histories R16G16_FLOAT. V16: two cameras 1 km from the map's origin uploaded
//    through JitterCamera and noted: its rows are the noted camera's with the jitter added in float32, bit for bit; b11
//    holds the rows from this frame's eye (RowsFromEye's of both frames' rows, the inverse of the uploaded rows, the last
//    eye from this one), bit for bit; an eye that is not a number: GAME.
// 8. (12-25, OLD38, OLD50 S1; written before its data) The AO pass's own textures at 58 % (2224 x 1251 in 3840 x 2160): the 3D image's size
//    over the AO scale (2224 x 1251; 1668 x 939 at 4/3), not the target's. Another view of the whole target makes them its size once: the
//    same textures over the next two frames of both views; another 3D size makes them that size again. Temporal Smoothing off lets the
//    histories go, Ray Reconstruction at Full all of them, in Update, before any draw. And the AO of the view is bit for bit the same over
//    two depths that differ past the view alone (depth_levels.hpp's last blocks take their texels there), without and with Exact Depth
//    Samples, at 32 steps a side: the first lies about 10 pixels away, on the depth itself. CONTROL (12-26): the setting changes the AO.
// 9. (12-25, OLD50 S1's other half, OP-425; written before its data) The same edge in twwarhammer2/bitmask_ao.hlsli (Warhammer I to III, Troy,
//    Pharaoh, Shogun 2) and depth_levels.hlsli's clamp (RTXPT's, rounded down). A 5 x 5 picture in an 8 x 8 depth, Level 1 with texels kept
//    past the picture: a sample at the edge gets the level's last texel inside, that one's own place and depth, within 1e-4. And
//    BitmaskVisibility of a 333 x 333 picture in a 512 x 512 depth is bit for bit the same over two depths that differ past the picture
//    alone. CONTROL: the clamp rounded up as RTXPT's half size fails both; the whole depth's size handed over fails the second.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/ao_filter.hpp"
#include "src/games/twattila/ao_pass.hpp"
#include "src/games/twattila/shared.h"
#include "src/games/twattila/ssr_hiz.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace action = renodx::utils::command_action;
namespace ao = twattila::ao_pass;
namespace filter = twattila::ao_filter;
namespace ssr = twattila::ssr_hiz;

extern "C" __declspec(dllexport) const char* const NAME = "AO and reflection passes test";

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;

int failures = 0;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  if (!passed) {
    ++failures;
  }
}

void Require(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL setup: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::exit(1);
}

ULONG References(IUnknown* object) {
  object->AddRef();
  return object->Release();
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// `texels`: its first content, 4 bytes each (none: not set).
Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT bind, UINT samples = 1, const void* texels = nullptr) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = samples}, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = texels, .SysMemPitch = width * 4};
  Require(device->CreateTexture2D(&desc, (texels != nullptr) ? &init : nullptr, &made.texture), "texture");
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) {
    Require(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv), "view");
  }
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) {
    Require(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv), "target");
  }
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) {
    Require(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav), "unordered access view");
  }
  return made;
}

ComPtr<ID3D11Buffer> MakeConstants(std::span<const float> values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  Require(device->CreateBuffer(&desc, &init, &buffer), "constants");
  return buffer;
}

ComPtr<ID3D11Buffer> MakeConstants(UINT bytes) { return MakeConstants(std::vector<float>(bytes / 4, 0.5f)); }

// A texture's texels, each a T.
template <typename T>
std::vector<T> ReadTexels(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Require(device->CreateTexture2D(&desc, nullptr, &staging), "staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map texture");
  std::vector<T> read(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(read.data() + size_t{row} * desc.Width, static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return read;
}

// The reference counts of the game's objects, to compare with later.
struct Counts {
  std::vector<IUnknown*> objects;
  std::vector<ULONG> references;

  explicit Counts(std::vector<IUnknown*> watched) : objects(std::move(watched)) {
    for (IUnknown* object : objects) references.push_back(References(object));
  }

  [[nodiscard]] size_t Changed() const {
    size_t changed = 0;
    for (size_t index = 0; index < objects.size(); ++index) changed += References(objects[index]) != references[index];
    return changed;
  }
};

std::vector<uint8_t> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const UINT bytes = desc.ByteWidth;
  desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Require(device->CreateBuffer(&desc, nullptr, &staging), "staging");
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  const auto* data = static_cast<const uint8_t*>(mapped.pData);
  std::vector<uint8_t> read(data, data + bytes);
  context->Unmap(staging.Get(), 0);
  return read;
}

// The game's own objects in the compute stage's t0-t3, b0-b3, u0, s0 and shader.
struct ComputeScene {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<Texture, 4> views;
  std::array<ComPtr<ID3D11Buffer>, 4> constants;
  Texture output = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11SamplerState> sampler;
  Counts counts{{}};

  ComputeScene() {
    std::vector<IUnknown*> objects;
    constexpr const char* SOURCE = "RWTexture2D<float> u : register(u0); [numthreads(1, 1, 1)] void main() { u[uint2(0, 0)] = 1; }";
    ComPtr<ID3DBlob> code;
    Require(D3DCompile(SOURCE, std::strlen(SOURCE), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, nullptr), "compute shader");
    Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "compute shader");
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP};
    Require(device->CreateSamplerState(&sampler_desc, &sampler), "sampler");
    context->CSSetShader(shader.Get(), nullptr, 0);
    for (UINT slot = 0; slot < 4; ++slot) {
      views[slot] = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
      constants[slot] = MakeConstants(64);
      context->CSSetShaderResources(slot, 1, views[slot].srv.GetAddressOf());
      context->CSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
      objects.insert(objects.end(), {views[slot].srv.Get(), constants[slot].Get()});
    }
    context->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    objects.insert(objects.end(), {shader.Get(), output.uav.Get(), sampler.Get()});
    counts = Counts(std::move(objects));
  }

  // How many slots hold another object than the game's, and how many of its objects have another count.
  [[nodiscard]] std::array<size_t, 2> Changed() const {
    size_t slots = 0;
    {
      ComPtr<ID3D11ComputeShader> now_shader;
      context->CSGetShader(&now_shader, nullptr, nullptr);
      slots += now_shader != shader;
      for (UINT slot = 0; slot < 4; ++slot) {
        ComPtr<ID3D11ShaderResourceView> view;
        context->CSGetShaderResources(slot, 1, &view);
        ComPtr<ID3D11Buffer> buffer;
        context->CSGetConstantBuffers(slot, 1, &buffer);
        slots += (view != views[slot].srv) + (buffer != constants[slot]);
      }
      ComPtr<ID3D11UnorderedAccessView> uav;
      context->CSGetUnorderedAccessViews(0, 1, &uav);
      ComPtr<ID3D11SamplerState> now_sampler;
      context->CSGetSamplers(0, 1, &now_sampler);
      slots += (uav != output.uav) + (now_sampler != sampler);
    }
    return {slots, counts.Changed()};
  }
};

using Targets = std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT>;

Targets BoundTargets(ComPtr<ID3D11DepthStencilView>* depth = nullptr) {
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> bound = {};
  ComPtr<ID3D11DepthStencilView> stencil;
  context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), &stencil);
  Targets targets;
  for (size_t index = 0; index < bound.size(); ++index) targets[index].Attach(bound[index]);
  if (depth != nullptr) {
    *depth = stencil;
  }
  return targets;
}

// V16: a noted camera's rows as JitterCamera uploads them (the jitter's clip share of the w row added in float32); rows in
// doubles stored as float32; the inverse of the uploaded rows from the camera's eye (frame_history::RowsFromEye).
std::array<float, 16> UploadedRows(const twattila::anti_aliasing::internal::Camera& camera) {
  std::array<float, 16> rows = camera.view_projection;
  for (size_t component = 0; component < 4; ++component) {
    rows[component] += camera.jitter_clip[0] * rows[12 + component];
    rows[4 + component] += camera.jitter_clip[1] * rows[12 + component];
  }
  return rows;
}

std::array<float, 16> Stored(const std::array<double, 16>& rows) {
  std::array<float, 16> elements;
  std::ranges::transform(rows, elements.begin(), [](double element) { return static_cast<float>(element); });
  return elements;
}

std::array<float, 16> InverseFromEye(const twattila::anti_aliasing::internal::Camera& camera) {
  const auto inverse = twattila::anti_aliasing::internal::Inverse(std::span<const double, 16>(twattila::frame_history::RowsFromEye(UploadedRows(camera), camera.position)));
  return inverse ? Stored(*inverse) : std::array<float, 16>{};
}

// A camera 1 km from the map's origin, where Attila's battles are fought, `moved` metres along x, with `jitter_clip`.
twattila::anti_aliasing::internal::Camera FarCamera(float moved, const std::array<float, 2>& jitter_clip) {
  twattila::anti_aliasing::internal::Camera camera = {.view_projection = {0.9f, 0.f, 0.1f, -700.f, 0.f, 1.6f, 0.2f, -100.f, 0.f, 0.f, 1.f, -500.f, 0.1f, 0.f, 0.995f, -480.f},
                                                     .position = {-881.8f + moved, 100.2f, 460.2f}, .jitter_clip = jitter_clip, .valid = true};
  camera.view_projection[3] -= 0.9f * moved;
  return camera;
}

ComPtr<ID3D11ShaderResourceView> BoundView(UINT slot) {
  ComPtr<ID3D11ShaderResourceView> view;
  context->PSGetShaderResources(slot, 1, &view);
  return view;
}

void TestReflections(reshade::api::command_list* cmd_list, reshade::api::device* game_device) {
  context->ClearState();
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  constexpr FLOAT HALF_WAY[4] = {0.5f, 0.f, 0.f, 0.f};
  context->ClearRenderTargetView(depth.rtv.Get(), HALF_WAY);
  const Texture at_t10 = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  std::array<Texture, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> target_pointers = {};
  for (size_t index = 0; index < targets.size(); ++index) {
    targets[index] = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    target_pointers[index] = targets[index].rtv.Get();
  }
  const Texture stencil = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11DepthStencilView> stencil_view;
  Require(device->CreateDepthStencilView(stencil.texture.Get(), nullptr, &stencil_view), "depth-stencil");
  const ComPtr<ID3D11Buffer> camera = MakeConstants(512);
  context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
  context->PSSetShaderResources(1, 1, depth.srv.GetAddressOf());
  context->PSSetShaderResources(10, 1, at_t10.srv.GetAddressOf());
  context->OMSetRenderTargets(static_cast<UINT>(target_pointers.size()), target_pointers.data(), stencil_view.Get());
  const ComputeScene compute;
  std::vector<IUnknown*> objects = {depth.srv.Get(), at_t10.srv.Get(), stencil_view.Get(), camera.Get()};
  objects.insert(objects.end(), target_pointers.begin(), target_pointers.end());
  const Counts game_objects(std::move(objects));

  auto& runtime = ssr::internal::runtime;
  for (const bool march : {true, false, true}) {
    ssr::Update(true, true, 1);
    runtime.history_valid = false;
    ssr::OnReflectionDraw(cmd_list, 1, march);
    const Targets during = BoundTargets();
    const bool drawn_right = march ? (BoundView(10) == runtime.objects.pyramid && during[0] == targets[0].rtv && during[1] == targets[1].rtv && during[2] == runtime.objects.hit_rtv)
                                   : (!BoundView(10) && during[2] == targets[2].rtv);
    ssr::OnReflectionDrawn(cmd_list);
    ComPtr<ID3D11DepthStencilView> stencil_after;
    const Targets after = BoundTargets(&stencil_after);
    size_t lost = stencil_after != stencil_view;
    for (size_t index = 0; index < after.size(); ++index) lost += after[index] != targets[index].rtv;
    Check(drawn_right, "1 march %d: the draw has the pyramid at t10 and the hit target third, or neither", march);
    Check(lost == 0 && BoundView(10) == at_t10.srv, "1 march %d: %zu of the game's 8 targets and depth-stencil not bound again (bar 0), its view at t10 is", march, lost);
    Check(runtime.history_valid == march, "1 march %d: the resolve %s (the depth at t1, none at t3)", march, runtime.history_valid ? "ran" : "did not run");
  }
  // The resolve's history over four frames without a gap, the 3D image at 100% in two, then at two thirds in two.
  std::array<bool, 4> starts_again = {};
  for (size_t index = 0; index < starts_again.size(); ++index) {
    twattila::frame_history::render_width = (index < 2) ? 0 : WIDTH * 2 / 3;
    twattila::frame_history::render_height = (index < 2) ? 0 : HEIGHT * 2 / 3;
    ssr::Update(true, true, 1);
    ssr::OnReflectionDraw(cmd_list, 1);
    ssr::OnReflectionDrawn(cmd_list);
    starts_again[index] = runtime.reset;
  }
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  Check(starts_again[2], "1 without a gap, the first resolve at 67%% after 100%% %s (bar: starts its history again)", starts_again[2] ? "starts its history again" : "reads the other size's");
  Check(!starts_again[0] && !starts_again[1] && !starts_again[3], "CONTROL 1 at the same size the history goes on (%d %d %d, bar 0 0 0)", starts_again[0], starts_again[1], starts_again[3]);

  // The cameras from this frame's eye (V16): known at the resolve now (b0 one of their uploads this frame) and at the last
  // frame's, else b0's and the kept b1.
  {
    namespace aa = twattila::anti_aliasing::internal;
    const aa::Camera noted = FarCamera(0.f, {0.0003f, -0.0002f});
    const aa::Camera previous = FarCamera(-0.17f, {-0.0001f, 0.0004f});
    aa::camera_watched = true;
    aa::runtime.camera = noted;
    aa::runtime.previous_camera = previous;
    aa::runtime.uploads = {{.buffer = camera.Get(), .held = camera, .camera = noted}};
    const auto inverse = InverseFromEye(noted);
    const auto previous_uploaded = Stored(twattila::frame_history::RowsFromEye(UploadedRows(previous), noted.position));
    struct Step {
      bool known;     // the main view's camera noted this frame
      bool uploaded;  // b0 its upload this frame
      bool from_eye;  // wanted
    };
    constexpr std::array<Step, 10> STEPS = {{{false, true, false}, {true, true, false}, {true, true, true}, {true, true, true}, {false, true, false},
                                             {true, true, false}, {true, true, true}, {true, false, false}, {true, true, false}, {true, true, true}}};
    size_t wrong = 0;
    size_t other_rows = 0;
    for (const auto& [known, uploaded, from_eye] : STEPS) {
      ++aa::runtime.frame;
      aa::runtime.camera_frame = known ? aa::runtime.frame : 0;
      aa::runtime.uploads[0].frame = uploaded ? aa::runtime.frame : aa::runtime.frame - 1;
      ssr::Update(true, true, 1);
      ssr::OnReflectionDraw(cmd_list, 1);
      ssr::OnReflectionDrawn(cmd_list);
      ssr::internal::ResolveSettings settings = {};
      const std::vector<uint8_t> bytes = ReadBuffer(runtime.objects.resolve_settings.Get());
      std::memcpy(&settings, bytes.data(), std::min(bytes.size(), sizeof(settings)));
      wrong += (settings.from_eye == 1.f) != from_eye;
      if (from_eye) other_rows += settings.inverse_view_projection != inverse || settings.previous_view_projection != previous_uploaded || inverse == std::array<float, 16>{};
    }
    Check(wrong == 0 && other_rows == 0, "1 V16 the resolve's cameras from this frame's eye over 10 frames (wanted 0 0 1 1 0 0 1, b0 an older upload 0, 0 1): %zu wrong, %zu with other rows (bar 0, 0)", wrong, other_rows);

    // The Light Bounce's own motion (OwnMotionNow) at that camera: the last frame's jitter less this one's (clip per w, y up) and
    // object_motion::Targets' first three views in order; without this frame's camera nothing.
    auto& moving = twattila::object_motion::internal::state.objects;
    moving.motion_srv = depth.srv;
    moving.drawn_motion_srv = at_t10.srv;
    moving.drawn_depth_srv = targets[0].srv;
    moving.motion_frame = aa::runtime.frame;
    const auto told = twattila::anti_aliasing::OwnMotionNow(context.Get(), camera.Get());
    aa::runtime.uploads[0].frame = aa::runtime.frame - 1;
    const auto untold = twattila::anti_aliasing::OwnMotionNow(context.Get(), camera.Get());
    const bool views = told.views[0] == depth.srv && told.views[1] == at_t10.srv && told.views[2] == targets[0].srv;
    Check(views && told.jitter_change == std::array<float, 2>{-0.0001f - 0.0003f, 0.0004f + 0.0002f} && !untold.views[0] && untold.jitter_change == std::array<float, 2>{},
          "1 OWN the Light Bounce's own motion: its three views in order %d, the jitter's change %g %g (bar -0.0004 0.0006); without this frame's camera none: %d", views ? 1 : 0, told.jitter_change[0],
          told.jitter_change[1], untold.views[0] ? 0 : 1);
    moving.motion_srv.Reset();
    moving.drawn_motion_srv.Reset();
    moving.drawn_depth_srv.Reset();
    moving.motion_frame = UINT64_MAX;
    aa::camera_watched = false;
    aa::runtime.camera = {};
    aa::runtime.previous_camera = {};
    aa::runtime.camera_frame = UINT64_MAX;
    aa::runtime.uploads.clear();
  }
  const auto [slots, counts] = compute.Changed();
  const size_t leaked = game_objects.Changed();
  Check(slots == 0 && counts == 0 && leaked == 0, "1 %zu compute slots hold another object, %zu and %zu of the game's objects another reference count (bar 0)", slots, counts, leaked);

  ssr::OnReflectionDrawn(cmd_list);
  Check(BoundView(10) == at_t10.srv && BoundTargets()[2] == targets[2].rtv, "1 after a draw that was not OnReflectionDraw's nothing changes");

  // Leaving early: no depth; no camera at the resolve; a multisampled target.
  const auto draw = [&] {
    ssr::Update(true, true, 1);
    ssr::OnReflectionDraw(cmd_list, 1);
    ssr::OnReflectionDrawn(cmd_list);
  };
  ID3D11ShaderResourceView* no_view = nullptr;
  context->PSSetShaderResources(1, 1, &no_view);
  draw();
  context->PSSetShaderResources(1, 1, depth.srv.GetAddressOf());
  ID3D11Buffer* no_buffer = nullptr;
  context->PSSetConstantBuffers(0, 1, &no_buffer);
  draw();
  context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
  {
    const Texture multisampled = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET, 4);
    const Counts multisampled_counts({multisampled.rtv.Get()});
    context->OMSetRenderTargets(1, multisampled.rtv.GetAddressOf(), nullptr);
    draw();
    const bool kept = BoundTargets()[0] == multisampled.rtv;
    context->OMSetRenderTargets(static_cast<UINT>(target_pointers.size()), target_pointers.data(), stencil_view.Get());
    Check(kept && multisampled_counts.Changed() == 0, "1 leaving early: the multisampled target stays bound, its reference count too");
  }
  const size_t early = game_objects.Changed();
  Check(early == 0, "1 leaving early without a depth, without a camera and with a multisampled target: %zu of the game's objects another reference count (bar 0)", early);

  // A draw whose OnReflectionDrawn never comes, then the device goes.
  ssr::Update(true, true, 1);
  ssr::OnReflectionDraw(cmd_list, 1);
  const size_t held = game_objects.Changed();
  ssr::OnDestroyDevice(game_device);
  const size_t still_held = game_objects.Changed();
  Check(held == 10 && still_held == 0, "1 a draw without its OnReflectionDrawn holds %zu of the game's objects (its 8 targets, depth-stencil and view at t10), after OnDestroyDevice %zu (bar 0)", held, still_held);
  // The march off in that draw (it holds the game's view at t10 alone); on in it and off since (nothing at t10: the targets).
  for (const bool marched : {false, true}) {
    context->OMSetRenderTargets(static_cast<UINT>(target_pointers.size()), target_pointers.data(), stencil_view.Get());
    context->PSSetShaderResources(10, 1, marched ? &no_view : at_t10.srv.GetAddressOf());
    ssr::Update(marched, marched, marched ? 1 : 0);
    ssr::OnReflectionDraw(cmd_list, 1);
    ssr::Update(false, false, 0);
    const size_t held_off = game_objects.Changed();
    ssr::OnDestroyDevice(game_device);
    const size_t still_held_off = game_objects.Changed();
    Check(held_off == (marched ? 9 : 1) && still_held_off == 0, "1 the same with the march %s: %zu held (bar %d), after OnDestroyDevice %zu (bar 0)", marched ? "on, then off" : "off", held_off, marched ? 9 : 1, still_held_off);
  }
}

void TestFilter(mock::CommandList* cmd_list, mock::Device* game_device) {
  context->ClearState();
  const Texture game_ao = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Buffer> camera = MakeConstants(512);
  const ComPtr<ID3D11Buffer> mapping = MakeConstants(64);
  const ComputeScene compute;
  auto& runtime = filter::internal::runtime;
  runtime.settings = {.temporal = true, .denoise = true};
  Check(filter::internal::Prepare(device.Get(), WIDTH, HEIGHT), "2 the filter's objects");
  for (ID3D11Buffer* sun_mapping : {mapping.Get(), static_cast<ID3D11Buffer*>(nullptr)}) {
    filter::internal::Filter(context.Get(), game_ao.srv.Get(), depth.srv.Get(), false, camera.Get(), sun_mapping);
    const auto [slots, counts] = compute.Changed();
    Check(slots == 0 && counts == 0, "2 sun mapping %d: %zu compute slots hold another object, %zu of the game's objects another reference count (bar 0)", sun_mapping != nullptr, slots, counts);
  }

  // The game's sun draws: its AO at t4, the G-buffer's depth at t3, the camera at b0.
  constexpr UINT AO_SLOT = 4;
  const twattila::light_bounce::SunDraw sun = {.ao_slot = AO_SLOT};
  game_device->back_buffer = {};
  game_device->back_buffer.texture.width = WIDTH;
  game_device->back_buffer.texture.height = HEIGHT;
  mock::Swapchain swapchain;
  swapchain.owner = game_device;
  const Texture half_depth = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const Texture other_ao = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const Counts game_objects({game_ao.srv.Get(), other_ao.srv.Get(), depth.srv.Get(), half_depth.srv.Get(), camera.Get()});
  // What a sun draw that has these bound reads at t4.
  const auto sun_draw = [&](ID3D11ShaderResourceView* ao, ID3D11ShaderResourceView* gbuffer_depth, ID3D11Buffer* constants) {
    context->PSSetShaderResources(3, 1, &gbuffer_depth);
    context->PSSetShaderResources(AO_SLOT, 1, &ao);
    context->PSSetConstantBuffers(0, 1, &constants);
    action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &sun};
    filter::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    const ComPtr<ID3D11ShaderResourceView> read = BoundView(AO_SLOT);
    ID3D11ShaderResourceView* no_view = nullptr;
    context->PSSetShaderResources(AO_SLOT, 1, &no_view);
    return read;
  };

  filter::Update(&swapchain, {.temporal = true, .denoise = true});
  const uint64_t filtered = runtime.filtered_frame;
  const bool untouched = !sun_draw(nullptr, depth.srv.Get(), camera.Get()) && sun_draw(game_ao.srv.Get(), nullptr, camera.Get()) == game_ao.srv
                         && sun_draw(game_ao.srv.Get(), half_depth.srv.Get(), camera.Get()) == game_ao.srv && sun_draw(game_ao.srv.Get(), depth.srv.Get(), nullptr) == game_ao.srv;
  const size_t early = game_objects.Changed();
  Check(untouched && runtime.filtered_frame == filtered && early == 0, "2 leaving early without an AO, a depth or a camera and with a depth of half the size: the game's AO read %d, %zu of the game's objects another reference count (bar 0)", untouched, early);

  const ULONG before = References(game_ao.srv.Get());
  const bool ours = sun_draw(game_ao.srv.Get(), depth.srv.Get(), camera.Get()) == runtime.objects.output.srv;
  const ULONG held = References(game_ao.srv.Get());
  const bool again = sun_draw(game_ao.srv.Get(), depth.srv.Get(), camera.Get()) == runtime.objects.output.srv;
  const bool other = sun_draw(other_ao.srv.Get(), depth.srv.Get(), camera.Get()) == other_ao.srv;
  Check(ours && again && other, "2 the frame's sun draws read the filtered AO (%d, %d), one with another AO its own (%d)", ours, again, other);
  Check(held == before + 1, "2 the compared view is held for the frame: %lu references after the sun draw, %lu before (bar one more)", held, before);
  filter::Update(&swapchain, {.temporal = true});
  const size_t kept = game_objects.Changed();
  Check(kept == 0, "2 the next present lets it go: %zu of the game's objects another reference count (bar 0)", kept);
}

// An AO draw as the game makes it: its full-screen triangle and shader over a wall 10 m away whose right half is 9.5 m away
// (the depth 1 / z), its constants, jitter and samplers. Every draw here needs it: without a vertex shader a draw is
// undefined (WARP drops it, an RTX 5090 hung).
struct AoScene {
  Texture depth;
  // The directions as they are (1, 0), no offset along them.
  Texture jitter = Make(64, 64, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> pass_settings;
  ComPtr<ID3D11VertexShader> triangle;
  ComPtr<ID3D11PixelShader> hbao;
  ComPtr<ID3D11SamplerState> sampler;

  AoScene() {
    std::vector<float> depths(size_t{WIDTH} * HEIGHT, 1.f / 10.f);
    for (size_t index = 0; index < depths.size(); ++index) {
      if (index % WIDTH >= WIDTH / 2) {
        depths[index] = 1.f / 9.5f;
      }
    }
    depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, 1, depths.data());
    constexpr float AHEAD[4] = {1.f, 0.5f, 0.5f, 0.f};
    context->ClearRenderTargetView(jitter.rtv.Get(), AHEAD);
    constexpr auto W = static_cast<float>(WIDTH), H = static_cast<float>(HEIGHT);
    std::array<std::array<float, 4>, 36> camera_values = {};  // camera_VS_PS
    camera_values[19] = {0.f, 0.f, 0.f, 1.f};                 // inv_projection: view z = 1 / depth
    camera_values[20] = {0.f, 0.f, 1.f, 0.f};
    camera_values[27] = camera_values[29] = {W, H, 1.f / W, 1.f / H};
    camera = MakeConstants(std::span(camera_values[0].data(), 4 * camera_values.size()));
    // ssao_resolve_PS: 5 steps, 4 directions, 2 m, an angle bias of 10 degrees; attenuation and contrast 1; 0.8 radians high.
    const std::array<std::array<float, 4>, 3> settings = {{{5.f, 4.f, 2.f, 10.f}, {1.f, 1.f, W, H}, {0.8f, 1.f, 0.f, 64.f}}};
    pass_settings = MakeConstants(std::span(settings[0].data(), 4 * settings.size()));
    constexpr const char* TRIANGLE = "void main(uint i : SV_VertexID, out float4 p : SV_Position, out float2 a : TEXCOORD0, out float2 b : TEXCOORD1)"
                                     "{ a = b = float2((i << 1) & 2, i & 2); p = float4(a * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> code;
    Require(D3DCompile(TRIANGLE, std::strlen(TRIANGLE), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr), "vertex shader");
    Require(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &triangle), "vertex shader");
    Require(device->CreatePixelShader(__0xBD389EF1.data(), __0xBD389EF1.size(), nullptr, &hbao), "ssao00");
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP};
    Require(device->CreateSamplerState(&sampler_desc, &sampler), "sampler");
  }

  // All of it but the target and the settings at b13.
  void Bind() const {
    context->ClearState();
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(triangle.Get(), nullptr, 0);
    context->PSSetShader(hbao.Get(), nullptr, 0);
    const std::array<ID3D11ShaderResourceView*, 2> views = {depth.srv.Get(), jitter.srv.Get()};
    context->PSSetShaderResources(0, 2, views.data());
    const std::array<ID3D11SamplerState*, 2> samplers = {sampler.Get(), sampler.Get()};
    context->PSSetSamplers(0, 2, samplers.data());
    const std::array<ID3D11Buffer*, 2> buffers = {camera.Get(), pass_settings.Get()};
    context->PSSetConstantBuffers(0, 2, buffers.data());
  }
};

// The AO draw's scene: the game's target, shader, settings buffer, depth and camera. Nothing is drawn: the pass's own
// targets stay off.
void TestAmbientOcclusion(mock::CommandList* cmd_list) {
  context->ClearState();
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Buffer> camera = MakeConstants(512);
  const ComPtr<ID3D11Buffer> game_settings = MakeConstants(64);
  ComPtr<ID3D11PixelShader> game_shader;
  Require(device->CreatePixelShader(__0xBD389EF1.data(), __0xBD389EF1.size(), nullptr, &game_shader), "the replaced HBAO");
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->PSSetShader(game_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, depth.srv.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, game_settings.GetAddressOf());

  // Settings that end where the next page cannot be read.
  constexpr UINT PAGE = 4096;
  constexpr UINT SETTINGS_SIZE = 20;
  auto* pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, 2 * PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  DWORD before = 0;
  Require((pages != nullptr && VirtualProtect(pages + PAGE, PAGE, PAGE_NOACCESS, &before) != FALSE) ? S_OK : E_OUTOFMEMORY, "pages");
  uint8_t* settings = pages + PAGE - SETTINGS_SIZE;
  for (UINT byte = 0; byte < SETTINGS_SIZE; ++byte) settings[byte] = static_cast<uint8_t>(byte + 1);
  auto& runtime = ao::internal::runtime;
  runtime.settings = settings;
  runtime.settings_size = SETTINGS_SIZE;
  ao::Update(true, false, 1.f, false);

  const auto run = [&](const ao::AmbientOcclusionDraw& draw) {
    action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &draw};
    const auto result = ao::OnAmbientOcclusionDraw.template operator()<ao::AmbientOcclusionDraw>(command);
    ComPtr<ID3D11PixelShader> shader;
    context->PSGetShader(&shader, nullptr, nullptr);
    ComPtr<ID3D11Buffer> buffer;
    context->PSGetConstantBuffers(13, 1, &buffer);
    const std::vector<uint8_t> bytes = ReadBuffer(buffer.Get());
    if (result.post_callback != nullptr) {
      result.post_callback(command, result.post_data);
    }
    return std::pair{shader != game_shader, bytes};
  };
  const auto back = [&] {
    ComPtr<ID3D11PixelShader> shader;
    context->PSGetShader(&shader, nullptr, nullptr);
    ComPtr<ID3D11Buffer> buffer;
    context->PSGetConstantBuffers(13, 1, &buffer);
    return shader == game_shader && buffer == game_settings && BoundTargets()[0] == target.rtv;
  };

  const ao::AmbientOcclusionDraw right = {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask};
  const auto [own, bytes] = run(right);
  size_t wrong = 0;
  for (size_t byte = 0; byte < bytes.size(); ++byte) wrong += bytes[byte] != (byte < SETTINGS_SIZE ? byte + 1 : 0);
  Check(own && bytes.size() == 32 && wrong == 0, "3 20 bytes of settings before an unreadable page: b13 has %zu bytes, %zu wrong (bar 32, 0)", bytes.size(), wrong);
  Check(back(), "3 the game's shader, b13 and target after the draw");

  // A shader no device takes.
  const std::vector<uint8_t> garbage(64, 0xAB);
  const ao::AmbientOcclusionDraw broken = {.shader_hash = 0xBD389EF1, .bitmask = garbage};
  log_lines.clear();
  bool drew = false;
  for (int draw = 0; draw < 3; ++draw) drew = run(broken).first || drew;
  size_t kept = 0;
  for (const auto& shader : runtime.objects.shaders) kept += shader.bytecode == garbage.data() || !shader.shader;
  const bool named = log_lines.size() == 1 && log_lines[0].find("ao_bitmask (0x8") != std::string::npos;
  Check(!drew && back() && kept == 0 && named, "4 a refused shader: drawn %d, %zu entries kept, %zu lines in 3 draws (bar 0, 0, 1): %s", drew, kept, log_lines.size(), log_lines.empty() ? "" : log_lines[0].c_str());
  Check(run(right).first, "4 the right bytes are drawn after it");

  // Leaving early: a second target, a multisampled one.
  const Texture second = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  const Texture multisampled = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 4);
  const Counts game_objects({target.rtv.Get(), second.rtv.Get(), multisampled.rtv.Get(), depth.srv.Get(), camera.Get(), game_settings.Get(), game_shader.Get()});
  const std::array<ID3D11RenderTargetView*, 2> two = {target.rtv.Get(), second.rtv.Get()};
  context->OMSetRenderTargets(2, two.data(), nullptr);
  const bool drew_two = run(right).first;
  context->OMSetRenderTargets(1, multisampled.rtv.GetAddressOf(), nullptr);
  const bool drew_multisampled = run(right).first;
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  const size_t early = game_objects.Changed();
  Check(!drew_two && !drew_multisampled && early == 0, "3 leaving early with two targets (drawn %d) and a multisampled one (%d): %zu of the game's objects another reference count (bar 0)", drew_two, drew_multisampled, early);
  runtime.settings = nullptr;
  VirtualFree(pages, 0, MEM_RELEASE);
}

// The history's constants the pass bound at b11 for the game's draw (read before its post callback); none: the game's AO.
std::optional<ao::internal::HistoryConstants> BoundHistory() {
  ComPtr<ID3D11Buffer> buffer;
  context->PSGetConstantBuffers(ao::internal::HISTORY_MOTION_SLOT, 1, &buffer);
  if (!buffer) return std::nullopt;
  ao::internal::HistoryConstants constants = {};
  const std::vector<uint8_t> bytes = ReadBuffer(buffer.Get());
  std::memcpy(&constants, bytes.data(), std::min(bytes.size(), sizeof(constants)));
  return constants;
}

void TestHistory(mock::CommandList* cmd_list) {
  using Kind = ao::internal::HistoryKind;
  const AoScene scene;
  scene.Bind();
  // A small target: the kinds, not the picture.
  constexpr UINT SMALL_WIDTH = 640, SMALL_HEIGHT = 360;
  const Texture target = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  ShaderInjectData settings = {};
  settings.ssao_mode = settings.ssao_strength = settings.ssao_scale = settings.ssao_temporal = 1.f;
  settings.ssao_radius = 2.f;
  settings.units_per_metre = 1.f;
  settings.ssao_thickness = 0.1f;
  auto& runtime = ao::internal::runtime;
  runtime.objects = {};
  runtime.settings = &settings;
  runtime.settings_size = sizeof(settings);
  const ao::AmbientOcclusionDraw smoothed = {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask, .upsample = __ao_upsample, .resolve = __ao_resolve,
                                             .denoise = __ao_denoise, .frame_offset = offsetof(ShaderInjectData, ssao_frame)};
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& aa = twattila::anti_aliasing::internal::runtime;
  twattila::anti_aliasing::internal::camera_watched = true;
  aa.camera = FarCamera(0.f, {});  // cameras with an inverse (anti_aliasing.hpp HistoryCamerasNow)
  aa.previous_camera = FarCamera(-0.17f, {});

  struct Present {
    bool temporal = true;
    float scale = 1.f;
    bool reconstructing = false;
    bool known = true;   // anti_aliasing.hpp has this frame's camera (HistoryMotion's cameras)
    bool jitter = false;
    bool cut = false;
    bool drawn = true;   // the game draws its AO this frame
    std::array<UINT, 2> render = {0u, 0u};
    bool other_view = false;   // a second draw after the main view's, from another view
    bool other_first = false;  // a draw from another view before the main view's
    bool stale_upload = false;  // the AO draw's b0 an upload of the camera from the frame before (known: this frame's)
    float corner = 0.f;        // the view's TopLeftX
    float corner_y = 0.f;      // and TopLeftY
  };
  // One present and its AO draw(s): the kind bound at the last draw (none: the game's AO; NONE where nothing was drawn) and
  // what b11 held then.
  std::optional<ao::internal::HistoryConstants> last_bound;
  const auto present = [&](const Present& wanted) -> std::optional<Kind> {
    bridge.reconstructing = wanted.reconstructing;
    settings.ssao_scale = wanted.scale;
    settings.ssao_temporal = wanted.temporal ? 1.f : 0.f;
    settings.ssao_frame = ao::Update(true, wanted.temporal, wanted.scale, false);
    ++aa.frame;
    aa.camera_frame = wanted.known ? aa.frame : 0;
    // The AO draw's b0 (the scene's camera) one of the noted camera's uploads (anti_aliasing.hpp HistoryCamerasNow's `bound`).
    aa.uploads.clear();
    if (wanted.known) {
      aa.uploads.push_back({.buffer = scene.camera.Get(), .held = scene.camera, .frame = aa.frame - (wanted.stale_upload ? 1 : 0), .camera = aa.camera});
    }
    aa.jitter = wanted.jitter ? std::array<float, 2>{0.25f, -0.25f} : std::array<float, 2>{};
    twattila::camera_cut::frame_cut = wanted.cut;
    twattila::frame_history::render_width = wanted.render[0];
    twattila::frame_history::render_height = wanted.render[1];
    twattila::frame_history::tonemapped = false;
    std::optional<Kind> kind = Kind::NONE;
    std::vector<bool> draws;  // in order, each true for another view's
    if (wanted.drawn) {
      if (wanted.other_first) draws.push_back(true);
      draws.push_back(false);
      if (wanted.other_view) draws.push_back(true);
    }
    for (const bool other : draws) {
      twattila::frame_history::tonemapped = other;
      context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
      // The 3D view's size below 100 % (MainViewport: the main view's viewport is it).
      const float width = (wanted.render[0] != 0) ? static_cast<float>(wanted.render[0]) : static_cast<float>(SMALL_WIDTH);
      const float height = (wanted.render[1] != 0) ? static_cast<float>(wanted.render[1]) : static_cast<float>(SMALL_HEIGHT);
      const D3D11_VIEWPORT viewport = {.TopLeftX = wanted.corner, .TopLeftY = wanted.corner_y, .Width = width - wanted.corner, .Height = height - wanted.corner_y,
                                       .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &smoothed};
      const auto result = ao::OnAmbientOcclusionDraw.template operator()<ao::AmbientOcclusionDraw>(command);
      const auto bound = BoundHistory();
      last_bound = bound;
      kind = bound ? std::optional<Kind>(bound->history) : std::nullopt;
      context->Draw(3, 0);
      if (result.post_callback != nullptr) {
        result.post_callback(command, result.post_data);
      }
    }
    twattila::frame_history::tonemapped = false;
    return kind;
  };

  // Each step: what the present is, the kind wanted, its name.
  struct Step {
    Present present;
    std::optional<Kind> kind;
    const char* name;
  };
  const std::vector<Step> steps = {
      {{}, Kind::NONE, "first frame"},
      {{}, Kind::KNOWN, "the next, cameras known"},
      {{.jitter = true}, Kind::KNOWN, "cameras known, jitter"},
      {{.drawn = false}, Kind::NONE, "(no AO draw)"},
      {{}, Kind::NONE, "after a gap"},
      {{}, Kind::KNOWN, "then"},
      {{.temporal = false}, Kind::NONE, "Temporal Smoothing off"},
      {{}, Kind::NONE, "on again"},
      {{}, Kind::KNOWN, "then"},
      {{.reconstructing = true}, Kind::NONE, "RR at Full: white, straight (b11 for the view's size alone)"},
      {{}, Kind::NONE, "RR off again"},
      {{}, Kind::KNOWN, "then"},
      {{.scale = 4.f / 3.f, .reconstructing = true}, Kind::NONE, "3/4 under RR: another scale"},
      {{.scale = 4.f / 3.f, .reconstructing = true}, Kind::KNOWN, "3/4 under RR keeps its history"},
      {{.scale = 4.f / 3.f, .render = {600u, 300u}}, Kind::NONE, "another render size"},
      {{.scale = 4.f / 3.f, .render = {600u, 300u}}, Kind::KNOWN, "then"},
      {{.cut = true}, Kind::NONE, "a camera cut (and Full again)"},
      {{}, Kind::KNOWN, "then"},
      {{.other_view = true}, Kind::NONE, "another view's draw after the main one's"},
      {{}, Kind::KNOWN, "the main view after it"},
      {{.other_first = true}, Kind::KNOWN, "another view's draw before the main one's: the main view's history"},
      {{}, Kind::KNOWN, "the main view after it"},
      {{.known = false}, Kind::GAME, "no cameras, no jitter: b0 and b10"},
      {{.known = false}, Kind::GAME, "then"},
      {{.known = false, .jitter = true}, Kind::NONE, "no cameras under jitter"},
      {{}, Kind::NONE, "cameras known again: the last frame's were not"},
      {{}, Kind::KNOWN, "then"},
      {{.stale_upload = true}, Kind::GAME, "b0 an upload of the camera from the frame before: b0 and b10"},
      {{}, Kind::NONE, "b0 this frame's upload again: the last frame's cameras were not known"},
      {{}, Kind::KNOWN, "then"},
      {{.corner = 16.f}, std::nullopt, "a view 16 pixels in: the game's AO"},
      {{.corner_y = 16.f}, std::nullopt, "a view 16 pixels down: the game's AO"},
  };
  const auto name_of = [](const std::optional<Kind>& kind) { return !kind ? "the game's" : (*kind == Kind::NONE) ? "NONE" : (*kind == Kind::KNOWN) ? "KNOWN" : "GAME"; };
  size_t wrong = 0;
  for (size_t index = 0; index < steps.size(); ++index) {
    const Step& step = steps[index];
    const auto kind = present(step.present);
    if (step.present.drawn && kind != step.kind) {
      ++wrong;
      std::printf("     7 present %zu, %s: %s, wanted %s\n", index + 1, step.name, name_of(kind), name_of(step.kind));
    }
  }
  D3D11_TEXTURE2D_DESC history = {};
  if (runtime.objects.history[0].texture) runtime.objects.history[0].texture->GetDesc(&history);
  Check(wrong == 0 && history.Format == DXGI_FORMAT_R16G16_FLOAT, "7 the history's kind over %zu presents: %zu wrong (bar 0); the histories R16G16_FLOAT: %s", steps.size(), wrong,
        history.Format == DXGI_FORMAT_R16G16_FLOAT ? "yes" : "NO");

  // V16: two cameras 1 km from the map's origin, 0.17 m apart, uploaded through JitterCamera under a jitter and noted as
  // the main view's; then two presents.
  const ComPtr<ID3D11Buffer> uploads = MakeConstants(static_cast<UINT>(twattila::anti_aliasing::internal::CAMERA_BYTES));
  aa.display_width = 1920;
  aa.display_height = 1080;
  aa.jitter = {0.3f, -0.2f};
  size_t uploaded_wrong = 0;
  for (const float moved : {-0.17f, 0.f}) {
    const auto seen = FarCamera(moved, {});
    std::array<float, twattila::anti_aliasing::internal::CAMERA_BYTES / 4> registers = {};
    std::copy(seen.position.begin(), seen.position.end(), registers.begin());
    // A perspective projection (its last column 0, 0, 1, 0), the display's size.
    registers[(5 * 4) + 0] = 0.9f;
    registers[(6 * 4) + 1] = 1.6f;
    registers[(7 * 4) + 2] = 1.0001f;
    registers[(7 * 4) + 3] = -0.1f;
    registers[(8 * 4) + 2] = 1.f;
    std::copy(seen.view_projection.begin(), seen.view_projection.end(), registers.begin() + (9 * 4));
    registers[27 * 4] = registers[29 * 4] = 1920.f;
    registers[(27 * 4) + 1] = registers[(29 * 4) + 1] = 1080.f;
    std::array<std::byte, twattila::anti_aliasing::internal::CAMERA_BYTES> data;
    std::memcpy(data.data(), registers.data(), data.size());
    ++aa.frame;
    twattila::anti_aliasing::internal::JitterCamera(uploads.Get(), data.data());
    twattila::anti_aliasing::NoteMainCamera(uploads.Get());
    std::array<float, 16> rows;
    std::memcpy(rows.data(), data.data() + (9 * 16), sizeof(rows));
    uploaded_wrong += aa.camera_frame != aa.frame || aa.camera.jitter_clip[0] == 0.f || rows != UploadedRows(aa.camera) || rows == aa.camera.view_projection;
  }
  present({.jitter = true});
  present({.jitter = true});
  std::array<float, 3> eye_step;
  for (size_t axis = 0; axis < 3; ++axis) eye_step[axis] = static_cast<float>(double{aa.previous_camera.position[axis]} - double{aa.camera.position[axis]});
  const bool from_eye = last_bound && last_bound->history == Kind::KNOWN
                        && last_bound->view_projection == Stored(twattila::frame_history::RowsFromEye(aa.camera.view_projection, aa.camera.position))
                        && last_bound->previous_view_projection == Stored(twattila::frame_history::RowsFromEye(aa.previous_camera.view_projection, aa.camera.position))
                        && last_bound->inverse_view_projection == InverseFromEye(aa.camera) && last_bound->previous_camera == eye_step
                        && last_bound->view_projection != aa.camera.view_projection && eye_step[0] != 0.f;
  Check(uploaded_wrong == 0 && from_eye,
        "7 V16 two cameras 1 km from the origin through JitterCamera: %zu uploads not the noted camera's rows with its jitter added in float32 (bar 0); b11 holds the rows from this "
        "frame's eye (RowsFromEye's, the inverse of the uploaded rows, the last eye from this one): %s",
        uploaded_wrong, from_eye ? "yes" : "NO");
  // An eye that is not a number: the game's matrices (without jitter: b0 and b10).
  aa.camera.position[0] = std::numeric_limits<float>::quiet_NaN();
  const auto not_a_number = present({});
  Check(not_a_number == Kind::GAME, "7 V16 an eye that is not a number: %s (bar GAME)", name_of(not_a_number));
  aa.uploads.clear();
  aa.display_width = 0;
  aa.display_height = 0;
  ao::internal::runtime.objects = {};
  bridge.reconstructing = false;
  twattila::camera_cut::frame_cut = false;
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  twattila::anti_aliasing::internal::camera_watched = false;
  aa.jitter = {};
  runtime.settings = nullptr;
}

// 8. The AO pass's own textures and what it reads of the depth, below 100 %.
void TestTargets(mock::CommandList* cmd_list) {
  using Size = std::array<UINT, 2>;
  constexpr Size SCREEN = {WIDTH, HEIGHT}, RENDER = {2224, 1251}, LOWER = {2224, 1240};
  const AoScene scene;
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  ShaderInjectData settings = {};
  settings.ssao_mode = settings.ssao_strength = 1.f;
  settings.ssao_radius = 2.f;
  settings.units_per_metre = 1.f;
  settings.ssao_thickness = 0.1f;
  auto& runtime = ao::internal::runtime;
  auto& objects = runtime.objects;
  objects = {};
  runtime.settings = &settings;
  runtime.settings_size = sizeof(settings);
  auto& bridge = twattila::dlaa_bridge::bridge;
  const ao::AmbientOcclusionDraw smoothed = {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask, .upsample = __ao_upsample, .resolve = __ao_resolve,
                                             .denoise = __ao_denoise, .frame_offset = offsetof(ShaderInjectData, ssao_frame)};
  const auto present = [&](bool temporal, float scale, bool denoise, bool reconstructing, const Size& render) {
    bridge.reconstructing = reconstructing;
    settings.ssao_scale = scale;
    settings.ssao_temporal = temporal ? 1.f : 0.f;
    settings.ssao_denoise = denoise ? 1.f : 0.f;
    settings.ssao_frame = ao::Update(true, temporal, scale, denoise);
    twattila::frame_history::render_width = render[0];
    twattila::frame_history::render_height = render[1];
  };
  // One AO draw of a view of `view` pixels (`other`: not the main one's).
  const auto draw = [&](const Size& view, bool other, const Texture& into, ID3D11ShaderResourceView* depth = nullptr) {
    scene.Bind();
    std::vector<float> camera(36 * 4);
    const std::vector<uint8_t> bytes = ReadBuffer(scene.camera.Get());
    std::memcpy(camera.data(), bytes.data(), std::min(bytes.size(), camera.size() * 4));
    const std::array<float, 4> viewport_size = {static_cast<float>(view[0]), static_cast<float>(view[1]), 1.f / static_cast<float>(view[0]), 1.f / static_cast<float>(view[1])};
    std::ranges::copy(viewport_size, camera.begin() + (29 * 4));
    const ComPtr<ID3D11Buffer> constants = MakeConstants(camera);
    context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
    if (depth != nullptr) {
      context->PSSetShaderResources(0, 1, &depth);
    }
    const D3D11_VIEWPORT viewport = {.Width = viewport_size[0], .Height = viewport_size[1], .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, into.rtv.GetAddressOf(), nullptr);
    twattila::frame_history::tonemapped = other;
    action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &smoothed};
    const auto result = ao::OnAmbientOcclusionDraw.template operator()<ao::AmbientOcclusionDraw>(command);
    context->Draw(3, 0);
    if (result.post_callback != nullptr) {
      result.post_callback(command, result.post_data);
    }
    twattila::frame_history::tonemapped = false;
  };
  const auto all = [&] { return std::array<const twattila::frame_history::Target*, 4>{&objects.raw, &objects.history[0], &objects.history[1], &objects.denoised}; };
  // How many of the four textures have another size than `wanted`, or are not there.
  const auto other_size = [&](const Size& wanted) {
    return std::ranges::count_if(all(), [&](const twattila::frame_history::Target* made) {
      D3D11_TEXTURE2D_DESC desc = {};
      if (made->texture) made->texture->GetDesc(&desc);
      return Size{desc.Width, desc.Height} != wanted;
    });
  };
  const auto textures = [&] {
    std::array<ID3D11Texture2D*, 4> made = {};
    std::ranges::transform(all(), made.begin(), [](const twattila::frame_history::Target* one) { return one->texture.Get(); });
    return made;
  };
  const auto there = [&] { return std::ranges::count_if(all(), [](const twattila::frame_history::Target* made) { return made->texture || made->rtv || made->srv; }); };

  log_lines.clear();
  present(true, 1.f, true, false, RENDER);
  draw(RENDER, false, target);
  const auto wrong_full = other_size(RENDER);
  present(true, 4.f / 3.f, true, false, RENDER);
  draw(RENDER, false, target);
  const auto wrong_scaled = other_size({1668, 939});
  Check(wrong_full == 0 && wrong_scaled == 0, "8 the AO's textures at 58 %%: %d of 4 not 2224 x 1251, at 4/3 %d not 1668 x 939 (bar 0, 0)", static_cast<int>(wrong_full),
        static_cast<int>(wrong_scaled));

  present(true, 1.f, true, false, RENDER);
  draw(RENDER, false, target);
  draw(SCREEN, true, target);
  const auto wrong_other = other_size(SCREEN);
  const auto kept = textures();
  size_t made_again = 0;
  for (int frame = 0; frame < 2; ++frame) {
    present(true, 1.f, true, false, RENDER);
    draw(RENDER, false, target);
    made_again += textures() != kept;
    draw(SCREEN, true, target);
    made_again += textures() != kept;
  }
  present(true, 1.f, true, false, LOWER);
  draw(LOWER, false, target);
  const auto wrong_lower = other_size(LOWER);
  Check(wrong_other == 0 && made_again == 0 && wrong_lower == 0,
        "8 another view of 3840 x 2160: %d of 4 not that size; made again at %zu of the next 4 draws; at the next 3D size %d not 2224 x 1240 (bar 0 each)",
        static_cast<int>(wrong_other), made_again, static_cast<int>(wrong_lower));

  present(false, 1.f, true, false, LOWER);
  const bool histories_gone = !objects.history[0].texture && !objects.history[1].texture && objects.raw.texture && objects.denoised.texture;
  present(true, 1.f, true, false, LOWER);
  draw(LOWER, false, target);
  const auto before = there();
  present(true, 1.f, true, true, LOWER);
  const auto after = there();
  draw(LOWER, false, target);
  const auto refused = static_cast<int>(std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("could not make") != std::string::npos; }));
  Check(histories_gone && before == 4 && after == 0 && there() == 0 && refused == 0,
        "8 Temporal Smoothing off: the histories alone go: %s; Ray Reconstruction at Full: %d textures before, %d after its Update, %d after its draw (bar 4, 0, 0); %d refusals said (0)",
        histories_gone ? "yes" : "NO", static_cast<int>(before), static_cast<int>(after), static_cast<int>(there()), refused);

  // Boxes of 48 x 48 pixels, 9 to 11 m away, in the view; past it one wall, then a nearer one. Without and with Exact Depth Samples,
  // which only the samples nearer than 16 pixels read: at 8 steps a side the first lies about 37 away.
  settings.ssao_quality = 2.f;
  std::vector<float> without_exact;
  for (const float exact : {0.f, 1.f}) {
    settings.ssao_exact_depth = exact;
    present(false, 1.f, false, false, RENDER);
    std::array<std::vector<float>, 2> pictures;
    for (size_t picture = 0; picture < pictures.size(); ++picture) {
      std::vector<float> depths(size_t{WIDTH} * HEIGHT, (picture == 0) ? 1.f / 10.f : 1.f / 9.2f);
      for (size_t index = 0; index < depths.size(); ++index) {
        const size_t x = index % WIDTH, y = index / WIDTH;
        if (x < RENDER[0] && y < RENDER[1]) {
          depths[index] = 1.f / (9.f + 0.25f * static_cast<float>(((x / 48) * 5 + (y / 48) * 3) % 9));
        }
      }
      const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, 1, depths.data());
      const Texture into = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET);
      draw(RENDER, false, into, depth.srv.Get());
      pictures[picture] = ReadTexels<float>(into.texture.Get());
    }
    size_t apart = 0, dark = 0;
    for (UINT y = 0; y < RENDER[1]; ++y) {
      for (UINT x = 0; x < RENDER[0]; ++x) {
        const size_t index = size_t{y} * WIDTH + x;
        apart += std::memcmp(&pictures[0][index], &pictures[1][index], 4) != 0;
        dark += pictures[0][index] < 0.95f;
      }
    }
    Check(apart == 0 && dark > size_t{RENDER[0]} * RENDER[1] / 10,
          "8 two depths that differ past the view alone, Exact Depth Samples %s: the AO of %zu of its %u pixels differs (bar 0), %zu are below 0.95 (bar a tenth)",
          (exact != 0.f) ? "on" : "off", apart, RENDER[0] * RENDER[1], dark);
    if (exact == 0.f) {
      without_exact = std::move(pictures[0]);
    } else {
      size_t changed = 0;
      for (size_t index = 0; index < without_exact.size(); ++index) {
        changed += std::memcmp(&pictures[0][index], &without_exact[index], 4) != 0;
      }
      Check(changed > 0, "CONTROL 8 Exact Depth Samples change the AO of %zu pixels (above 0)", changed);
    }
  }
  bridge.reconstructing = false;
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  objects = {};
  runtime.settings = nullptr;
}

// 9. A level's texel across the picture's edge: AoSamplePosition over hand-made levels, then BitmaskVisibility over depth_levels.hpp's.
void TestLevelEdge() {
  const std::filesystem::path games = std::filesystem::path(__FILE__).parent_path() / ".." / ".." / "src" / "games";
  const auto text = [](const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  };
  const auto replace = [](std::string* source, std::string_view from, std::string_view to) {
    const size_t place = source->find(from);
    const bool once = place != std::string::npos && source->find(from, place + 1) == std::string::npos;
    Check(once, "9 `%.*s` stands in the shader once", static_cast<int>(from.size()), from.data());
    if (once) source->replace(place, from.size(), to);
  };
  const std::filesystem::path header = games / "twwarhammer2" / "bitmask_ao.hlsli";
  std::string shipped = text(header);
  replace(&shipped, "#include \"../twattila/depth_levels.hlsli\"", text(games / "twattila" / "depth_levels.hlsli"));
  constexpr const char* BEFORE = R"(
struct Settings { float ssao_thickness, units_per_metre, ssao_quality, ssao_directions, ssao_auto_thickness, ssao_exact_depth; };
static const Settings SI = {0.1f, 1.f, 1.f, 1.f, 0.f, 0.f};
Texture2D<float> t_depth : register(t0);
RWTexture2D<float> t_rw_values : register(u0);
float AoDepth(float2 uv) { return t_depth.Load(int3(min(uint2(saturate(uv) * PICTURE), PICTURE - 1u), 0)); }
#ifdef PLACES_ONLY
float3 AoViewPosition(float2 uv, float depth) { return float3(uv * PICTURE, depth); }
#else
float3 AoViewPosition(float2 uv, float depth) { return float3((uv * 2.f - 1.f) * depth, depth); }
#endif
#line 1
)";
  constexpr const char* AFTER = R"(
#ifdef PLACES_ONLY
[numthreads(3, 1, 1)]
void main(uint place : SV_DispatchThreadID) {
  static const float2 PLACES[3] = {float2(4.5f, 4.5f), float2(4.5f, 1.5f), float2(2.5f, 2.5f)};
  const float3 position = AoSamplePosition(PLACES[place] / PICTURE, 1.f / PICTURE, DepthLevelsBound(PICTURE), 1u);
  for (uint part = 0; part < 3; ++part) t_rw_values[uint2(place, part)] = position[part];
}
#else
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= PICTURE)) return;
  t_rw_values[pixel] = BitmaskVisibility((pixel + 0.5f) / PICTURE, pixel, 1.f / PICTURE, 1.f / PICTURE, 8.f);
}
#endif
)";
  // The shader's values (size x size) over `depth` and `levels`.
  const auto run = [&](const std::string& source, bool places_only, UINT picture, const Texture& depth, ID3D11ShaderResourceView* levels, UINT size) {
    const std::string whole = (places_only ? "#define PLACES_ONLY\n" : "") + ("#define PICTURE " + std::to_string(picture) + "u\n") + BEFORE + source + AFTER;
    ComPtr<ID3DBlob> code, errors;
    const HRESULT compiled = D3DCompile(whole.data(), whole.size(), header.string().c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", 0, 0, &code, &errors);
    if (FAILED(compiled) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    Require(compiled, "bitmask_ao.hlsli's row");
    ComPtr<ID3D11ComputeShader> shader;
    Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "bitmask_ao.hlsli's row");
    const Texture values = Make(size, size, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    context->ClearState();
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, depth.srv.GetAddressOf());
    context->CSSetShaderResources(twattila::depth_levels::SLOT, 1, &levels);
    context->CSSetUnorderedAccessViews(0, 1, values.uav.GetAddressOf(), nullptr);
    context->Dispatch((size + 7) / 8, (size + 7) / 8, 1);
    context->ClearState();
    return ReadTexels<float>(values.texture.Get());
  };
  // The planted faults: the picture's size rounded up to whole texels (RTXPT's half size); the whole depth's size handed over.
  std::string up = shipped, wiring = shipped;
  replace(&up, "max(levels.picture >> level, 1u)", "((levels.picture + (1u << level) - 1u) >> level)");
  replace(&wiring, "DepthLevelsBound(uint2(round(1.f / depth_texel)))", "DepthLevelsBound(512u)");

  // The picture's depths in its 5 x 5 texels, 0.75 past it (stale); the level's texels: (2, 2) and (2, 0) kept one past it, (1, 1) and
  // (1, 0) one inside.
  constexpr float STALE = 0.75f;
  std::array<float, 64> depths = {};
  for (size_t index = 0; index < depths.size(); ++index) depths[index] = (index % 8 < 5 && index / 8 < 5) ? static_cast<float>(index + 1) / 128.f : STALE;
  const Texture depth = Make(8, 8, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, 1, depths.data());
  std::array<std::array<uint32_t, 2>, 16> level = {};
  level[(2 * 4) + 2] = {std::bit_cast<uint32_t>(STALE), 5u | (5u << 16)};
  level[(0 * 4) + 2] = {std::bit_cast<uint32_t>(STALE), 5u | (1u << 16)};
  level[(1 * 4) + 1] = {std::bit_cast<uint32_t>(depths[(2 * 8) + 3]), 3u | (2u << 16)};
  level[(0 * 4) + 1] = {std::bit_cast<uint32_t>(depths[(1 * 8) + 2]), 2u | (1u << 16)};
  const Texture levels = Make(4, 4, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_SHADER_RESOURCE);
  context->UpdateSubresource(levels.texture.Get(), 0, nullptr, level.data(), 4 * sizeof(level[0]), 0);
  const std::array<std::array<float, 3>, 3> wanted = {{{3.5f, 2.5f, depths[(2 * 8) + 3]}, {2.5f, 1.5f, depths[(1 * 8) + 2]}, {3.5f, 2.5f, depths[(2 * 8) + 3]}}};
  for (const bool planted : {false, true}) {
    const std::vector<float> read = run((planted ? up : shipped), true, 5, depth, levels.srv.Get(), 3);
    std::array<bool, 3> right = {};
    for (size_t sample = 0; sample < right.size(); ++sample) {
      right[sample] = std::ranges::all_of(std::array{0, 1, 2}, [&](int part) { return std::abs(read[(part * 3) + sample] - wanted[sample][part]) <= 1e-4f; });
    }
    Check(right == std::array{!planted, !planted, true}, "9 %s: the corner's sample %s, the right edge's %s, one inside %s", planted ? "CONTROL, rounded up" : "a level's texel across the picture's edge",
          right[0] ? "right" : "wrong", right[1] ? "right" : "wrong", right[2] ? "right" : "wrong");
  }

  // Boxes of 16 x 16 pixels, 9 to 11 m away, in the picture; past it one wall, then a nearer one.
  constexpr UINT WHOLE = 512, PICTURE = 333;
  const auto apart = [&](const std::string& source, size_t* dark) {
    std::array<std::vector<float>, 2> pictures;
    for (size_t picture = 0; picture < pictures.size(); ++picture) {
      std::vector<float> boxes(size_t{WHOLE} * WHOLE, (picture == 0) ? 10.f : 9.2f);
      for (size_t index = 0; index < boxes.size(); ++index) {
        const size_t x = index % WHOLE, y = index / WHOLE;
        if (x < PICTURE && y < PICTURE) boxes[index] = 9.f + (0.25f * static_cast<float>(((x / 16) * 5 + (y / 16) * 3) % 9));
      }
      const Texture box_depth = Make(WHOLE, WHOLE, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, 1, boxes.data());
      constexpr float SHARE = static_cast<float>(PICTURE) / static_cast<float>(WHOLE);
      const auto built = twattila::depth_levels::Build(context.Get(), box_depth.srv.Get(), {SHARE, SHARE});
      Check(built != nullptr, "9 the levels are built");
      pictures[picture] = run(source, false, PICTURE, box_depth, built.Get(), PICTURE);
    }
    *dark = static_cast<size_t>(std::ranges::count_if(pictures[0], [](float value) { return value < 0.95f; }));
    size_t others = 0;
    for (size_t index = 0; index < pictures[0].size(); ++index) others += std::memcmp(&pictures[0][index], &pictures[1][index], 4) != 0;
    return others;
  };
  size_t dark = 0, unused = 0;
  const size_t shipped_apart = apart(shipped, &dark);
  Check(shipped_apart == 0 && dark > size_t{PICTURE} * PICTURE / 10, "9 two depths that differ past the picture alone: %zu of its %u pixels differ (bar 0), %zu are below 0.95 (bar a tenth)",
        shipped_apart, PICTURE * PICTURE, dark);
  const size_t up_apart = apart(up, &unused), wiring_apart = apart(wiring, &unused);
  Check(up_apart > 0 && wiring_apart > 0, "CONTROL 9 rounded up %zu pixels differ, the whole depth's size handed over %zu (each above 0)", up_apart, wiring_apart);
}

// B4's table: the rows Update gets, what 3.1 says, and what the raw shader's own test does with the same settings.
void TestUpdateTable() {
  const AoScene scene;
  ComPtr<ID3D11PixelShader> raw;
  Require(device->CreatePixelShader(__ao_bitmask.data(), __ao_bitmask.size(), nullptr, &raw), "ao_bitmask");
  constexpr UINT SIDE = 64;
  const Texture target = Make(SIDE, SIDE, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_RENDER_TARGET);
  auto& bridge = twattila::dlaa_bridge::bridge;
  const auto& runtime = ao::internal::runtime;
  size_t rows = 0, wrong = 0, codes = 0, disagree = 0, r2310 = 0, nrd_rule = 0, ported = 0;
  for (const bool bitmask : {false, true}) {
    for (const bool reconstructing : {false, true}) {
      for (const bool nrd : {false, true}) {
        for (const float scale : {1.f, 4.f / 3.f, 2.f, 4.f}) {
          for (const bool temporal : {false, true}) {
            for (const bool denoise : {false, true}) {
              bridge.reconstructing = reconstructing;
              bridge.nrd_ambient = nrd;
              const float code = ao::Update(bitmask, temporal, scale, denoise);
              const bool white = bitmask && reconstructing && scale == 1.f;
              const bool history = bitmask && temporal && !white;
              const bool filter = bitmask && denoise && !white;
              const bool own = bitmask && !white && (scale > 1.f || temporal || denoise);
              ++rows;
              wrong += runtime.temporal != history || runtime.denoise != filter || runtime.own_targets != own;
              const bool whole = code == std::floor(code);
              codes += !(white ? (whole && code < 0.f && code >= -1048576.f) : history ? (whole && code >= 1.f && code <= 6.f) : code == 0.f);
              // The rules this one replaced, on the same rows.
              r2310 += (bitmask && !reconstructing && temporal) != history;
              nrd_rule += (bitmask && temporal && !(reconstructing || nrd)) != history;
              // Pharaoh's and Troy's call: both rows false.
              ported += !temporal && !denoise && (runtime.temporal || runtime.denoise);
              if (!bitmask) continue;
              ShaderInjectData settings = {};
              settings.ssao_mode = settings.ssao_strength = 1.f;
              settings.ssao_radius = 2.f;
              settings.units_per_metre = 1.f;
              settings.ssao_thickness = 0.1f;
              settings.ssao_scale = scale;
              settings.ssao_temporal = temporal ? 1.f : 0.f;
              settings.ssao_denoise = denoise ? 1.f : 0.f;
              settings.ssao_frame = code;
              std::vector<float> values((sizeof(settings) + 15) / 16 * 4);
              std::memcpy(values.data(), &settings, sizeof(settings));
              const ComPtr<ID3D11Buffer> injection = MakeConstants(values);
              const ao::internal::HistoryConstants view = {
                  .view_pixels = {WIDTH, HEIGHT},
                  .view_texels = {static_cast<uint32_t>(std::ceil(WIDTH / scale)), static_cast<uint32_t>(std::ceil(HEIGHT / scale))},
              };
              std::vector<float> view_values(sizeof(view) / 4);
              std::memcpy(view_values.data(), &view, sizeof(view));
              const ComPtr<ID3D11Buffer> history_motion = MakeConstants(view_values);
              scene.Bind();
              const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(SIDE), .Height = static_cast<float>(SIDE), .MaxDepth = 1.f};
              context->RSSetViewports(1, &viewport);
              context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
              context->PSSetShader(raw.Get(), nullptr, 0);
              context->PSSetConstantBuffers(13, 1, injection.GetAddressOf());
              context->PSSetConstantBuffers(ao::internal::HISTORY_MOTION_SLOT, 1, history_motion.GetAddressOf());
              context->Draw(3, 0);
              // The addon's target holds the AO and its distance; the game's the AO in every channel.
              bool shader_own = false;
              for (const auto& texel : ReadTexels<std::array<float, 2>>(target.texture.Get())) shader_own = shader_own || texel[0] != texel[1];
              disagree += shader_own != runtime.own_targets;
            }
          }
        }
      }
    }
  }
  bridge.reconstructing = false;
  bridge.nrd_ambient = false;
  Check(wrong == 0 && codes == 0 && disagree == 0 && ported == 0,
        "5 B4: %zu rows; %zu differ from section 3.1, %zu codes wrong, the shader's own test disagrees with Update's in %zu, %zu rows with both rows false run a filter or history (bar 0 each)",
        rows, wrong, codes, disagree, ported);
  Check(r2310 > 0 && nrd_rule > 0, "CONTROL 5 R-2310's rule (no history under RR at any scale) differs in %zu rows, `reconstructing or nrd_ambient` in %zu", r2310, nrd_rule);
}

void TestReplacedHbao() {
  ComPtr<ID3DBlob> listing;
  Require(D3DDisassemble(__0xBD389EF1.data(), __0xBD389EF1.size(), 0, nullptr, &listing), "ssao00");
  std::istringstream lines(std::string(static_cast<const char*>(listing->GetBufferPointer()), listing->GetBufferSize()));
  int line_number = 0, returned = 0, looped = 0;
  for (std::string line; std::getline(lines, line);) {
    ++line_number;
    std::istringstream words(line);
    std::string operation;
    words >> operation;
    if (operation == "ret" && returned == 0) {
      returned = line_number;
    }
    if (operation == "loop" && looped == 0) {
      looped = line_number;
    }
  }
  Check(returned != 0 && returned < looped, "6 ssao00: the first return at line %d, the march's loop at %d", returned, looped);

  const AoScene scene;
  scene.Bind();
  // How many pixels are below 1, above it or no number, and the lowest.
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET);
  const auto drawn = [&](float rays_alone) {
    ShaderInjectData injected = {};
    injected.rt_ambient_alone = rays_alone;
    std::vector<float> values((sizeof(injected) + 15) / 16 * 4);
    std::memcpy(values.data(), &injected, sizeof(injected));
    const ComPtr<ID3D11Buffer> injection = MakeConstants(values);
    constexpr float NOT_DRAWN[4] = {-1.f, -1.f, -1.f, -1.f};
    context->ClearRenderTargetView(target.rtv.Get(), NOT_DRAWN);
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    context->PSSetConstantBuffers(13, 1, injection.GetAddressOf());
    context->Draw(3, 0);
    size_t others = 0;
    float lowest = 1.f;
    for (const float value : ReadTexels<float>(target.texture.Get())) {
      others += value != 1.f;
      lowest = std::min(lowest, value);
    }
    return std::pair{others, lowest};
  };
  const auto [with_rays, with_rays_lowest] = drawn(1.f);
  const auto [without_rays, without_rays_lowest] = drawn(0.f);
  Check(with_rays == 0, "6 ssao00 drawn with the rays' ambient occlusion: %zu pixels not 1 (bar 0), the lowest %.3f", with_rays, with_rays_lowest);
  Check(without_rays > 0 && without_rays < size_t{WIDTH} * HEIGHT && without_rays_lowest >= 0.f && without_rays_lowest < 0.9f, "6 without it the game's: %zu pixels below 1, the lowest %.3f (bar 0 to 0.9)", without_rays, without_rays_lowest);
}

}  // namespace

int main() {
  Require(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "device");
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = context;
  TestReflections(&cmd_list, &game_device);
  TestFilter(&cmd_list, &game_device);
  TestAmbientOcclusion(&cmd_list);
  TestHistory(&cmd_list);
  TestTargets(&cmd_list);
  TestUpdateTable();
  TestReplacedHbao();
  TestLevelEdge();
  context->ClearState();
  ssr::internal::runtime.objects = {};
  filter::internal::runtime.objects = {};
  ao::internal::runtime.objects = {};
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
