// D4 (design d4_upscale, section 5's bars; ruling_d4): the upscaler before the tone mapper. The real anti_aliasing.hpp
// (Update, OnSunDraw, OnSceneRead, OnPointsDraw, OnTonemapDrawn, OnBindViewports, OnPresent) and dlaa_bridge.hpp over a mock
// command list and a fake helper in this process, at 3840 x 2160 on WARP (run.ps1 -Warp) or the GPU. The fake helper answers
// each request while the game's thread waits for it, so it may use the same context: its evaluation writes the output (the
// input itself, one value, or none) and records what it was asked. Bars set before any data (12-19):
// B1  order and rebinding at 50 %, the luma pass 781681E4, the points pass 00016F65, the tone mapper t00: one evaluation, at the
//     first reader; both readers see the result and get the game's view back; cb12's share 1 in both; the points pass untouched.
// B1d another view than the scene (a depth of field pass's new picture) and a portrait's tone mapper (a small target): neither
//     gets the result; the main one does, after them.
// B3  t10 alone, t09 alone, t00 without the luma pass: one evaluation each, at that draw. Control: a table without t10: none.
// B4  no result at 50 %: the scene's corner stretched over the display (bilinear of the texels, 1 / 1024 relative), read where
//     the jitter moved it: two jittered frames give the same picture (the wrong sign does not: the control); the size stays;
//     no jitter on the next frame; the helper gone: 100 % at the next present, nothing stretched.
// B5  the game's state before = after the first reader's evaluation, at 100 % and 50 %: but for the viewport (the game's own
//     back) and cb12.
// B6  the feeds' round trip through an upscaler that changes nothing: 0 and 1e-5 to 1e4 within 2 half-float steps, the alpha the
//     input's; before the tone mapper (as it is) and after it (preset L's square root); a negative result is 0. The root goes
//     through two half-float stores (the shared texture, the result) that round toward zero (D3D11.3 spec 3.2.2, WARP and the RTX 5090): 3 steps lost by
//     the format alone; so it is judged against a root and its square stored that way.
// B8  preset K's exposure texture = 1 / (white - black) of the points t00 reads in the same frame, also from t10's constants;
//     none for L and with Ray Reconstruction; from a cold start one upscaler feature.
// B9  DLSS's modes draw at NGX's sizes for them, Ultra Quality and Custom at frame_history::AspectSize (a Balanced of 2226 x
//     1252 that AspectSize does not give: the control).
// B11 the texture LOD bias: -1 at DLAA, -2 at 50 %, 0 Off, XeSS 0 and -1; the main view alone (not a shadow map's viewport,
//     not after the scene was read).
// B12 one history reset on a camera cut, a preset change that changes the exposure, and none on a steady frame.
// B14 a Debug View at 50 %: over the whole display; the same evaluations as without.
// B15 from a cold start at 50 %: every evaluation asks for the same feature (size, preset, exposure): one is ever made.
// The review pair's bars (ruling_s04 E2-E12, 12-19, set before their data):
// B1b a pixel shader view_share patches is found by the game's hash: one draw callback on its pipeline.
// B2  the engine draws into the scene after its first reader (SCENE_LATE_DRAWS) in frame n: from n + 1 one evaluation a frame,
//     at the tone mapper, that layer's texels in its result; the luma pass reads the game's scene at its share; a draw into
//     another target, or one after the tone mapper, changes nothing; a new device starts at the first reader again.
// B4b NGX's sizes: a helper that opens for more than 120 frames still gives them; 120 answers without them draw the picked
//     share and say so once; another display size asks again.
// B6  coloured texels (each channel its own value) before the tone mapper: the upscaler's input is the scene as it is.
// B8b a frame whose points pass does not draw (the game cleared the texture): the next exposure is what the tone mapper reads;
//     no line about other points.
// B16 frame generation on, DLSS and Ray Reconstruction: the HUD-less image comes from the pass after the tone mapper, not from
//     the tone mapper's linear output.
// B17 2227 x 1253 (odd, not the display's exact aspect): 0 motion on a still jittered camera, at every pixel (a moved camera
//     gives some: the control); a half-size pass's viewport is its camera's.
// R1  Reflex's render submission starts at the frame's first call seen: a buffer map, update, copy or viewport; once a frame.
// tests.exe: the exit code is the failures' count (0: all passed).
#include <windows.h>

#include <DirectXPackedVector.h>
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
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include <embed/shaders.h>
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Before tone mapping test";

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }

namespace {

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::HALF;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
namespace aa = twattila::anti_aliasing;
namespace bridge_ns = twattila::dlaa_bridge;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr float RESULT = 0.5f;  // the fake upscaler's one value
constexpr float SCENE = 2.f;    // the scene's
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct CommandList : mock::CommandList {
  void bind_viewports(uint32_t, uint32_t count, const reshade::api::viewport* viewports) override {
    native->RSSetViewports(count, reinterpret_cast<const D3D11_VIEWPORT*>(viewports));
  }
};

// OnPresent's queue: another API's device, so the samplers' tracking (tw_texture_lod_bias' part) stays out.
struct OtherDevice : mock::Device {
  reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d12; }
};
struct Queue : reshade::api::command_queue {
  OtherDevice* owner = nullptr;
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t*) const override {}
  void set_private_data(const uint8_t[16], uint64_t) override {}
  reshade::api::device* get_device() override { return owner; }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return nullptr; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
};

Target MakeTarget(UINT width, UINT height, DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  Target target;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()))) return target;
  device->CreateRenderTargetView(target.texture.Get(), nullptr, target.rtv.GetAddressOf());
  device->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf());
  return target;
}

void Clear(const Target& target, float value) {
  const std::array<float, 4> colour = {value, value, value, value};
  context->ClearRenderTargetView(target.rtv.Get(), colour.data());
}

// A texture's texels (`bytes` each), row after row.
std::vector<uint8_t> Read(ID3D11Texture2D* texture, UINT bytes) {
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
  std::vector<uint8_t> texels(size_t{desc.Width} * desc.Height * bytes);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * desc.Width * bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch),
                size_t{desc.Width} * bytes);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// An RGBA16F texture W x H as floats.
struct Picture {
  std::vector<uint8_t> texels;
  float At(UINT x, UINT y, UINT channel) const {
    HALF value = 0;
    std::memcpy(&value, texels.data() + (((size_t{y} * W + x) * 4 + channel) * 2), 2);
    return XMConvertHalfToFloat(value);
  }
};

float BufferValue(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  float value = -1.f;
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(&value, mapped.pData, 4);
    context->Unmap(staging.Get(), 0);
  }
  return value;
}

// A half float's step at `value`.
float HalfStep(float value) {
  const float magnitude = std::max(std::abs(value), 6.103515625e-5f);
  return std::exp2(std::floor(std::log2(magnitude)) - 10.f);
}

// `value` (not negative) as a half float store keeps it, rounded toward zero (D3D11.3 spec 3.2.2; WARP and the RTX 5090 do).
float Stored(float value) { return std::floor(value / HalfStep(value)) * HalfStep(value); }

// What the fake helper was asked for, and how it answers.
enum class Result : uint8_t { VALUE, INPUT, NEGATIVE, NONE };
struct Evaluation {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t preset = 0;
  bool reset = false;
  bool ray_reconstruction = false;
  bool exposure_written = false;
  float exposure = 0.f;
  // The helper's feature: made again when any of these changes.
  auto Feature() const { return std::tuple(width, height, preset, ray_reconstruction, exposure_written); }
};
std::vector<Evaluation> evaluations;
uint32_t size_requests = 0;
Result answer = Result::VALUE;

