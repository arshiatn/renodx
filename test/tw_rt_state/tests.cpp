// The ray tracing core's state on a D3D11 device with ReShade's command list mocked (S07, 12-19); each part fails on the
// code before it:
// 1. Reflections (R-2340a M1): the game's compute shader, t0-t1, u0-u1 and b0 are bound when the guides are written again
//    and after the request, which the helper refuses here (before: ours stayed bound).
// 2. The drawn list full (S6): MarkDrawn past RT_DRAWN meshes writes one line, whatever the frames (before: none).
// 3. The helper's ray tracing started again (R-330): the status line is due again; CONTROL: not after an idle release.
// 4. The lock order (N2): the sun draw asks the rays' mask without the screen-space shadows' lock, and the ambient draw
//    waits for that lock without the rays' (before: each held its own and took the other's), then binds its lighting
//    without the ambient cube.
// 5. A cut-out texture let go (N12): a new texture at its address is not cut out (before: it was); CONTROL: the noted one
//    is, and not after a loading screen.
// 6. The rows (N4, NR5, N3 of the joined review): Sprite Soldier and Far Tree Shadows on by default where tested, their
//    zeros saved under the default off cleared once, a saved On kept; CONTROLS: off where not tested, a saved On kept there
//    (RT/PT writes it), and a saved Off kept where the default was on already (before: both gone in every game). Check AO
//    Guides only with a host that writes the guides.
// 7. The Light Bounce's passes (sh_s1a R1): kept over a new size, made again with Directional Light Bounce. Directional's
//    passes refused by the device: Light Bounce off with it on (and not tried again), still there with it off.
// 8. The rays' AO (ATN: in place of the game's): the pass's target is the rays', not the product, also the frame after a
//    trace; two frames after it the game's AO stays and AmbientReplacedNow is false (before: 30 frames without any AO).
//    The rays' texture made again since the trace: the game's AO stays (before: white with nothing over it). A miss at the
//    pass, the last frame's AO standing in: the frame's first sun draw traces and has its sun visibility (before: no trace,
//    no sun shadow). The sun draws' combine with the default settings: the rays' AO, not the product.
// 9. A sun shader whose constant buffer has 104 registers (N5: the size token reads as dcl_temps) patches to a shader
//    that is made, its registers in its dcl_temps.
// 10. Dynamic draws past a full share (R-2372 M2): a host with a main_view test takes them out before their camera and depth are
//    read, and leaves the scene, step for step, as one without it (every draw goes the whole way): the frame's first draw marks
//    the main view, a new address space's chain goes on, a draw that fits is captured after them, and where cascades are
//    captured the last draw's camera is theirs. InstallScene says where that is: a scene shader with cascade_keep, or a host
//    whose own test finds the scene's draws. CONTROLS (run.ps1): each condition of the early return, and of that, left out.
// tests.exe [left_out: part 10 alone] [control: its difference must be found]; or cpu (R-2372: the left-out draws' CPU time, a number)
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <detours.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_cpu_clock.hpp"
#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/graphics_page.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace sss = twattila::screen_space_shadows;
namespace bounce = twattila::light_bounce;
namespace bridge_api = twattila::dlaa_bridge;
namespace page = twattila::graphics_page;
namespace action = renodx::utils::command_action;
using Setting = renodx::utils::settings::Setting;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Ray tracing state test";
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
static std::map<std::pair<std::string, std::string>, std::string> config;
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find({section, key});
  if (found == config.end()) {
    *size = 0;
    return false;
  }
  const size_t length = std::min(found->second.size(), (value != nullptr && *size > 0) ? *size - 1 : size_t{0});
  if (value != nullptr && *size > 0) {
    std::memcpy(value, found->second.data(), length);
    value[length] = '\0';
  }
  *size = (value != nullptr) ? length : found->second.size() + 1;
  return true;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  if (value == nullptr) {
    config.erase({section, key});
  } else {
    config[{section, key}] = value;
  }
}

static size_t Lines(const char* text) {
  return static_cast<size_t>(std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler message");
    return {};
  }
  return code;
}

// The render and the bridge here: 64 x 64.
constexpr UINT SIDE = 64;

static bridge_api::Texture MakeTexture(ID3D11Device* device, DXGI_FORMAT format, float value = 0.f) {
  const std::vector<float> texels(size_t{SIDE} * SIDE * 4, value);
  const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels.data(), SIDE * 16, 0};
  const bool filled = (format == DXGI_FORMAT_R32_FLOAT || format == DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge_api::Texture made;
  if (FAILED(device->CreateTexture2D(&desc, (filled ? &init : nullptr), &made.texture))) return {};
  device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
  device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
  return made;
}

// The compute bindings Reflections uses, by address.
struct Bound {
  std::array<void*, 6> objects = {};
  bool operator==(const Bound&) const = default;
};

static Bound ComputeBound(ID3D11DeviceContext* context) {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> uavs;
  ComPtr<ID3D11Buffer> constants;
  context->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
  context->CSGetConstantBuffers(0, 1, constants.GetAddressOf());
  for (UINT slot = 0; slot < 2; ++slot) {
    context->CSGetShaderResources(slot, 1, views[slot].GetAddressOf());
    context->CSGetUnorderedAccessViews(slot, 1, uavs[slot].GetAddressOf());
  }
  return {{shader.Get(), views[0].Get(), views[1].Get(), uavs[0].Get(), uavs[1].Get(), constants.Get()}};
}

static Bound bound_at_guides;
static uint32_t guides_rewritten = 0;

// Whether `mutex` is free for another thread.
template <typename Mutex>
static bool Free(Mutex* mutex) {
  bool taken = false;
  std::thread([&] {
    taken = mutex->try_lock();
    if (taken) mutex->unlock();
  }).join();
  return taken;
}

static uint32_t rays_asked = 0;
static bool free_at_rays = false;

// The first channel of `view`'s middle texel (R8_UNORM or RGBA16F); -1: not read.
static float Middle(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return -1.f;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return -1.f;
  context->CopyResource(staging.Get(), texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return -1.f;
  const auto* row = static_cast<const uint8_t*>(mapped.pData) + (size_t{desc.Height} / 2 * mapped.RowPitch);
  float value = -1.f;
  if (desc.Format == DXGI_FORMAT_R8_UNORM) {
    value = static_cast<float>(row[desc.Width / 2]) / 255.f;
  } else if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
    uint16_t half = 0;
    std::memcpy(&half, row + (size_t{desc.Width} / 2 * 8), sizeof(half));
    value = renodx::utils::float16::Decode(half);
  }
  context->Unmap(staging.Get(), 0);
  return value;
}

// The device's CreatePixelShader, refusing one shader's code (Detours; none refused while `refused_code` is null).
static const void* refused_code = nullptr;
static HRESULT(STDMETHODCALLTYPE* device_create_pixel_shader)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**) = nullptr;
static HRESULT STDMETHODCALLTYPE CreatePixelShaderOrRefuse(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage,
                                                           ID3D11PixelShader** shader) {
  if (refused_code != nullptr && code == refused_code) {
    if (shader != nullptr) *shader = nullptr;
    return E_OUTOFMEMORY;
  }
  return device_create_pixel_shader(device, code, size, linkage, shader);
}

// What part 10's draws left, step for step.
struct LeftOutRun {
  std::vector<std::array<uint64_t, 9>> steps;
  uint32_t cameras = 0;  // the host's camera asked for
};
static uint32_t cameras_asked = 0;
static float camera_shown = 0.f;
static bool main_view_shown = true;

static LeftOutRun RunLeftOut(ID3D11Device* device, ID3D11DeviceContext* immediate, mock::CommandList* cmd_list, bool main_view_test) {
  auto& runtime = core::internal::runtime;
  LeftOutRun run;
  cameras_asked = 0;
  core::internal::host = {.camera = [](ID3D11Buffer*, core::Camera* camera) {
                            ++cameras_asked;
                            camera->view_projection[0] = camera_shown;
                            return main_view_shown;
                          },
                          .render_size = [] { return std::array<UINT, 2>{SIDE, SIDE}; }};
  if (main_view_test) {
    core::internal::host.main_view = [](ID3D11DeviceContext*) { return main_view_shown; };
  }
  constexpr char VERTEX_SHADER[] = "float4 main(float4 position : POSITION) : SV_Position { return position; }";
  const auto code = Compile(VERTEX_SHADER, "vs_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  constexpr D3D11_INPUT_ELEMENT_DESC ELEMENT = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_shader);
  device->CreateInputLayout(&ELEMENT, 1, code->GetBufferPointer(), code->GetBufferSize(), &layout);
  const D3D11_BUFFER_DESC vertices_desc = {.ByteWidth = 65536, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> camera;
  device->CreateBuffer(&vertices_desc, nullptr, &vertices);
  device->CreateBuffer(&camera_desc, nullptr, &camera);
  const D3D11_TEXTURE2D_DESC depth_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  device->CreateTexture2D(&depth_desc, nullptr, &depth);
  device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view);
  constexpr UINT STRIDE = 16;
  constexpr UINT OFFSET = 0;
  immediate->ClearState();
  immediate->IASetInputLayout(layout.Get());
  immediate->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
  immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  immediate->VSSetShader(vertex_shader.Get(), nullptr, 0);
  immediate->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
  immediate->OMSetRenderTargets(0, nullptr, depth_view.Get());
  constexpr core::SceneShader SOLDIERS = {.hash = 0x5EED0010, .dynamic = true};
  {
    const std::unique_lock lock(runtime.mutex);
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    core::internal::game_code[SOLDIERS.hash].assign(bytes, bytes + code->GetBufferSize());
    core::internal::clip_captures = true;
    core::internal::cascade_captures = false;
    runtime.settings = {.sun_shadows = true};
    runtime.frame = 9000;
    runtime.main_view_frame = 0;
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.captured_vertices = 0;
    runtime.address_space_capture = true;
    runtime.address_space_trace = false;
    runtime.costs.left_out = 0;
  }
  // The room a frame has left: a draw of 3000 vertices is past it, one of 36 fits.
  const auto room = [&](UINT left) {
    const std::unique_lock lock(runtime.mutex);
    runtime.dynamic_vertices = core::internal::MAX_DYNAMIC_VERTICES - left;
  };
  float shown = 1.f;
  const auto draw = [&](UINT count, UINT first) {
    camera_shown = shown;
    shown += 1.f;
    action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = count, .instance_count = 1, .first_vertex = first}};
    core::internal::Capture(command, SOLDIERS);
    const std::unique_lock lock(runtime.mutex);
    run.steps.push_back({runtime.main_view_frame, runtime.captures.size(), runtime.captured_vertices, runtime.dynamic_vertices, runtime.captured_keys.size(),
                         uint64_t{runtime.address_space_capture}, uint64_t{runtime.address_space_trace}, runtime.costs.left_out,
                         // The camera is the cascades' alone.
                         (core::internal::cascade_captures ? static_cast<uint64_t>(runtime.main_view_projection[0]) : 0u)});
  };
  const auto next_frame = [&] {
    const std::unique_lock lock(runtime.mutex);
    ++runtime.frame;
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.captured_vertices = 0;
  };
  for (int frame = 0; frame < 2; ++frame) {
    room(100);
    draw(3000, 0);  // the frame's first: past the room, it still marks the main view (and carries the first frame's chain on)
    draw(3000, 3);
    draw(3000, 6);
    main_view_shown = false;
    draw(3000, 9);  // a small 3D view of the UI: neither captured nor counted
    main_view_shown = true;
    draw(36, 12);   // fits
    room(20);
    draw(3000, 15);
    {
      // A chain begun within the frame.
      const std::unique_lock lock(runtime.mutex);
      runtime.address_space_capture = true;
      runtime.address_space_trace = false;
    }
    draw(3000, 18);
    draw(3000, 21);
    next_frame();
  }
  core::internal::cascade_captures = true;
  room(100);
  draw(36, 24);
  room(20);
  draw(3000, 27);  // a cascade's draw after it takes this one's camera
  run.cameras = cameras_asked;
  core::internal::cascade_captures = false;
  next_frame();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.dynamic_vertices = 0;
    runtime.dynamic_triangles = 0;
    runtime.dynamic_clusters = 0;
    runtime.unit_vertices = 0;
    runtime.unit_triangles = 0;
    runtime.unit_clusters = 0;
    runtime.address_space_trace = false;
    runtime.settings = {};
    core::internal::game_code.erase(SOLDIERS.hash);
  }
  immediate->ClearState();
  return run;
}