std::atomic<bool> opening = false;  // the helper does not answer yet
bool sizes_given = true;

constexpr std::array<std::array<uint32_t, 2>, bridge_ns::RENDER_SIZES_MODES> NGX_SIZES = {{
    {W, H}, {2560, 1440}, {2226, 1252}, {1920, 1080}, {1280, 720}}};
// A second display's (2560 x 1440: the real helper's answer, 12-19), and 4K's with an odd Balanced (B17).
constexpr UINT SMALL_W = 2560;
constexpr UINT SMALL_H = 1440;
constexpr std::array<std::array<uint32_t, 2>, bridge_ns::RENDER_SIZES_MODES> SMALL_NGX_SIZES = {{
    {SMALL_W, SMALL_H}, {1707, 960}, {1485, 835}, {1280, 720}, {853, 480}}};
constexpr std::array<std::array<uint32_t, 2>, bridge_ns::RENDER_SIZES_MODES> ODD_NGX_SIZES = {{
    {W, H}, {2560, 1440}, {2227, 1253}, {1920, 1080}, {1280, 720}}};
bool odd_sizes = false;

void AnswerRequest(bridge_ns::Shared* shared) {
  shared->evaluated = 1;
  if (shared->render_sizes_request != 0) {
    ++size_requests;
    const auto& sizes = (shared->output_width == SMALL_W) ? SMALL_NGX_SIZES : (odd_sizes ? ODD_NGX_SIZES : NGX_SIZES);
    for (auto& modes : shared->render_sizes) {
      for (size_t mode = 0; mode < sizes.size(); ++mode) modes[mode] = {.width = sizes[mode][0], .height = sizes[mode][1]};
    }
    shared->render_sizes_output_width = shared->output_width;
    shared->render_sizes_output_height = shared->output_height;
    shared->render_sizes_known = (sizes_given ? shared->render_sizes_request : 0u);
  } else {
    auto& bridge = bridge_ns::bridge;
    Evaluation evaluation = {.width = shared->width, .height = shared->height, .preset = shared->preset, .reset = shared->reset != 0,
                             .ray_reconstruction = shared->ray_reconstruction != 0, .exposure_written = shared->dlss_exposure_written != 0};
    if (evaluation.exposure_written) {
      HALF value = 0;
      std::memcpy(&value, Read(bridge.dlss_exposure_texture.texture.Get(), 2).data(), 2);
      evaluation.exposure = XMConvertHalfToFloat(value);
    }
    evaluations.push_back(evaluation);
    const auto fill = [&](float value) {
      const std::array<float, 4> colour = {value, value, value, value};
      context->ClearUnorderedAccessViewFloat(bridge.output.uav.Get(), colour.data());
    };
    switch (answer) {
      case Result::VALUE: fill(RESULT); break;
      case Result::INPUT: context->CopyResource(bridge.output.texture.Get(), bridge.color.texture.Get()); break;
      case Result::NEGATIVE: fill(-0.1f); break;
      case Result::NONE: shared->evaluated = 0; break;
    }
  }
  shared->done_value = shared->value;
}

// What a pass's draw can see of the context's state: its objects' addresses, the viewport and the scissor rectangles.
std::vector<uint64_t> State() {
  std::vector<uint64_t> state;
  const auto note = [&state](auto& objects) {
    for (auto* object : objects) {
      state.push_back(reinterpret_cast<uint64_t>(object));
      if (object != nullptr) object->Release();
    }
  };
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  std::array<ID3D11DepthStencilView*, 1> depth = {};
  context->OMGetRenderTargets(8, targets.data(), depth.data());
  note(targets);
  note(depth);
  std::array<ID3D11ShaderResourceView*, 32> views = {};
  context->PSGetShaderResources(0, 32, views.data());
  note(views);
  context->CSGetShaderResources(0, 32, views.data());
  note(views);
  std::array<ID3D11UnorderedAccessView*, 8> writes = {};
  context->CSGetUnorderedAccessViews(0, 8, writes.data());
  note(writes);
  std::array<ID3D11Buffer*, 12> constants = {};  // cb12 changes (B1)
  context->PSGetConstantBuffers(0, 12, constants.data());
  note(constants);
  context->CSGetConstantBuffers(0, 12, constants.data());
  note(constants);
  std::array<ID3D11SamplerState*, 16> samplers = {};
  context->PSGetSamplers(0, 16, samplers.data());
  note(samplers);
  context->CSGetSamplers(0, 16, samplers.data());
  note(samplers);
  std::array<ID3D11ComputeShader*, 1> shader = {};
  context->CSGetShader(shader.data(), nullptr, nullptr);
  note(shader);
  UINT count = 1;
  D3D11_RECT rect = {};
  context->RSGetScissorRects(&count, &rect);
  for (const LONG side : {rect.left, rect.top, rect.right, rect.bottom}) state.push_back(static_cast<uint64_t>(side));
  return state;
}

constexpr D3D11_VIEWPORT FULL = {.Width = W, .Height = H, .MaxDepth = 1.f};
D3D11_VIEWPORT BoundViewport() {
  UINT count = 1;
  D3D11_VIEWPORT viewport = {};
  context->RSGetViewports(&count, &viewport);
  return viewport;
}
bool Covers(const D3D11_VIEWPORT& viewport, UINT width, UINT height) {
  return viewport.TopLeftX == 0.f && viewport.TopLeftY == 0.f && viewport.Width == float(width) && viewport.Height == float(height);
}

// The addon's table (twattila\addon.cpp SCENE_READERS).
constexpr aa::SceneReader LUMA = {.shader_hash = 0x781681E4, .scene_slot = 0};
constexpr aa::SceneReader T00 = {.shader_hash = 0x8BF6B657, .scene_slot = 1, .tone_mapper = true, .points_slot = 0};
constexpr aa::SceneReader T09 = {.shader_hash = 0x95398068, .scene_slot = 0, .tone_mapper = true, .constant_points = true};
constexpr aa::SceneReader T10 = {.shader_hash = 0x6E20B0EF, .scene_slot = 0, .tone_mapper = true, .constant_points = true};
constexpr std::array<aa::SceneReader, 4> READERS = {LUMA, T00, T09, T10};
constexpr std::array<uint32_t, 1> POINTS_SHADERS = {0x00016F65};
constexpr uint32_t LATE_DRAW = 0x0124E91B;  // one of its SCENE_LATE_DRAWS

std::vector<uint32_t> markers;  // Reflex's, as the add-on sends them
int __cdecl NoteMarker(IUnknown*, twattila::reflex::internal::LatencyMarkerParams* params) {
  markers.push_back(params->marker_type);
  return 0;
}

// A reader's draw: what its slot held during it and after it, cb12's share, the viewport, the evaluations before its draw.
struct Draw {
  ComPtr<ID3D11Resource> seen;
  ComPtr<ID3D11ShaderResourceView> after;
  float share = 0.f;
  D3D11_VIEWPORT viewport = {};
  size_t evaluations = 0;
};

}  // namespace