// CPU (R-2372 M2; "cpu" alone, no bar): Capture's CPU time over 646 soldiers' draws a frame past the budget (the 12-20 stress
// replay's), with the TW host's own view and camera, in this header and (another exe) in the one before.
static void TimeLeftOut(ID3D11Device* device, ID3D11DeviceContext* immediate, mock::CommandList* cmd_list) {
  constexpr size_t DRAWS = 646;
  auto& runtime = core::internal::runtime;
  auto& aa = twattila::anti_aliasing::internal::runtime;
  const auto buffer = [device](UINT bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    ComPtr<ID3D11Buffer> made;
    device->CreateBuffer(&desc, nullptr, &made);
    return made;
  };
  const auto vertices = buffer(65536, D3D11_BIND_VERTEX_BUFFER);
  const auto indices = buffer(65536, D3D11_BIND_INDEX_BUFFER);
  const std::array cameras = {buffer(1024, D3D11_BIND_CONSTANT_BUFFER), buffer(1024, D3D11_BIND_CONSTANT_BUFFER)};
  const D3D11_TEXTURE2D_DESC depth_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  device->CreateTexture2D(&depth_desc, nullptr, &depth);
  device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view);
  constexpr UINT STRIDE = 28;
  constexpr UINT OFFSET = 0;
  constexpr D3D11_VIEWPORT VIEWPORT = {0.f, 0.f, SIDE, SIDE, 0.f, 1.f};
  immediate->ClearState();
  immediate->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
  immediate->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  immediate->VSSetConstantBuffers(0, 1, cameras[0].GetAddressOf());
  immediate->OMSetRenderTargets(0, nullptr, depth_view.Get());
  immediate->RSSetViewports(1, &VIEWPORT);
  twattila::frame_history::render_width.store(SIDE);
  twattila::frame_history::render_height.store(SIDE);
  {
    const std::unique_lock lock(aa.mutex);
    aa.uploads.clear();
    for (const auto& camera : cameras) {
      auto& upload = aa.uploads.emplace_back();
      upload.buffer = camera.Get();
      upload.camera.valid = true;
    }
  }
  core::internal::host = core::TW_HOST;
  constexpr core::SceneShader SOLDIERS = {.hash = 0x5EED0010, .dynamic = true};
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {.sun_shadows = true};
    runtime.dynamic_vertices = core::internal::MAX_DYNAMIC_VERTICES;
    runtime.address_space_capture = false;
  }
  const double ticks = tw_test::StartCpuClock();
  std::vector<double> times;
  for (int frame = 0; frame < 1200; ++frame) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.frame = 20000 + static_cast<uint64_t>(frame);
    }
    const uint64_t start = __rdtsc();
    for (size_t index = 0; index < DRAWS; ++index) {
      action::CommandContext<action::DrawIndexedArguments> command = {
          .cmd_list = cmd_list, .arguments = {.index_count = 3000, .instance_count = 40, .first_index = static_cast<uint32_t>(index)}};
      core::internal::Capture(command, SOLDIERS);
    }
    if (frame >= 200) times.push_back(static_cast<double>(__rdtsc() - start) / ticks);
  }
  const auto found = tw_test::Times(times);
  const std::unique_lock lock(runtime.mutex);
  std::printf("CPU (not a gate) %zu left-out draws a frame: Capture %.4f ms a frame median, %.4f least of %zu (counted %d, main view %d)\n", DRAWS, found.median, found.least,
              times.size(), runtime.costs.left_out != 0 ? 1 : 0, runtime.main_view_frame == runtime.frame ? 1 : 0);
}