int main() {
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
  CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  OtherDevice other_device;
  Queue queue;
  queue.owner = &other_device;

  auto& runtime = aa::internal::runtime;
  auto& bridge = bridge_ns::bridge;
  aa::internal::scene_readers = {.readers = READERS, .points_shaders = POINTS_SHADERS, .exposure_shader = __exposure};

  // The fake helper: this process (its textures' handles duplicate into it), its answers given while the game waits.
  static bridge_ns::Shared shared = {};
  shared.ready = bridge_ns::READY_UP;
  bridge.started = true;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId());
  std::atomic<bool> stop = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      while (opening.load() && !stop.load()) Sleep(1);
      AnswerRequest(&shared);
      SetEvent(bridge.done);
    }
  });

  // The main view's camera and depth (a sun light draw's), as tw_trace_guides'.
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
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS,
                                           .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> dsv;
  device->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf());
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  device->CreateDepthStencilView(depth.Get(), &dsv_desc, dsv.GetAddressOf());
  static const twattila::light_bounce::SunDraw SUN = {.gbuffer_slot = 0, .camera_slot = 0};

  const Target scene = MakeTarget(W, H, DXGI_FORMAT_R11G11B10_FLOAT);
  const Target wide_scene = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target other = MakeTarget(W, H, DXGI_FORMAT_R11G11B10_FLOAT);
  const Target output = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target portrait = MakeTarget(512, 512, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target downsample = MakeTarget(960, 540, DXGI_FORMAT_R11G11B10_FLOAT);
  const std::array<Target, 2> points = {MakeTarget(1, 1, DXGI_FORMAT_R32G32_FLOAT), MakeTarget(1, 1, DXGI_FORMAT_R32G32_FLOAT)};
  const auto constant_buffer = [&](const std::array<float, 4>& values) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
    return buffer;
  };
  const ComPtr<ID3D11Buffer> half_share = constant_buffer({0.5f, 0.5f, 0.5f, 0.5f});
  const ComPtr<ID3D11Buffer> constant_points = constant_buffer({0.25f, 4.25f, 0.f, 0.f});  // black, white
  if (!dsv || !scene.srv || !wide_scene.srv || !other.srv || !output.srv || !portrait.srv || !downsample.srv || !points[1].srv || !half_share) {
    std::printf("FAIL setup: the test's textures\n");
    return 1;
  }

  const auto present = [&](const aa::Settings& settings) {
    aa::Update(&swapchain, settings);
    const std::unique_lock lock(runtime.mutex);
    runtime.uploads.clear();
    runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
  };
  const auto sun_draw = [&] {
    context->OMSetRenderTargets(0, nullptr, dsv.Get());
    context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
    aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    context->OMSetRenderTargets(0, nullptr, nullptr);
  };
  // The game binds the display's viewport (its 3D passes), as ReShade tells the addon of it.
  const auto game_viewport = [&](const D3D11_VIEWPORT& viewport) {
    context->RSSetViewports(1, &viewport);
    aa::internal::OnBindViewports(&commands, 0, 1, reinterpret_cast<const reshade::api::viewport*>(&viewport));
  };
  const auto read = [&](const aa::SceneReader& reader, ID3D11ShaderResourceView* view, ID3D11RenderTargetView* target) {
    context->PSSetShaderResources(reader.scene_slot, 1, &view);
    context->PSSetConstantBuffers(12, 1, half_share.GetAddressOf());  // view_share's callback ran before: a patched reader's share
    context->OMSetRenderTargets(1, &target, nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &reader};
    const auto result = aa::internal::OnSceneRead.template operator()<aa::SceneReader>(command);
    Draw draw = {.viewport = BoundViewport(), .evaluations = evaluations.size()};
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(reader.scene_slot, 1, bound.GetAddressOf());
    if (bound) bound->GetResource(draw.seen.GetAddressOf());
    ComPtr<ID3D11Buffer> share;
    context->PSGetConstantBuffers(12, 1, share.GetAddressOf());
    draw.share = BufferValue(share.Get());
    if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
    context->PSGetShaderResources(reader.scene_slot, 1, draw.after.GetAddressOf());
    return draw;
  };
  // The points pass: this frame's `values` (black, white) into one of the two textures.
  const auto points_draw = [&](size_t index, const std::array<float, 2>& values) {
    context->UpdateSubresource(points[index].texture.Get(), 0, nullptr, values.data(), 8, 0);
    context->OMSetRenderTargets(1, points[index].rtv.GetAddressOf(), nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
    aa::internal::OnPointsDraw(command);
  };
  // A draw of the engine's 3D UI layer into `target`.
  const auto late_draw = [&](const Target& target) {
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &LATE_DRAW};
    aa::internal::OnLateSceneDraw.template operator()<uint32_t>(command);
    context->OMSetRenderTargets(0, nullptr, nullptr);  // the next pass reads it
  };
  const auto logged_since = [&](size_t from, const char* text) {
    return std::count_if(log_lines.begin() + from, log_lines.end(), [&](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  const auto is_result = [&](const Draw& draw) { return draw.seen.Get() == static_cast<ID3D11Resource*>(runtime.objects.result.Get()); };
  const auto is_game = [&](const Draw& draw, const Target& target) { return draw.seen.Get() == static_cast<ID3D11Resource*>(target.texture.Get()); };
  // A whole frame: the luma pass and t00 into the output.
  const auto frame = [&](const aa::Settings& settings, const Target& lit) {
    present(settings);
    sun_draw();
    game_viewport(FULL);
    const Draw luma = read(LUMA, lit.srv.Get(), downsample.rtv.Get());
    const Draw tone = read(T00, lit.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    return std::pair{luma, tone};
  };
  // As at the game's start: no set, no sizes, nothing seen.
  const auto cold = [&] {
    bridge_ns::Release();
    shared.render_sizes_known = 0;
    runtime.upscaled_frame = runtime.applied_frame = runtime.scene_seen_frame = UINT64_MAX;
    runtime.points = {};
    runtime.no_points = false;
    runtime.upscaler_input.reset();
    evaluations.clear();
    size_requests = 0;
    answer = Result::VALUE;
  };
  const auto features = [&] {
    std::set<decltype(Evaluation{}.Feature())> made;
    for (const auto& evaluation : evaluations) made.insert(evaluation.Feature());
    return made.size();
  };

  const aa::Settings half = {.method = aa::Method::DLAA, .dlaa_preset = 12, .render_scale = 0.5f, .before_tone_map = true,
                             .dlss_mode = bridge_ns::RENDER_SIZES_PERFORMANCE, .object_motion = false, .linear_frame = true};
  aa::Settings native = half;
  native.render_scale = 1.f;
  native.dlss_mode = bridge_ns::RENDER_SIZES_DLAA;
  Clear(scene, SCENE);
  Clear(other, SCENE);

  // B15.
  for (int index = 0; index < 6; ++index) frame(half, scene);
  CHECK("B15", evaluations.size() >= 3 && features() == 1 && size_requests == 1);
  CHECK("B15", !evaluations.empty() && evaluations[0].width == 1920 && evaluations[0].height == 1080);
  std::printf("  B15: %zu evaluations in 6 frames from a cold start, %zu feature(s), %u size request(s)\n", evaluations.size(), features(), size_requests);

  // B1, B1d.
  {
    const size_t before = evaluations.size();
    present(half);
    sun_draw();
    game_viewport(FULL);
    CHECK("B1", Covers(BoundViewport(), 1920, 1080));
    const Draw luma = read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    CHECK("B1", luma.evaluations == before + 1 && is_result(luma) && luma.after == scene.srv && luma.share == 1.f);
    CHECK("B1", Covers(luma.viewport, W, H));
    const std::vector<uint64_t> untouched = State();
    points_draw(0, {0.f, 1.f});
    context->OMSetRenderTargets(1, downsample.rtv.GetAddressOf(), nullptr);
    CHECK("B1", State() == untouched);
    const Draw picture = read(T10, other.srv.Get(), output.rtv.Get());
    CHECK("B1d", is_game(picture, other));
    const Draw bust = read(T00, scene.srv.Get(), portrait.rtv.Get());
    CHECK("B1d", is_game(bust, scene) && bust.share == 0.5f);
    const Draw tone = read(T00, scene.srv.Get(), output.rtv.Get());
    CHECK("B1", tone.evaluations == before + 1 && is_result(tone) && tone.after == scene.srv && tone.share == 1.f);
    aa::OnTonemapDrawn(&commands);
    const Picture result = {Read(runtime.objects.result.Get(), 8)};
    CHECK("B1", result.At(0, 0, 0) == RESULT && result.At(W - 1, H - 1, 2) == RESULT);
  }

  // B3.
  for (const aa::SceneReader& reader : {T10, T09, T00}) {
    present(half);
    sun_draw();
    const size_t before = evaluations.size();
    context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
    const Draw tone = read(reader, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    CHECK("B3", evaluations.size() == before + 1 && is_result(tone) && tone.after == scene.srv);
  }
  {
    // Without a reader in the table its draw is none of the addon's: only the tone mapper's own hook runs.
    present(half);
    sun_draw();
    const size_t before = evaluations.size();
    context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
    aa::OnTonemapDrawn(&commands);
    CHECK("B3", evaluations.size() == before);
  }

  // B5.
  for (const aa::Settings& settings : {half, native}) {
    for (int index = 0; index < 3; ++index) frame(settings, scene);
    present(settings);
    sun_draw();
    game_viewport(FULL);
    const D3D11_RECT scissor = {.right = LONG(W), .bottom = LONG(H)};
    context->RSSetScissorRects(1, &scissor);
    // The game's compute state: anything of its own.
    context->CSSetShader(runtime.objects.exposure.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, half_share.GetAddressOf());
    context->CSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
    for (UINT slot : {0u, 1u, 7u}) context->CSSetShaderResources(slot, 1, points[1].srv.GetAddressOf());
    context->PSSetShaderResources(LUMA.scene_slot, 1, scene.srv.GetAddressOf());
    context->OMSetRenderTargets(1, downsample.rtv.GetAddressOf(), nullptr);
    const std::vector<uint64_t> before = State();
    const Draw luma = read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    CHECK("B5", State() == before && is_result(luma));
    CHECK("B5", Covers(luma.viewport, W, H) && Covers(BoundViewport(), W, H));
    read(T00, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    context->CSSetShader(nullptr, nullptr, 0);
  }

  // B4. The scene is 1 + sin / 2 of the place, drawn where the jitter moves it (x right, y down: the camera's y up turned).
  {
    const auto wave = [](float x, float y) { return 1.f + (0.25f * std::sin(x * 0.5f)) + (0.25f * std::sin(y * 0.4f)); };
    std::vector<HALF> texels(size_t{W} * H * 4);
    const auto draw_scene = [&](float jitter_x, float jitter_y) {
      for (UINT y = 0; y < 1080; ++y) {
        for (UINT x = 0; x < 1920; ++x) {
          const HALF value = XMConvertFloatToHalf(wave(float(x) + 0.5f - jitter_x, float(y) + 0.5f - jitter_y));
          std::fill_n(&texels[(size_t{y} * W + x) * 4], 4, value);
        }
      }
      context->UpdateSubresource(wide_scene.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
    };
    const auto texel = [&](UINT x, UINT y) { return XMConvertHalfToFloat(texels[(size_t{y} * W + x) * 4]); };
    std::array<Picture, 2> pictures;
    std::array<std::array<float, 2>, 2> jitters = {};
    for (size_t index = 0; index < 2; ++index) {
      answer = Result::VALUE;
      for (int steady = 0; steady < 3; ++steady) frame(half, wide_scene);
      answer = Result::NONE;
      present(half);
      jitters[index] = {runtime.jitter[0], -runtime.jitter[1]};
      draw_scene(jitters[index][0], jitters[index][1]);
      sun_draw();
      game_viewport(FULL);
      const Draw luma = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
      CHECK("B4", is_result(luma) && Covers(luma.viewport, W, H) && luma.share == 1.f);
      pictures[index] = {Read(runtime.objects.result.Get(), 8)};
      const Draw tone = read(T00, wide_scene.srv.Get(), output.rtv.Get());
      CHECK("B4", is_result(tone));
      aa::OnTonemapDrawn(&commands);
      float worst = 0.f;
      float worst_exact = 0.f;
      for (UINT y = 3; y < H; y += 97) {
        for (UINT x = 5; x < W; x += 61) {
          const float at_x = std::clamp(((float(x) + 0.5f) * 0.5f) + jitters[index][0], 0.5f, 1919.5f) - 0.5f;
          const float at_y = std::clamp(((float(y) + 0.5f) * 0.5f) + jitters[index][1], 0.5f, 1079.5f) - 0.5f;
          const UINT low_x = UINT(at_x);
          const UINT low_y = UINT(at_y);
          const UINT high_x = std::min(low_x + 1, 1919u);
          const UINT high_y = std::min(low_y + 1, 1079u);
          const float top = std::lerp(texel(low_x, low_y), texel(high_x, low_y), at_x - float(low_x));
          const float bottom = std::lerp(texel(low_x, high_y), texel(high_x, high_y), at_x - float(low_x));
          const float truth = std::lerp(top, bottom, at_y - float(low_y));
          const float expected = Stored(truth);
          worst = std::max(worst, std::abs(pictures[index].At(x, y, 1) - expected) / expected);
          worst_exact = std::max(worst_exact, std::abs(pictures[index].At(x, y, 1) - truth) / truth);
        }
      }
      std::printf("  B4: jitter %.3f %.3f: the stretch's worst relative error %.6f (bar %.6f), against the unrounded truth %.6f\n",
                  jitters[index][0], jitters[index][1], worst, 1.f / 1024.f, worst_exact);
      CHECK("B4", worst <= 1.f / 1024.f);
      // The next frame: the size as it was, no jitter.
      present(half);
      CHECK("B4", runtime.render_width == 1920 && runtime.render_height == 1080 && runtime.jitter[0] == 0.f && runtime.jitter[1] == 0.f);
      sun_draw();
      read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    float moved = 0.f;
    float control = 0.f;
    for (UINT y = 103; y < H - 100; y += 37) {
      for (UINT x = 101; x < W - 100; x += 29) {
        moved = std::max(moved, std::abs(pictures[0].At(x, y, 0) - pictures[1].At(x, y, 0)));
        // As if each were read at the place the other way round the jitter.
        const auto wrong = [&](const std::array<float, 2>& jitter) {
          return wave(((float(x) + 0.5f) * 0.5f) - (2.f * jitter[0]), ((float(y) + 0.5f) * 0.5f) - (2.f * jitter[1]));
        };
        control = std::max(control, std::abs(wrong(jitters[0]) - wrong(jitters[1])));
      }
    }
    std::printf("  B4: two jittered pictures differ by %.4f (bar 0.02), read the other way round by %.4f\n", moved, control);
    CHECK("B4", jitters[0] != jitters[1] && moved <= 0.02f && control > 0.04f);
    // The helper gone.
    bridge.failed = true;
    present(half);
    CHECK("B4", runtime.render_width == W && runtime.render_height == H && !aa::internal::scaling.load());
    sun_draw();
    const size_t before = evaluations.size();
    const Draw luma = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
    CHECK("B4", is_game(luma, wide_scene) && evaluations.size() == before);
    aa::OnTonemapDrawn(&commands);
    bridge.failed = false;
    answer = Result::VALUE;
  }

  // B6.
  {
    std::vector<HALF> texels(size_t{W} * H * 4);
    std::vector<float> greys = {0.f};
    for (float value = 1e-5f; value < 1.2e4f; value *= 1.13f) greys.push_back(value);
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const HALF grey = XMConvertFloatToHalf(greys[x % greys.size()]);
        std::fill_n(&texels[(size_t{y} * W + x) * 4], 3, grey);
        texels[(size_t{y} * W + x) * 4 + 3] = XMConvertFloatToHalf(float(y % 256) / 255.f);
      }
    }
    // Each channel its own value: grey passes every matrix whose rows sum to 1.
    std::vector<HALF> coloured = texels;
    for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
      const size_t grey = (texel % W) % greys.size();
      coloured[(texel * 4) + 1] = XMConvertFloatToHalf(greys[((grey * 7) + 3) % greys.size()]);
      coloured[(texel * 4) + 2] = XMConvertFloatToHalf(greys[((grey * 13) + 5) % greys.size()]);
    }
    const auto worst_steps = [&](const Picture& picture, bool root, std::span<const HALF> texels) {
      float worst = 0.f;
      for (UINT y = 0; y < H; y += 41) {
        for (UINT x = 0; x < greys.size(); ++x) {
          for (UINT channel = 0; channel < 4; ++channel) {
            const float truth = XMConvertHalfToFloat(texels[(size_t{y} * W + x) * 4 + channel]);
            const float expected = (root && channel != 3) ? Stored(Stored(std::sqrt(truth)) * Stored(std::sqrt(truth))) : truth;
            worst = std::max(worst, std::abs(picture.At(x, y, channel) - expected) / HalfStep(expected));
          }
        }
      }
      return worst;
    };
    context->UpdateSubresource(wide_scene.texture.Get(), 0, nullptr, coloured.data(), W * 8, 0);
    answer = Result::INPUT;
    for (int index = 0; index < 3; ++index) frame(native, wide_scene);
    const float input_steps = worst_steps({Read(bridge.color.texture.Get(), 8)}, false, coloured);
    const float scene_steps = worst_steps({Read(runtime.objects.result.Get(), 8)}, false, coloured);
    CHECK("B6", input_steps == 0.f);
    answer = Result::NEGATIVE;
    frame(native, wide_scene);
    const Picture negative = {Read(runtime.objects.result.Get(), 8)};
    CHECK("B6", negative.At(7, 9, 0) == 0.f && negative.At(7, 9, 2) == 0.f);
    answer = Result::INPUT;
    aa::Settings after = native;
    after.before_tone_map = false;
    for (int index = 0; index < 3; ++index) {
      present(after);
      sun_draw();
      context->UpdateSubresource(output.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
      context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B6", bridge.color_square_root);
    const Picture rooted = {Read(output.texture.Get(), 8)};
    const float root_steps = worst_steps(rooted, true, texels);
    std::printf("  B6: worst half-float steps: the upscaler's input %.2f (bar 0), the scene %.2f, the square root %.2f (bar 2), against the unrounded truth %.2f\n",
                input_steps, scene_steps, root_steps, worst_steps(rooted, false, texels));
    CHECK("B6", scene_steps <= 2.f && root_steps <= 2.f);
    answer = Result::VALUE;
  }

  // B8: the points take turns, each frame's tone mapper reading last frame's.
  {
    aa::Settings k = half;
    k.dlaa_preset = 11;
    cold();
    const size_t logged = log_lines.size();
    for (uint32_t index = 0; index < 8; ++index) {
      const std::array<float, 2> values = {0.125f * float(index), 2.f + (1.5f * float(index))};
      present(k);
      sun_draw();
      game_viewport(FULL);
      read(LUMA, scene.srv.Get(), downsample.rtv.Get());
      points_draw(index % 2, values);
      context->PSSetShaderResources(0, 1, points[(index + 1) % 2].srv.GetAddressOf());
      read(T00, scene.srv.Get(), output.rtv.Get());
      if (index != 0 && !evaluations.empty() && runtime.upscaled_frame == runtime.frame) {
        const float expected = 1.f / ((2.f + (1.5f * float(index - 1))) - (0.125f * float(index - 1)));
        CHECK("B8", evaluations.back().exposure_written && std::abs(evaluations.back().exposure - expected) <= HalfStep(expected));
      }
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B8", evaluations.size() >= 4 && features() == 1);
    CHECK("B8", !std::ranges::any_of(log_lines.begin() + logged, log_lines.end(), [](const std::string& line) { return (line.find("other black and white points") != std::string::npos); }));
    std::printf("  B8: preset K: %zu evaluations, %zu feature(s), the last exposure %.6f\n", evaluations.size(), features(), evaluations.empty() ? 0.f : evaluations.back().exposure);
    // The constant tone mapper: its own b1.
    cold();
    for (int index = 0; index < 6; ++index) {
      present(k);
      sun_draw();
      context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
      read(T10, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B8", !evaluations.empty() && features() == 1 && evaluations.back().exposure_written && evaluations.back().exposure == 0.25f);
    // A tone mapper without points (none were ever noted): NVIDIA's automatic exposure, one feature more at the most.
    cold();
    for (int index = 0; index < 6; ++index) frame(k, scene);
    CHECK("B8", !evaluations.empty() && !evaluations.back().exposure_written);
    for (const bool reconstruct : {false, true}) {
      aa::Settings none = reconstruct ? k : half;
      none.ray_reconstruction = reconstruct;
      CHECK("B8", !aa::internal::WantsExposure(none));
    }
    cold();
  }

  // B9.
  {
    const auto settled = [&](aa::Settings settings) {
      cold();
      for (int index = 0; index < 4; ++index) frame(settings, scene);
      return evaluations.empty() ? std::array<uint32_t, 2>{} : std::array<uint32_t, 2>{evaluations.back().width, evaluations.back().height};
    };
    constexpr std::array<float, bridge_ns::RENDER_SIZES_MODES> SHARES = {1.f, 2.f / 3.f, 0.58f, 0.5f, 1.f / 3.f};
    for (uint32_t mode = 0; mode < bridge_ns::RENDER_SIZES_MODES; ++mode) {
      aa::Settings settings = half;
      settings.render_scale = SHARES[mode];
      settings.dlss_mode = static_cast<bridge_ns::RenderSizesMode>(mode);
      CHECK("B9", settled(settings) == NGX_SIZES[mode]);
    }
    CHECK("B9", twattila::frame_history::AspectSize(W, H, 0.58f) != NGX_SIZES[bridge_ns::RENDER_SIZES_BALANCED]);
    for (const float share : {0.77f, 0.01f, 0.25f, 0.99f}) {
      aa::Settings settings = half;
      settings.render_scale = share;
      settings.dlss_mode = std::nullopt;
      CHECK("B9", settled(settings) == twattila::frame_history::AspectSize(W, H, std::max(share, 0.010000945f)));
    }
  }

  // B11.
  {
    const auto bias = [&](const aa::Settings& settings) {
      cold();
      for (int index = 0; index < 5; ++index) frame(settings, scene);
      present(settings);
      aa::internal::OnPresent(&queue, &swapchain, nullptr, nullptr, 0, nullptr);
      return twattila::texture_lod_bias::Bias();
    };
    aa::Settings xess = native;
    xess.method = aa::Method::XESS;
    xess.dlss_mode = std::nullopt;
    aa::Settings xess_half = xess;
    xess_half.render_scale = 0.5f;
    CHECK("B11", bias(xess) == 0.f && bias(xess_half) == -1.f && bias(half) == -2.f && bias(native) == -1.f);
    CHECK("B11", bias({}) == 0.f);
    bias(native);
    sun_draw();
    game_viewport(FULL);
    CHECK("B11", aa::internal::main_view.load());
    game_viewport({.Width = 2048.f, .Height = 2048.f, .MaxDepth = 1.f});
    CHECK("B11", !aa::internal::main_view.load());
    game_viewport(FULL);
    read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    CHECK("B11", !aa::internal::main_view.load());
    game_viewport(FULL);
    CHECK("B11", !aa::internal::main_view.load());
    aa::OnTonemapDrawn(&commands);
  }

  // B12.
  {
    cold();
    for (int index = 0; index < 5; ++index) frame(half, scene);
    const auto resets = [&](size_t from) {
      return std::count_if(evaluations.begin() + from, evaluations.end(), [](const Evaluation& evaluation) { return evaluation.reset; });
    };
    size_t from = evaluations.size();
    for (int index = 0; index < 3; ++index) frame(half, scene);
    CHECK("B12", evaluations.size() == from + 3 && resets(from) == 0);
    // A cut (OnSunDraw's own test is tw_camera_cut's).
    from = evaluations.size();
    present(half);
    sun_draw();
    twattila::camera_cut::frame_cut.store(true);
    read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    read(T00, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    for (int index = 0; index < 3; ++index) frame(half, scene);
    CHECK("B12", evaluations.size() == from + 4 && resets(from) == 1 && evaluations[from].reset);
    // Another feed: preset L's scene to K's scene with an exposure, its first evaluation alone.
    aa::Settings k = half;
    k.dlaa_preset = 11;
    from = evaluations.size();
    for (uint32_t index = 0; index < 6; ++index) {
      present(k);
      sun_draw();
      context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
      read(T10, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B12", evaluations.size() > from + 2 && resets(from) == 1 && evaluations[from].reset && evaluations.back().exposure_written);
    // Back to preset L, which waits for no exposure: an evaluation in every frame, so the other input alone starts the
    // history again (the frame K waited for its first exposure is a gap, a reset of its own).
    from = evaluations.size();
    for (int index = 0; index < 3; ++index) frame(half, scene);
    CHECK("B12", evaluations.size() == from + 3 && resets(from) == 1 && evaluations[from].reset);
  }

  // B14.
  for (const uint32_t view : {0u, 1u, 2u, 4u}) {
    cold();
    aa::Settings settings = half;
    settings.debug_view = view;
    for (int index = 0; index < 5; ++index) frame(settings, scene);
    const size_t before = evaluations.size();
    Clear(output, 7.f);
    const auto [luma, tone] = frame(settings, scene);
    CHECK("B14", evaluations.size() == before + 1 && luma.evaluations == before + 1 && is_result(luma) && is_result(tone));
    const Picture picture = {Read(output.texture.Get(), 8)};
    for (const auto& [x, y] : std::to_array<std::pair<UINT, UINT>>({{0, 0}, {W - 1, 0}, {0, H - 1}, {W - 1, H - 1}, {W / 2, H / 2}})) {
      CHECK("B14", (picture.At(x, y, 0) == 7.f) == (view == 0));
    }
  }

  // B1b: the game's shader through the pipeline events, view_share's patch of it, then the callbacks by hash.
  {
    constexpr char CODE[] = "Texture2D<float4> s_scene : register(t0); SamplerState s_linear : register(s0);"
                            "float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target {"
                            " const float4 colour = s_scene.Sample(s_linear, uv); return colour * colour.w; }";
    ComPtr<ID3DBlob> blob;
    D3DCompile(CODE, sizeof(CODE) - 1, nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, blob.GetAddressOf(), nullptr);
    reshade::api::shader_desc code = {.code = blob->GetBufferPointer(), .code_size = blob->GetBufferSize()};
    const uint32_t hash = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(code.code), code.code_size);
    twattila::view_share::internal::runtime.region_reads[hash].region_slots = 0b1;
    namespace action = renodx::utils::command_action;
    namespace pipeline = renodx::utils::pipeline;
    pipeline::internal::shared.RegisterModule();
    pipeline::internal::shared.data->track_shader_hashes = true;
    pipeline::internal::shared.data->on_create_callbacks.push_back(twattila::view_share::internal::OnCreatePipeline);
    pipeline::internal::shared.data->on_init_callbacks.push_back(action::internal::OnInitPipeline);
    action::Register(aa::internal::OnSceneRead, {.shader_hash = hash, .command_types = action::COMMAND_TYPE_DIRECT_DRAW}, &LUMA);
    const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &code};
    const void* game_code = code.code;
    const bool modified = pipeline::OnCreatePipeline(&mock_device, {0}, 1, &subobject);
    CHECK("B1b", modified && code.code != game_code
                     && renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(code.code), code.code_size) != hash);
    constexpr reshade::api::pipeline HANDLE_1B = {0x1B};
    pipeline::OnInitPipeline(&mock_device, {0}, 1, &subobject, HANDLE_1B);
    size_t callbacks = 0;
    action::internal::shared.data->registrations_by_pipeline_handle.if_contains(HANDLE_1B.handle, [&](const auto& entry) {
      for (const auto& [type, registrations] : entry.second.registrations_by_command_type) {
        if (type == action::COMMAND_TYPE_DRAW) callbacks += registrations.size();
      }
    });
    std::printf("  B1b: %zu draw callback(s) on the patched shader's pipeline\n", callbacks);
    CHECK("B1b", callbacks == 1);
  }

  // B2.
  for (const aa::Settings& settings : {half, native}) {
    cold();
    for (int index = 0; index < 5; ++index) frame(settings, wide_scene);
    const float share = (settings.render_scale == 1.f) ? 1.f : 0.5f;
    const size_t logged = log_lines.size();
    // The layer's texels, inside the render size's corner.
    const std::vector<HALF> layer(size_t{64} * 64 * 4, XMConvertFloatToHalf(5.f));
    const D3D11_BOX box = {.left = 800, .top = 400, .front = 0, .right = 864, .bottom = 464, .back = 1};
    const std::array<float, 4> black = {};
    const auto clear_scene = [&] { context->ClearRenderTargetView(wide_scene.rtv.Get(), black.data()); };
    const auto draw_layer = [&] {
      late_draw(wide_scene);
      context->UpdateSubresource(wide_scene.texture.Get(), 0, &box, layer.data(), 64 * 8, 0);
    };
    answer = Result::INPUT;
    // Into another target, and after the tone mapper: nothing.
    present(settings);
    sun_draw();
    game_viewport(FULL);
    read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
    late_draw(output);
    CHECK("B2", !runtime.objects.late_scene_draws);
    read(T00, wide_scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    late_draw(wide_scene);
    CHECK("B2", !runtime.objects.late_scene_draws && logged_since(logged, "after its first reader") == 0);
    // Frame n: after the first reader took it.
    size_t before = evaluations.size();
    present(settings);
    sun_draw();
    game_viewport(FULL);
    clear_scene();
    const Draw first = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
    draw_layer();
    read(T00, wide_scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    CHECK("B2", is_result(first) && evaluations.size() == before + 1 && logged_since(logged, "0x0124E91B") == 1);
    for (int index = 0; index < 3; ++index) {
      before = evaluations.size();
      present(settings);
      sun_draw();
      game_viewport(FULL);
      clear_scene();
      const Draw luma = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
      CHECK("B2", luma.evaluations == before && is_game(luma, wide_scene) && luma.share == 0.5f);
      game_viewport(FULL);
      CHECK("B2", Covers(BoundViewport(), UINT(float(W) * share), UINT(float(H) * share)));
      draw_layer();
      const Draw tone = read(T00, wide_scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
      CHECK("B2", tone.evaluations == before + 1 && is_result(tone) && evaluations.size() == before + 1 && Covers(tone.viewport, W, H));
      const Picture result = {Read(runtime.objects.result.Get(), 8)};
      CHECK("B2", result.At(820, 420, 1) == 5.f && result.At(700, 420, 1) == 0.f);
    }
    CHECK("B2", logged_since(logged, "after its first reader") == 1);
    answer = Result::VALUE;
    // Another device, then the test's again: at the first reader.
    ComPtr<ID3D11Device> second;
    D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, second.GetAddressOf(), nullptr, nullptr);
    CHECK("B2", second && aa::internal::PrepareDevice(second.Get()) && !runtime.objects.late_scene_draws);
    for (int index = 0; index < 5; ++index) frame(settings, wide_scene);
    before = evaluations.size();
    const auto [luma, tone] = frame(settings, wide_scene);
    CHECK("B2", luma.evaluations == before + 1 && is_result(luma) && is_result(tone));
  }

  // B4b.
  {
    aa::Settings balanced = half;
    balanced.render_scale = 0.58f;
    balanced.dlss_mode = bridge_ns::RENDER_SIZES_BALANCED;
    const auto size = [&] { return evaluations.empty() ? std::array<uint32_t, 2>{} : std::array<uint32_t, 2>{evaluations.back().width, evaluations.back().height}; };
    cold();
    size_t logged = log_lines.size();
    opening.store(true);
    for (int index = 0; index < 130; ++index) frame(balanced, scene);
    CHECK("B4b", bridge_ns::Opening() && evaluations.empty());
    opening.store(false);
    for (int poll = 0; poll < 100 && shared.render_sizes_known == 0; ++poll) Sleep(10);
    for (int index = 0; index < 4; ++index) frame(balanced, scene);
    CHECK("B4b", size() == NGX_SIZES[bridge_ns::RENDER_SIZES_BALANCED] && features() == 1 && logged_since(logged, "gave no render sizes") == 0);
    // No sizes, though answered.
    cold();
    logged = log_lines.size();
    sizes_given = false;
    for (int index = 0; index < 130; ++index) frame(balanced, scene);
    CHECK("B4b", size() == twattila::frame_history::AspectSize(W, H, 0.58f) && size_requests == 120 && logged_since(logged, "gave no render sizes") == 1);
    // Another display size.
    sizes_given = true;
    const Target small_scene = MakeTarget(SMALL_W, SMALL_H, DXGI_FORMAT_R11G11B10_FLOAT);
    const Target small_output = MakeTarget(SMALL_W, SMALL_H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    D3D11_TEXTURE2D_DESC small_depth_desc = depth_desc;
    small_depth_desc.Width = SMALL_W;
    small_depth_desc.Height = SMALL_H;
    ComPtr<ID3D11Texture2D> small_depth;
    ComPtr<ID3D11DepthStencilView> small_dsv;
    device->CreateTexture2D(&small_depth_desc, nullptr, small_depth.GetAddressOf());
    device->CreateDepthStencilView(small_depth.Get(), &dsv_desc, small_dsv.GetAddressOf());
    Clear(small_scene, SCENE);
    mock_device.back_buffer.texture.width = SMALL_W;
    mock_device.back_buffer.texture.height = SMALL_H;
    std::swap(dsv, small_dsv);
    evaluations.clear();
    for (int index = 0; index < 6; ++index) {
      present(balanced);
      sun_draw();
      read(T00, small_scene.srv.Get(), small_output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B4b", size() == SMALL_NGX_SIZES[bridge_ns::RENDER_SIZES_BALANCED] && size() != twattila::frame_history::AspectSize(SMALL_W, SMALL_H, 0.58f));
    mock_device.back_buffer.texture.width = W;
    mock_device.back_buffer.texture.height = H;
    std::swap(dsv, small_dsv);
  }

  // B8b: two textures in turn; frames 5 and 6 have no points draw, the game clears the one the tone mapper reads from 6 on.
  {
    aa::Settings k = half;
    k.dlaa_preset = 11;
    cold();
    runtime.logged_points = false;
    const size_t logged = log_lines.size();
    constexpr std::array<float, 2> CLEARED = {0.f, 8.f};
    for (uint32_t index = 0; index < 8; ++index) {
      present(k);
      sun_draw();
      game_viewport(FULL);
      read(LUMA, scene.srv.Get(), downsample.rtv.Get());
      if (index < 5) points_draw(index % 2, {0.f, 2.f});
      if (index == 5) context->UpdateSubresource(points[1].texture.Get(), 0, nullptr, CLEARED.data(), 8, 0);
      context->PSSetShaderResources(0, 1, points[(index < 6) ? (index + 1) % 2 : 1].srv.GetAddressOf());
      read(T00, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
      if (index == 5) CHECK("B8b", !evaluations.empty() && evaluations.back().exposure == 0.5f);
    }
    std::printf("  B8b: the exposure two frames after a cleared points texture %.4f (bar 0.1250)\n", evaluations.empty() ? 0.f : evaluations.back().exposure);
    CHECK("B8b", !evaluations.empty() && evaluations.back().exposure == 0.125f && logged_since(logged, "other black and white points") == 0);
  }

  // B16.
  {
    namespace generation = twattila::frame_generation;
    static std::array<float, 64> injection = {};
    auto& state = generation::internal::state;
    state.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
    state.pixel_code = __swap_chain_proxy_pixel_shader_dx11;
    state.hdr10_pixel_code = __fg_hdr10;
    state.injection = injection.data();
    state.injection_bytes = sizeof(injection);
    state.format = DXGI_FORMAT_R10G10B10A2_UNORM;
    const Target screen = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    for (const bool reconstruct : {false, true}) {
      cold();
      aa::Settings settings = half;
      settings.frame_generation = 2;
      settings.ray_reconstruction = reconstruct;
      for (int index = 0; index < 5; ++index) {
        const auto [luma, tone] = frame(settings, scene);
        const bool ran = runtime.upscaled_frame == runtime.frame;
        CHECK("B16", state.objects.target.Get() != output.texture.Get() && (!ran || (!state.hudless && !state.output_drawn)));
        // The game's pass after it (hdr_to_screen): its own draw callback's, into the target the presented frame comes from.
        context->OMSetRenderTargets(1, screen.rtv.GetAddressOf(), nullptr);
        aa::OnTonemapDrawn(&commands);
        CHECK("B16", !ran || (state.kept && state.output_drawn && state.objects.target.Get() == screen.texture.Get()));
        if (index == 4) CHECK("B16", ran && is_result(tone));
      }
    }
    state.format = DXGI_FORMAT_UNKNOWN;
    state.vertex_code = {};
    state.objects = {};
  }

  // B17.
  {
    odd_sizes = true;
    cold();
    aa::Settings balanced = half;
    balanced.render_scale = 0.58f;
    balanced.dlss_mode = bridge_ns::RENDER_SIZES_BALANCED;
    // The game's camera constants as it uploads them: a perspective at the display's size, turned and away from the origin.
    const auto camera_registers = [](float x, float width, float height) {
      std::array<float, (aa::internal::CAMERA_BYTES / 4)> registers = {};
      const auto row = [&registers](size_t index) { return registers.begin() + (index * 4); };
      const DirectX::XMMATRIX view = DirectX::XMMatrixLookToLH(DirectX::XMVectorSet(x, 23.f, -40.f, 1.f), DirectX::XMVectorSet(0.4f, -0.3f, 0.85f, 0.f),
                                                               DirectX::XMVectorSet(0.f, 1.f, 0.f, 0.f));
      const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(0.9f, 16.f / 9.f, 0.5f, 4000.f);
      const auto store = [&](size_t index, DirectX::FXMMATRIX matrix) {
        DirectX::XMFLOAT4X4 transposed;
        DirectX::XMStoreFloat4x4(&transposed, DirectX::XMMatrixTranspose(matrix));
        std::copy_n(&transposed.m[0][0], 16, row(index));
      };
      store(aa::internal::PROJECTION, projection);
      store(aa::internal::INVERSE_PROJECTION, DirectX::XMMatrixInverse(nullptr, projection));
      store(aa::internal::VIEW_PROJECTION, DirectX::XMMatrixMultiply(view, projection));
      store(aa::internal::INVERSE_VIEW_PROJECTION, DirectX::XMMatrixInverse(nullptr, DirectX::XMMatrixMultiply(view, projection)));
      std::copy_n(std::array<float, 4>{x, 23.f, -40.f, 1.f}.begin(), 4, row(0));
      std::copy_n(std::array<float, 4>{float(W), float(H), 1.f / float(W), 1.f / float(H)}.begin(), 4, row(aa::internal::SCREEN_SIZE));
      std::copy_n(std::array<float, 4>{width, height, 1.f / width, 1.f / height}.begin(), 4, row(aa::internal::VIEWPORT));
      return registers;
    };
    context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 0.9991f, 0);
    const auto worst_motion = [&](float moved) {
      for (int index = 0; index < 6; ++index) {
        present(balanced);
        runtime.uploads.clear();
        auto registers = camera_registers((index == 5) ? moved : 0.f, float(W), float(H));
        aa::internal::JitterCamera(camera.Get(), reinterpret_cast<std::byte*>(registers.data()));
        sun_draw();
        game_viewport(FULL);
        if (index == 5) {
          CHECK("B17", runtime.render_width == 2227 && runtime.render_height == 1253 && (runtime.jitter[0] != 0.f || runtime.jitter[1] != 0.f));
          // A half-size pass: its camera's viewport and the bound one.
          auto half_registers = camera_registers(0.f, float(W / 2), float(H / 2));
          CHECK("B17", aa::internal::JitterCamera(half_share.Get(), reinterpret_cast<std::byte*>(half_registers.data())));
          game_viewport({.Width = float(W / 2), .Height = float(H / 2), .MaxDepth = 1.f});
          const auto viewport = BoundViewport();
          CHECK("B17", Covers(viewport, 1113, 626) && half_registers[aa::internal::VIEWPORT * 4] == viewport.Width
                           && half_registers[(aa::internal::VIEWPORT * 4) + 1] == viewport.Height);
          game_viewport(FULL);
        }
        read(LUMA, scene.srv.Get(), downsample.rtv.Get());
        read(T00, scene.srv.Get(), output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      const std::vector<uint8_t> motion = Read(bridge.motion.texture.Get(), 4);
      float worst = 0.f;
      for (UINT y = 0; y < 1253; ++y) {
        for (UINT x = 0; x < 2227; ++x) {
          std::array<HALF, 2> value = {};
          std::memcpy(value.data(), motion.data() + (((size_t{y} * W) + x) * 4), 4);
          for (const HALF component : value) worst = std::max(worst, std::abs(XMConvertHalfToFloat(component)));
        }
      }
      return worst;
    };
    const float still = worst_motion(0.f);
    const float moved = worst_motion(0.1f);
    std::printf("  B17: 2227 x 1253: the worst motion of a still camera %.6f px (bar 0), of a moved one %.3f px\n", still, moved);
    CHECK("B17", still == 0.f && moved > 0.05f);
    odd_sizes = false;
    cold();
  }

  // R1.
  {
    namespace reflex = twattila::reflex::internal;
    const reshade::api::resource buffer = {reinterpret_cast<uint64_t>(camera.Get())};
    const auto* viewport = reinterpret_cast<const reshade::api::viewport*>(&FULL);
    const auto started_by = [&](auto&& call) {
      markers.clear();
      reflex::submission_waits.store(true);
      call();
      const bool started = markers == std::vector<uint32_t>{reflex::SIMULATION_END, reflex::RENDERSUBMIT_START};
      reflex::OnBindRenderTargets(&commands, 0, nullptr, {0});
      return started && markers.size() == 2;
    };
    {
      const std::unique_lock lock(reflex::state.mutex);
      reflex::state.running = true;
      reflex::state.set_latency_marker = NoteMarker;
      reflex::state.device = device;
    }
    CHECK("R1", started_by([&] { aa::internal::OnMapBufferRegion(&mock_device, buffer, 0, UINT64_MAX, reshade::api::map_access::write_discard, nullptr); }));
    CHECK("R1", started_by([&] { aa::internal::OnUpdateBufferRegion(&mock_device, nullptr, buffer, 0, UINT64_MAX); }));
    CHECK("R1", started_by([&] { aa::internal::OnCopyResource(&commands, {1}, {2}); }));
    namespace motion = twattila::object_motion::internal;
    CHECK("R1", started_by([&] { motion::OnMapTextureRegion(&mock_device, {1}, 0, nullptr, reshade::api::map_access::write_discard, nullptr); }));
    CHECK("R1", started_by([&] { motion::OnUpdateTextureRegion(&mock_device, {}, {1}, 0, nullptr); }));
    CHECK("R1", started_by([&] { aa::internal::OnBindViewports(&commands, 0, 1, viewport); }));
    CHECK("R1", started_by([&] { reflex::OnBindRenderTargets(&commands, 0, nullptr, {0}); }));
    CHECK("R1", !started_by([&] { aa::internal::OnMapBufferRegion(&other_device, buffer, 0, UINT64_MAX, reshade::api::map_access::write_discard, nullptr); }));
    const std::unique_lock lock(reflex::state.mutex);
    reflex::state.running = false;
    reflex::state.set_latency_marker = nullptr;
    reflex::state.device.Reset();
  }

  stop.store(true);
  helper.join();
  for (const std::string& line : log_lines) {
    if ((line.find("DLAA:") != std::string::npos) || (line.find("failed") != std::string::npos)) std::printf("  log: %s\n", line.c_str());
  }
  std::printf(failures == 0 ? "BEFORE TONE MAPPING: ALL PASSED\n" : "BEFORE TONE MAPPING: %d FAILED\n", failures);
  std::fflush(stdout);
  // The bridge's session is this process's own: nothing of it to end.
  TerminateProcess(GetCurrentProcess(), static_cast<UINT>(failures));
  return failures;
}