int main(int argc, char** argv) {
  const bool left_out_alone = argc > 1 && std::strcmp(argv[1], "left_out") == 0;
  const bool control = argc > 2 && std::strcmp(argv[2], "control") == 0;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> immediate;
  const bool cpu_alone = argc > 1 && std::strcmp(argv[1], "cpu") == 0;
  CHECK(SUCCEEDED(cpu_alone ? tw_test::CreateNullDevice(&device, &immediate)
                            : D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &immediate)));
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = immediate;
  action::CommandContext<action::DrawArguments> draw = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};

  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  const auto shared = std::make_unique<bridge_api::Shared>();
  core::internal::host.guides_written = [] { return true; };
  core::internal::host.render_size = [] { return std::array<UINT, 2>{SIDE, SIDE}; };
  core::internal::host.camera = [](ID3D11Buffer*, core::Camera*) { return false; };
  {
    const std::unique_lock lock(runtime.mutex);
    CHECK(core::internal::PrepareDevice(device.Get()));
  }
  core::internal::active.store(true);
  bridge.width = SIDE;
  bridge.height = SIDE;

  if (cpu_alone) {
    bridge.ray_tracing = true;
    TimeLeftOut(device.Get(), immediate.Get(), &cmd_list);
    std::fflush(stdout);
    std::_Exit(0);
  }

  // 10. Draws past a full share.
  {
    const auto host = core::internal::host;
    const bool clip_captures = core::internal::clip_captures;
    const bool ray_tracing = std::exchange(bridge.ray_tracing, true);
    const auto installed_cascades = [](std::span<const uint8_t> cascade_keep, bool (*scene_draw)(ID3D11DeviceContext*, core::SceneShader*)) {
      const std::array shaders = {core::SceneShader{.hash = 0x5EED0011}, core::SceneShader{.hash = 0x5EED0012, .cascade_keep = cascade_keep}};
      core::InstallScene(shaders, {.scene_draw = scene_draw});
      core::UninstallScene();
      return std::exchange(core::internal::cascade_captures, false);
    };
    constexpr std::array<uint8_t, 4> KEEP = {};
    const bool cascades_known = !installed_cascades({}, nullptr) && installed_cascades(KEEP, nullptr)
                                && installed_cascades({}, [](ID3D11DeviceContext*, core::SceneShader*) { return false; });
    const LeftOutRun whole = RunLeftOut(device.Get(), immediate.Get(), &cmd_list, false);
    const LeftOutRun early = RunLeftOut(device.Get(), immediate.Get(), &cmd_list, true);
    core::internal::host = host;
    core::internal::clip_captures = clip_captures;
    bridge.ray_tracing = ray_tracing;
    size_t differ = 0;
    uint64_t digest = 14695981039346656037ull;
    for (size_t step = 0; step < whole.steps.size(); ++step) {
      differ += (whole.steps[step] != early.steps[step] ? 1u : 0u);
      for (const uint64_t value : early.steps[step]) digest = (digest ^ value) * 1099511628211ull;
    }
    const auto& after_first = early.steps.front();
    const auto& after_fitting = early.steps[4];
    const bool good = cascades_known && differ == 0 && after_first[0] == 9000 && after_first[1] == 0 && after_first[5] == 0 && after_first[7] == 3000 && after_fitting[1] == 1;
    std::printf("10 %zu draws round a full share: %zu steps leave another scene than with every draw's camera and depth read (digest 0x%016llX); cameras read %u against "
                "%u; InstallScene's cascades %s\n",
                early.steps.size(), differ, static_cast<unsigned long long>(digest), early.cameras, whole.cameras, (cascades_known ? "right" : "wrong"));
    if (control) {
      CHECK(!good);
      return 0;
    }
    CHECK(good && early.cameras + 6 <= whole.cameras);
    if (left_out_alone) return 0;
  }

  // 1. The game's compute bindings round Reflections.
  {
    const auto game_code = Compile("RWTexture2D<float4> a : register(u0); RWTexture2D<float4> b : register(u1); Texture2D<float4> c : register(t0);\n"
                                   "Texture2D<float4> d : register(t1); cbuffer e : register(b0) { float4 f; }\n"
                                   "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) { a[id.xy] = c[id.xy] + f; b[id.xy] = d[id.xy]; }",
                                   "cs_5_0");
    const auto copy_code = Compile("Texture2D<float4> c : register(t0); RWTexture2D<float3> a : register(u0); cbuffer e : register(b0) { uint4 f; }\n"
                                   "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) { if (all(id.xy < f.xy)) a[id.xy] = c[id.xy].rgb; }",
                                   "cs_5_0");
    CHECK(game_code && copy_code);
    ComPtr<ID3D11ComputeShader> game_shader;
    CHECK(SUCCEEDED(device->CreateComputeShader(game_code->GetBufferPointer(), game_code->GetBufferSize(), nullptr, &game_shader)));
    const std::array game_textures = {MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT), MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT),
                                      MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT), MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT)};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> game_constants;
    CHECK(SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, &game_constants)));
    const D3D11_TEXTURE2D_DESC depth_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R32_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT,
                                             D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, 0, 0};
    D3D11_SHADER_RESOURCE_VIEW_DESC depth_view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
    depth_view_desc.Texture2D.MipLevels = 1;
    ComPtr<ID3D11Texture2D> depth;
    ComPtr<ID3D11ShaderResourceView> depth_view;
    CHECK(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, &depth)));
    CHECK(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), &depth_view_desc, &depth_view)));
    const auto light = MakeTexture(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.rt_positions = MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.rt_sun = MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.rt_light = MakeTexture(device.Get(), DXGI_FORMAT_R11G11B10_FLOAT);
    bridge.rt_reflection = MakeTexture(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
    CHECK(bridge.rt_positions.uav && bridge.rt_sun.uav && bridge.rt_light.uav && bridge.rt_reflection.texture && light.srv);
    core::internal::host.light_copy = {static_cast<const uint8_t*>(copy_code->GetBufferPointer()), copy_code->GetBufferSize()};
    core::internal::host.rewrite_guides = [](ID3D11DeviceContext* native) {
      bound_at_guides = ComputeBound(native);
      ++guides_rewritten;
    };
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.settings = {};
      runtime.settings.reflections = true;
      runtime.settings.water_reflections = true;
      runtime.frame = 10;
      runtime.traced_frame = 10;
      runtime.traced_size = {SIDE, SIDE};
      runtime.positions.size[0] = SIDE;
      runtime.positions.size[1] = SIDE;
    }
    bridge.failed = true;  // every request refused
    immediate->CSSetShader(game_shader.Get(), nullptr, 0);
    const std::array<ID3D11ShaderResourceView*, 2> views = {game_textures[0].srv.Get(), game_textures[1].srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 2> uavs = {game_textures[2].uav.Get(), game_textures[3].uav.Get()};
    immediate->CSSetShaderResources(0, 2, views.data());
    immediate->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
    immediate->CSSetConstantBuffers(0, 1, game_constants.GetAddressOf());
    const Bound game = ComputeBound(immediate.Get());
    CHECK(std::ranges::none_of(game.objects, [](const void* object) { return object == nullptr; }));
    const auto traced = core::Reflections(immediate.Get(), depth_view.Get(), light.srv.Get());
    CHECK(traced[0] == nullptr && traced[1] == nullptr);
    CHECK(guides_rewritten == 1);
    const Bound after = ComputeBound(immediate.Get());
    std::printf("1 the game's compute bindings: %s at the guides, %s after a refused request\n", (bound_at_guides == game) ? "back" : "OURS",
                (after == game) ? "back" : "OURS");
    CHECK(bound_at_guides == game && after == game);
    immediate->ClearState();
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {};
  }

  // 2. More meshes than the helper is told of.
  {
    {
      const std::unique_lock lock(runtime.mutex);
      for (uint64_t key = 1; key <= 4; ++key) runtime.known[key] = {};
      runtime.drawn.assign(bridge_api::RT_DRAWN - 1, 99u);
    }
    for (uint64_t frame = 20; frame < 23; ++frame) {
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.frame = frame;
      }
      for (uint64_t key = 1; key <= 4; ++key) CHECK(core::MarkDrawn(key));
    }
    const size_t lines = Lines("meshes drawn in one frame");
    std::printf("2 the drawn list at %zu of %u, lines %zu\n", runtime.drawn.size(), bridge_api::RT_DRAWN, lines);
    CHECK(runtime.drawn.size() == bridge_api::RT_DRAWN && lines == 1);
    const std::unique_lock lock(runtime.mutex);
    runtime.drawn.clear();
    runtime.known.clear();
  }

  // 3. The helper's ray tracing started again.
  {
    bridge.shared = shared.get();
    core::Settings settings;
    settings.sun_shadows = true;
    core::Update(settings);
    const auto status_due = [&](uint64_t last_trace) {
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.status_log_time = 0;
        runtime.status_line_without_helper = false;
        runtime.traced_tick = last_trace;
      }
      ++shared->rt_device;
      core::Update(settings);
      return runtime.status_log_time > GetTickCount64();
    };
    const bool restarted = status_due(GetTickCount64());
    const bool idle = status_due(GetTickCount64() - core::internal::HELPER_IDLE_RELEASE_MS - 1000);
    std::printf("3 the status line due again: %d after a restart, %d after an idle release\n", restarted ? 1 : 0, idle ? 1 : 0);
    CHECK(restarted && !idle);
    CHECK(Lines("the helper started again") == 1);
  }

  // 4. The two modules' locks.
  {
    constexpr uint32_t SUN_SHADER = 0x5EED0001;
    const bounce::SunDraw sun_draw = {.shader_hash = SUN_SHADER};
    const auto depth = MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, 0.5f);
    {
      const std::unique_lock lock(sss::internal::runtime.mutex);
      sss::internal::runtime.patched[SUN_SHADER] = {1};
      sss::internal::runtime.display_width = SIDE;
      sss::internal::runtime.display_height = SIDE;
    }
    sss::internal::extra_occlusion = [](ID3D11DeviceContext*, ID3D11ShaderResourceView*) -> ID3D11ShaderResourceView* {
      ++rays_asked;
      free_at_rays = Free(&sss::internal::runtime.mutex);
      return nullptr;
    };
    immediate->PSSetShaderResources(sun_draw.gbuffer_slot + 3, 1, depth.srv.GetAddressOf());
    draw.callback_data = &sun_draw;
    sss::OnSunDraw.template operator()<bounce::SunDraw>(draw);
    CHECK(rays_asked == 1);

    {
      const std::unique_lock lock(runtime.mutex);
      runtime.paths_replace = true;
    }
    // The draw's lighting constants, with room for the ambient cube (at their start here).
    const D3D11_BUFFER_DESC lighting_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> lighting;
    CHECK(SUCCEEDED(device->CreateBuffer(&lighting_desc, nullptr, &lighting)));
    immediate->PSSetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
    bool free_at_shadows = false;
    bool waited = false;
    {
      std::atomic_bool returned = false;
      std::unique_lock held(sss::internal::runtime.mutex);
      std::thread ambient([&] {
        core::OnPathAmbientDraw.template operator()<bounce::SunDraw>(draw);
        returned.store(true);
      });
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      waited = !returned.load();
      free_at_shadows = runtime.mutex.try_lock();
      if (free_at_shadows) runtime.mutex.unlock();
      held.unlock();
      ambient.join();
    }
    ComPtr<ID3D11Buffer> bound_lighting;
    immediate->PSGetConstantBuffers(sun_draw.lighting_slot, 1, &bound_lighting);
    const bool cube_out = bound_lighting && bound_lighting != lighting && bound_lighting == runtime.objects.ambient_lighting;
    std::printf("4 the other module asked without the own lock: %d by the sun draw, %d by the ambient draw (it waited %d, the cube out after it %d)\n",
                free_at_rays ? 1 : 0, free_at_shadows ? 1 : 0, waited ? 1 : 0, cube_out ? 1 : 0);
    CHECK(free_at_rays && free_at_shadows && waited && cube_out);
    sss::internal::extra_occlusion = nullptr;
    draw.callback_data = nullptr;
    immediate->ClearState();
    const std::unique_lock lock(runtime.mutex);
    runtime.paths_replace = false;
    runtime.ambient_game_lighting.Reset();
    runtime.ambient_off_source.Reset();
  }

  // 5. The shadow pass's cut-out textures.
  {
    const D3D11_TEXTURE2D_DESC desc = {4, 4, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const auto note = [&](ID3D11Texture2D* texture) {
      ComPtr<ID3D11ShaderResourceView> view;
      device->CreateShaderResourceView(texture, nullptr, &view);
      immediate->PSSetShaderResources(0, 1, view.GetAddressOf());
      core::OnCutOutShadowDraw(draw);
      ID3D11ShaderResourceView* const none = nullptr;
      immediate->PSSetShaderResources(0, 1, &none);
    };
    ComPtr<ID3D11Texture2D> texture;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)));
    CHECK(!core::internal::CutOutTexture(texture.Get()));
    note(texture.Get());
    CHECK(core::internal::CutOutTexture(texture.Get()));
    {
      const std::unique_lock lock(runtime.mutex);
      const D3D11_BUFFER_DESC counts_desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
      CHECK(SUCCEEDED(device->CreateBuffer(&counts_desc, nullptr, &runtime.objects.indirect_probe_source)));
      core::internal::ForgetScene();
      CHECK(!runtime.objects.indirect_probe_source);  // the game's buffer let go with the scene
    }
    CHECK(!core::internal::CutOutTexture(texture.Get()));
    // Let go: new textures until one takes its address.
    uint32_t reused = 0;
    uint32_t cut_out = 0;
    for (uint32_t round = 0; round < 64; ++round) {
      CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.ReleaseAndGetAddressOf())));
      note(texture.Get());
      const ID3D11Texture2D* const address = texture.Get();
      texture.Reset();
      immediate->ClearState();
      immediate->Flush();
      std::vector<ComPtr<ID3D11Texture2D>> later(16);
      for (auto& next : later) {
        CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &next)));
        if (next.Get() != address) continue;
        ++reused;
        cut_out += (core::internal::CutOutTexture(next.Get()) ? 1 : 0);
      }
    }
    std::printf("5 a cut-out texture's address taken by a new texture %u times, taken for cut out %u times\n", reused, cut_out);
    CHECK(reused != 0 && cut_out == 0);
  }

  // 6. The rows.
  {
    // `on_already`: a host that raises the rows' defaults before the page (Warhammer III).
    const auto rows = [](page::Bindings bindings, bool on_already = false) {
      static twattila::feature_settings::AaSliders aa = {};
      static twattila::feature_settings::SssSliders shadows = {};
      static core::Sliders rt = {};
      static float ssao_mode = 1.f;
      static float strength = 1.f;
      static float hierarchical = 0.f;
      std::vector<Setting*> settings;
      twattila::feature_settings::AppendSss(&settings, &shadows);
      twattila::feature_settings::AppendAa(&settings, &aa, true, true);
      core::AppendSettings(&settings, &rt, &aa, true, true, twattila::feature_settings::AA_SECTION, &strength);
      bindings.aa = &aa;
      bindings.sss = &shadows;
      bindings.rt = &rt;
      bindings.ssao_mode = &ssao_mode;
      bindings.light_bounce_strength = &strength;
      bindings.ssr_hierarchical = &hierarchical;
      bindings.every_row = false;
      if (on_already) page::SetRaysPresetDefaults(&settings);
      page::Apply(&settings, bindings);
      return settings;
    };
    const auto default_of = [](const std::vector<Setting*>& settings, const char* key) {
      const auto found = std::ranges::find_if(settings, [&](const Setting* setting) { return setting->key == key; });
      return found == settings.end() ? -1.f : (*found)->default_value;
    };
    const std::string preset = renodx::utils::settings::global_name + "-preset1";
    config[{preset, "RayTracedSpriteShadows"}] = "0";
    config[{preset, "RayTracedFarTreeShadows"}] = "0";
    const auto tested = rows({});
    const bool cleared = !config.contains({preset, "RayTracedSpriteShadows"}) && !config.contains({preset, "RayTracedFarTreeShadows"});
    config[{preset, "RayTracedSpriteShadows"}] = "0";
    rows({});
    const bool kept = config.contains({preset, "RayTracedSpriteShadows"});
    const auto untested = rows({.far_cards_tested = false});
    const std::array defaults = {default_of(tested, "RayTracedSpriteShadows"), default_of(tested, "RayTracedFarTreeShadows"),
                                 default_of(untested, "RayTracedSpriteShadows"), default_of(untested, "RayTracedFarTreeShadows")};
    std::printf("6 Sprite Soldier / Far Tree Shadows' default: %g / %g tested, %g / %g not; the old zeros %s once, a later one %s\n", defaults[0],
                defaults[1], defaults[2], defaults[3], cleared ? "cleared" : "LEFT", kept ? "kept" : "CLEARED");
    CHECK(defaults == (std::array{1.f, 1.f, 0.f, 0.f}) && cleared && kept);

    // A player's choice: each case a game of its own (nothing of the page's in its ini yet), both rows saved as `saved`.
    // Which of the two are still there after the page: the sprites' (1) and the far trees' (2).
    const auto rows_kept = [&](const char* saved, page::Bindings bindings, bool on_already) {
      config.clear();
      for (const char* key : {"RayTracedSpriteShadows", "RayTracedFarTreeShadows"}) config[{preset, key}] = saved;
      rows(bindings, on_already);
      return (config.contains({preset, "RayTracedSpriteShadows"}) ? 1 : 0) + (config.contains({preset, "RayTracedFarTreeShadows"}) ? 2 : 0);
    };
    const std::array choices = {rows_kept("1", {.far_cards_tested = false}, false), rows_kept("0", {}, true), rows_kept("1", {}, false),
                                rows_kept("0", {.sprites_tested = false}, false), rows_kept("0", {}, false)};
    std::printf("6 saved rows kept (1 sprites, 2 far trees): On where not tested %d, Off where the default was on already %d, On where tested %d; "
                "Off with the sprites not tested %d, Off where tested %d\n",
                choices[0], choices[1], choices[2], choices[3], choices[4]);
    CHECK(choices == (std::array{3, 3, 3, 1, 0}));
    config.clear();

    core::Sliders sliders;
    twattila::feature_settings::AaSliders aa = {};
    std::vector<Setting*> own;
    core::AppendSettings(&own, &sliders, &aa, false, true);
    const auto check = std::ranges::find_if(own, [](const Setting* setting) { return setting->label == "Check AO Guides (One Frame)"; });
    CHECK(check != own.end() && (*check)->is_visible);
    core::internal::host.trace_guides = nullptr;
    const bool without = (*check)->is_visible();
    core::internal::host.trace_guides = [](ID3D11DeviceContext*, ID3D11ShaderResourceView*) {};
    const bool with = (*check)->is_visible();
    core::internal::host.trace_guides = nullptr;
    std::printf("6 Check AO Guides shown: %d without the host's guides, %d with; the sliders' start %g / %g, their rows' default\n", without ? 1 : 0,
                with ? 1 : 0, sliders.sprite_shadows, sliders.far_tree_shadows);
    CHECK(!without && with);
    CHECK(default_of(own, "RayTracedSpriteShadows") == sliders.sprite_shadows && default_of(own, "RayTracedFarTreeShadows") == sliders.far_tree_shadows);
  }

  // 7. The Light Bounce's passes.
  {
    auto& objects = bounce::internal::runtime.objects;
    D3D11_TEXTURE2D_DESC light = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R11G11B10_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const auto prepare = [&](bool directional) { return bounce::internal::Prepare(immediate.Get(), device.Get(), light, light.Format, 2, directional); };
    const auto passes = [&] {
      return std::array<ComPtr<ID3D11PixelShader>, 8>{objects.prepare, objects.prepare_msaa, objects.trace,      objects.resolve,
                                                      objects.denoise, objects.apply,        objects.apply_msaa, objects.apply_msaa_pixel};
    };
    CHECK(prepare(false));
    const auto first = passes();
    light.Width = SIDE * 2;
    CHECK(prepare(false));
    const bool kept = passes() == first && objects.light_desc.Width == SIDE * 2;
    CHECK(prepare(true));
    const auto directional = passes();
    const bool made_again = directional[0] != first[0] && directional[4] != first[4];
    std::printf("7 the Light Bounce's passes: %s over a new size, %s with Directional Light Bounce\n", kept ? "kept" : "MADE AGAIN",
                made_again ? "made again" : "KEPT");
    CHECK(kept && made_again);

    // Directional's trace refused: the first build of its passes after the other kind's.
    CHECK(prepare(false));
    device_create_pixel_shader = reinterpret_cast<decltype(device_create_pixel_shader)>((*reinterpret_cast<void***>(device.Get()))[15]);
    const auto detour = [](bool attach) {
      DetourTransactionBegin();
      DetourUpdateThread(GetCurrentThread());
      if (attach) {
        DetourAttach(reinterpret_cast<void**>(&device_create_pixel_shader), reinterpret_cast<void*>(CreatePixelShaderOrRefuse));
      } else {
        DetourDetach(reinterpret_cast<void**>(&device_create_pixel_shader), reinterpret_cast<void*>(CreatePixelShaderOrRefuse));
      }
      return DetourTransactionCommit() == NO_ERROR;
    };
    CHECK(detour(true));
    refused_code = bounce::internal::DIRECTIONAL_PASSES.trace.data();
    const bool refused = !prepare(true);
    refused_code = nullptr;
    const bool other_kind = prepare(false);
    const bool again = prepare(true);
    const size_t lines = Lines("could not create its passes (Directional Light Bounce on)");
    CHECK(detour(false));
    std::printf("7 Directional's passes refused: %s with it on, %s with it off, %s with it on again, lines %zu\n", refused ? "off" : "ON", other_kind ? "on" : "OFF",
                again ? "ON" : "off", lines);
    CHECK(refused && other_kind && !again && lines == 1);
  }

  // 8. The rays' AO over the pass's target.
  {
    const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> target_view;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
    CHECK(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &target_view)));
    bridge.rt_ambient = MakeTexture(device.Get(), DXGI_FORMAT_R32_FLOAT, 0.5f);
    const auto earlier_ambient = MakeTexture(device.Get(), DXGI_FORMAT_R32_FLOAT, 0.5f);
    CHECK(bridge.rt_ambient.srv && earlier_ambient.srv);
    const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(SIDE), static_cast<float>(SIDE), 0.f, 1.f};
    // The target after the pass's hook: cleared to 0.4 (the game's AO), the rays' 0.5 traced `age` frames ago into `traced`.
    const auto after_pass = [&](uint64_t age, const bridge_api::Texture& traced) {
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.settings = {};
        runtime.settings.ambient_occlusion = true;
        runtime.frame = 100;
        runtime.traced_frame = 100 - age;
        runtime.traced_size = {SIDE, SIDE};
        runtime.objects.traced_ambient = traced.srv;
      }
      constexpr std::array<float, 4> GAME_AO = {0.4f, 0.4f, 0.4f, 0.4f};
      immediate->ClearRenderTargetView(target_view.Get(), GAME_AO.data());
      immediate->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
      immediate->RSSetViewports(1, &viewport);
      const auto result = core::OnAmbientOcclusionDraw.template operator()<void>(draw);
      if (result.post_callback != nullptr) result.post_callback(draw, result.post_data);
      return Middle(device.Get(), immediate.Get(), target_view.Get());
    };
    const std::array ao = {after_pass(0, bridge.rt_ambient), after_pass(1, bridge.rt_ambient), after_pass(2, bridge.rt_ambient)};
    const bool replaced_late = core::internal::AmbientReplacedNow();
    std::printf("8 the game's AO 0.4, the rays' 0.5: the target %.3f in the trace's frame, %.3f the next, %.3f two later (AmbientReplacedNow %d there)\n",
                ao[0], ao[1], ao[2], replaced_late ? 1 : 0);
    const auto near_to = [](float value, float expected) { return std::abs(value - expected) < 0.003f; };
    CHECK(near_to(ao[0], 0.5f) && near_to(ao[1], 0.5f) && near_to(ao[2], 0.4f) && !replaced_late);
    const float made_again = after_pass(1, earlier_ambient);
    const bool replaced_again = core::internal::AmbientReplacedNow();
    std::printf("8 the rays' texture made again since the last frame's trace: the target %.3f, AmbientReplacedNow %d\n", made_again,
                replaced_again ? 1 : 0);
    CHECK(near_to(made_again, 0.4f) && !replaced_again);
    immediate->ClearState();

    // The sun draw after a pass that missed (no depth bound there), the last frame's AO in its target. The stand-in helper
    // answers each request as run.
    constexpr UINT AO_SLOT = 5;
    const bounce::SunDraw sun_draw = {.shader_hash = 0x5EED0002, .ao_slot = AO_SLOT};
    const auto depth = MakeTexture(device.Get(), DXGI_FORMAT_R32_FLOAT, 0.5f);
    const auto game_ao = MakeTexture(device.Get(), DXGI_FORMAT_R32_FLOAT, 0.4f);
    bridge.rt_visibility = MakeTexture(device.Get(), DXGI_FORMAT_R32_FLOAT, 0.25f);
    bridge.rt_vertices = MakeTexture(device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT);
    const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> camera;
    CHECK(depth.srv && game_ao.srv && bridge.rt_visibility.srv && SUCCEEDED(device->CreateBuffer(&camera_desc, nullptr, &camera)));
    core::internal::host.camera = [](ID3D11Buffer* buffer, core::Camera* main) {
      for (size_t axis = 0; axis < 4; ++axis) {
        main->view_projection[axis * 5] = 1.f;
        main->inverse_view_projection[axis * 5] = 1.f;
      }
      return buffer != nullptr;
    };
    ComPtr<ID3D11Device5> device5;
    CHECK(SUCCEEDED(device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
    shared->ready = 1;
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.ray_tracing = true;
    bridge.failed = false;
    std::atomic_bool helper_stop = false;
    std::thread helper([&] {
      while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
        shared->evaluated = 1;
        shared->done_value = shared->value;
        SetEvent(bridge.done);
      }
    });
    const auto sun_draws = [&] {
      immediate->PSSetShaderResources(sun_draw.gbuffer_slot + 3, 1, depth.srv.GetAddressOf());
      immediate->PSSetShaderResources(AO_SLOT, 1, game_ao.srv.GetAddressOf());
      immediate->PSSetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
      draw.callback_data = &sun_draw;
      core::OnSunDraw.template operator()<bounce::SunDraw>(draw);
      draw.callback_data = nullptr;
    };
    const float stands_in = after_pass(1, bridge.rt_ambient);
    const bool missed = runtime.traced_frame != runtime.frame && runtime.ambient_frame == runtime.frame;
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.settings.sun_shadows = true;
    }
    sun_draws();
    const bool traced = runtime.traced_frame == runtime.frame;
    ID3D11ShaderResourceView* const sun = core::Occlusion(immediate.Get(), nullptr);
    const float shadow = (sun != nullptr) ? Middle(device.Get(), immediate.Get(), sun) : -1.f;
    // The combine: the frame traced, no pass took the rays' AO.
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.settings = {};
      runtime.settings.ambient_occlusion = true;
      runtime.ambient_frame = UINT64_MAX;
    }
    sun_draws();
    ComPtr<ID3D11ShaderResourceView> bound_ao;
    immediate->PSGetShaderResources(AO_SLOT, 1, &bound_ao);
    const bool combined = bound_ao && bound_ao == runtime.objects.combined_srv;
    const float combined_ao = combined ? Middle(device.Get(), immediate.Get(), bound_ao.Get()) : -1.f;
    // A frame whose first request the helper refuses, its next sun draw with the helper answering again; then the next frame.
    std::array<bool, 2> traced_after_refusal = {};
    for (bool& traced_now : traced_after_refusal) {
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.settings = {};
        runtime.settings.sun_shadows = true;
        ++runtime.frame;
      }
      if (&traced_now == traced_after_refusal.data()) {
        bridge.failed = true;
        sun_draws();
        bridge.failed = false;
      }
      sun_draws();
      traced_now = runtime.traced_frame == runtime.frame;
    }
    helper_stop.store(true);
    SetEvent(bridge.request);
    helper.join();
    std::printf("8 a miss at the pass: the target %.3f, the sun draw traced %d, its shadow %.3f (1 - the rays' 0.25)\n"
                "8 the sun draws' combine of the game's AO 0.4 and the rays' 0.5: %.3f\n",
                stands_in, traced ? 1 : 0, shadow, combined_ao);
    CHECK(near_to(stands_in, 0.5f) && missed && traced && near_to(shadow, 0.75f));
    CHECK(combined && near_to(combined_ao, 0.5f));
    std::printf("8 a sun draw after a refused request of its frame: traced %d (bar 0: the captures went with the request); CONTROL the next frame: %d\n",
                traced_after_refusal[0] ? 1 : 0, traced_after_refusal[1] ? 1 : 0);
    CHECK(!traced_after_refusal[0] && traced_after_refusal[1]);
    for (HANDLE* handle : {&bridge.request, &bridge.done, &bridge.process}) CloseHandle(std::exchange(*handle, nullptr));
    bridge.fence.Reset();
    bridge.ray_tracing = false;
    bridge.failed = true;
    immediate->ClearState();
  }

  // 9. A sun shader with 104 constant registers.
  {
    const auto code = Compile("cbuffer lighting_VS_PS : register(b2) { float4 lighting[104]; }\n"
                              "Texture2D<float> t_shadow : register(t4);\n"
                              "float4 main(float4 position : SV_Position) : SV_Target {\n"
                              "  const float shadow = t_shadow.Load(int3(position.xy, 0));\n"
                              "  return float4(lighting[1].rgb * shadow + lighting[103].rgb, 1.f);\n"
                              "}",
                              "ps_5_0");
    CHECK(code);
    const auto patched = sss::internal::Patch({static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()});
    CHECK(!patched.empty());
    ComPtr<ID3DBlob> listing;
    CHECK(SUCCEEDED(D3DDisassemble(patched.data(), patched.size(), 0, nullptr, &listing)));
    const std::string text(static_cast<const char*>(listing->GetBufferPointer()), listing->GetBufferSize());
    const size_t declared_at = text.find("dcl_temps ");
    CHECK(declared_at != std::string::npos && text.find("[104]") != std::string::npos);
    const int declared = std::atoi(text.c_str() + declared_at + 10);
    int highest = 0;
    for (size_t at = text.find(" r"); at != std::string::npos; at = text.find(" r", at + 1)) {
      if (std::isdigit(static_cast<unsigned char>(text[at + 2])) != 0) highest = std::max(highest, std::atoi(text.c_str() + at + 2));
    }
    ComPtr<ID3D11PixelShader> shader;
    const HRESULT made = device->CreatePixelShader(patched.data(), patched.size(), nullptr, &shader);
    std::printf("9 a 104-register sun shader patched: dcl_temps %d, the highest register r%d, made 0x%08lX\n", declared, highest,
                static_cast<unsigned long>(made));
    CHECK(highest < declared && SUCCEEDED(made));
  }

  // Nothing of the test's left for the modules' statics to let go after the device.
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.objects = {};
    runtime.game_ao.Reset();
  }
  bounce::internal::runtime.objects = {};
  bridge.shared = nullptr;
  for (auto* texture : {&bridge.rt_positions, &bridge.rt_sun, &bridge.rt_light, &bridge.rt_reflection, &bridge.rt_ambient, &bridge.rt_visibility,
                        &bridge.rt_vertices}) {
    *texture = {};
  }
  std::printf("tw_rt_state: ok\n");
  return 0;
}
