// The ray tracing core's state on a D3D11 device with ReShade's command list mocked (S07, 12-19); each part fails on the
// code before it:
// 1. Reflections (R-2340a M1): the game's compute shader, t0-t1, u0-u1 and b0 are bound when the guides are written again
//    and after the request, which the helper refuses here (before: ours stayed bound).
// 2. The drawn list full (S6): MarkDrawn past RT_DRAWN meshes writes one line, whatever the frames (before: none).
// 3. The helper's ray tracing started again (R-330): the status line is due again; CONTROL: not after an idle release.
// 4. The lock order (N2): the sun draw asks the rays' mask without the screen-space shadows' lock, and the ambient draw
//    waits for that lock without the rays' (before: each held its own and took the other's), then binds its lighting
//    without the ambient cube. And that lighting's copies (rt_scene.hpp LightingWithout): without the cube, without the environment's
//    reflection, without both, each number else the game's own, whichever buffer comes in one frame; CONTROL: the one is not the other.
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
// 11. The small forms of draws left out (R-2512) and what is asked of the rays (R-2542): a. a mesh that never fits gets its set, the
//    one of a full capture; b. its corners' draw leaves the frame's lists and room and the game's bindings alone; c. a draw that
//    fits right after has its own corners, as the waiting mesh has; d. room for the small form alone: in from the frame after its
//    set is taken; e. every new mesh of a frame begun in it, however many; f. never a set without its corners; g. other indices written meanwhile: the
//    set of those; h. a dynamic index buffer: no draw for corners; i. nothing left out: 200 frames as before (a digest);
//    j. sprite soldiers aren't the units' share; k. asked, in and missing exactly as planted, each share, list and buffer full in
//    turn; l. placed plants' swaying copies the same; m. the frames to a mesh's first small draw, the report, the profile's columns;
//    n. counting off and on again: no old frame in the profile's first row; o. the report's mean over the counted frames alone;
//    q. a set's first pose (R-2514): its first instance's places, by the set's own vertices.
//    r. a ground tile drawn in several passes is in once, each of its places kept (R-2910); s. cards keep their part of the cut-outs'
//    room a frame later, grass and leaves share the rest, nothing taken off them while all of it fits; t. a card turned to the sun gives the game its texture back; u. with a
//    world part the soldiers' share is three quarters of what lies before it.
//    v. a grass mesh's doubled triangles go (KeepTrianglesOnce, R-2797): Falcor 2's rule on made cases, and on recorded meshes where
//    RENODX_TW_GRASS_MESHES names files of them (';' between; a number of meshes, then each one's corners, instances and float4 corners);
//    w. the same through the game's own layout, index and vertex buffers, in both formats 28 bytes hold, and not where the bytes are not
//    the drawn vertices, the layout is not known or the card may write the buffer; a write into the vertices makes the set again. The UVs
//    are no exact halves, the capture is rt_capture.hlsli as the game's grass captures include it; the same with UVs at every edge of the
//    rounding, and with recorded draws' own bytes where RENODX_TW_GRASS_DRAWS names a file of them (a number of meshes, then each one's
//    indices and vertices, as numbers, the 32-bit indices from its lowest vertex on, its vertices of 28 bytes).
//    x. the mesh's still copy captured once more with the set's list, one time, in a frame with room for it, and anew after other grass was
//    written into its vertices; y. in the frame it is captured in, the mesh's other draws are placed, none rests; z. the same where the grass
//    does not sway (its row off, a helper without compact draws).
//    A. swaying trunks (R-2602) beside what the two fullest recorded frames hold, more of them than their room: no other draw is left out
//    that is in without them (bar written before any data).
//    B to E. The things in a capture (R-3644): draws of one kind join while their things are as large, and the capture tells that size. B. ropes,
//    each a strip, and lists; the largest recorded sea battle's 4,032 in 136 captures; nothing told for sprite soldiers and drawn grass; C. an
//    instance is a thing; D. men of 193 and 3,667 triangles, and a thing past 16 bits, which is not told; E. 1,000 ropes of three lengths in turn:
//    832 captures of one length, the rest in one more of any (nothing told), no corner lost, the draws counted; ground after them opens its own.
//    F. The bodies' records (R-2735; no NVIDIA room: the lists alone, no picture): each soldiers' draw, placement and capture has its first
//    record beside it, one entry for two draws only where the second's records follow the first's; none for a swaying copy, a draw nobody
//    follows or a shadow map's; another frame's numbers go, and a frame's end lets go of all; nobody asked while the helper wants none.
//    CONTROLS (run.ps1): a wrong rt_core.hpp (or dlaa_bridge.hpp) for each.
// 12. Capture's own copy of a moved UV's registers (R-2774): two draws, two buffers bound at an offset, each entry its own places.
//    CONTROLS (run.ps1): the register's index, the entry's stride, the second buffer left out, the entry added before its copies.
// 13. The shared inputs at the render size (R-2535; INSF's T15, T17, T18, bars before any run). The present that announces the set's exchange
//    lets the rays' trace go (DropTrace): the next frame, its first trace refused, has the game's AO at the sun draw and in the pass, the
//    shadow map's casters drawn and no traced shadow; without DropTrace the pass would stay white and the casters out (counted first). What
//    the sun draws read as AO has the display's size and the same bytes, whether the rays' AO lies in the corner of a texture of the
//    display's size or in one of the render's. A second thread in the sun draws holds up no present for 1 s; `held` (DropTrace under the
//    anti-aliasing's lock) must stop both. The upscaler's history starts again at the first trace after an exchange only where the wait
//    for the cut-outs' masks was still on (12-25, before any run). The AO's blurs are the game's again; Path-Traced Ambient stays.
//    CONTROLS (run.ps1): DropTrace without its work, without its publish, the sun draws' AO at the inputs' size, an ended wait kept, a
//    running wait forgotten, the blurs left to the denoiser.
// 14. The reflection pass's light that can not be copied (R-1569): the helper is told in every frame, never that its hits have that light,
//    one log line for all; CONTROLS: a light that is copied (the two bits the other way round, no line), no light (neither bit).
//    CONTROLS (run.ps1): never told; told without a light too. The add-on's half alone: what the helper does with the bit is not tested.
// tests.exe [left_out: part 10 alone] [control: its difference must be found]; uv_copy [control]: part 12 alone; exchange [control]: part 13 alone, held: its locks taken in the wrong order; light [control]: part 14 alone; small [letters: those cases
// must fail]; or cpu (R-2372:
// the left-out draws' CPU time, a number; and draws that all fit)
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
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <numeric>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_cpu_clock.hpp"
#include "../tw_device.hpp"
#include "../tw_rope_fleet.hpp"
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
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  log_lines.emplace_back(message);
  // RENODX_TW_STATE_CHECK=1: what Capture read once and handed on, against D3D11's own.
  if (log_lines.back().find("State check: ") != std::string::npos) std::printf("%s\n", message);
}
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

// Includes from `file`'s folder, an included file's own too: the standard handler looks in the first file's folder at every level.
static ComPtr<ID3DBlob> Compile(const char* source, const char* target, const char* file = __FILE__) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), file, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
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
static bool high_definition_asked = false;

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

// Part 11's scene shaders, by their place in the list.
enum SmallShader : size_t {
  SOLDIERS_AT, SPRITES_AT, DRAWN_GRASS_AT, TERRAIN_AT, SHEETS_AT, NO_MASK_AT, STATIC_AT, PATCHES_AT, PLACED_GRASS_AT, PLACED_LEAVES_AT,
  PLACED_TRUNKS_AT, STILL_TRUNKS_AT, SMALL_SHADERS
};

// 11. The small forms of draws left out, and what is asked of the rays. The cases that failed, by their letters.
static std::string SmallForms(ID3D11Device* device, ID3D11DeviceContext* immediate, mock::CommandList* cmd_list, bridge_api::Shared* shared) {
  using namespace core::internal;
  constexpr UINT GRID = 64;
  constexpr auto LIMIT = std::chrono::seconds(2);  // a worker's or the GPU's, never frames
  std::string failed;
  const auto expect = [&](char letter, bool good, const std::string& what) {
    std::printf("11%c %s: %s\n", letter, good ? "ok" : "FAIL", what.c_str());
    if (!good && failed.find(letter) == std::string::npos) failed += letter;
  };
  const auto host_before = host;
  const bool clip_before = std::exchange(clip_captures, false);
  const bool ray_tracing_before = std::exchange(bridge_api::bridge.ray_tracing, true);
  std::vector<uint8_t> cluster_data(16);
  bridge_api::bridge.shared = shared;
  bridge_api::bridge.cluster_data = cluster_data.data();
  shared->rt_compact_ok = 1;
  host = {.camera = [](ID3D11Buffer*, core::Camera*) { return true; }, .render_size = [] { return std::array<UINT, 2>{SIDE, SIDE}; }};
  host.main_view = [](ID3D11DeviceContext*) { return true; };

  const auto game_code_blob = Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }", "vs_5_0");
  const auto capture_blob = Compile("void main(float4 p : POSITION, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 w : TEXCOORD0) {\n"
                                    "  o = 0.f; w = float4(p.xyz + float3(1000.f * i, 0.f, 0.f), 1.f); }", "vs_5_0");
  const auto rows_blob = Compile("void main(float4 p : POSITION, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 r[4] : TEXCOORD0) {\n"
                                 "  o = 0.f; r[0] = float4(1.f, 0.f, 0.f, 1000.f * i); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = p; }", "vs_5_0");
  // A trunk's facts (rt_plant_facts_*): upright, its sway weight half.
  const auto facts_blob = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) {\n"
                                  "  o = 0.f; w = float4(p.xyz, (4095.f * 4096.f) + 2048.f); }", "vs_5_0");
  const auto pixel_blob = Compile("float4 main() : SV_Target { return 0.f; }", "ps_5_0");
  const auto span_of = [](ID3DBlob* blob) { return std::span(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()); };
  const auto capture = span_of(capture_blob.Get());
  const auto rows = span_of(rows_blob.Get());
  const auto facts = span_of(facts_blob.Get());
  const std::array<core::SceneShader, SMALL_SHADERS> shaders = {{
      {.hash = 0x5EED0020, .capture_shader = capture, .dynamic = true},
      {.hash = 0x5EED0021, .capture_shader = capture, .dynamic = true, .sun_facing = true},
      {.hash = 0x5EED0022, .capture_shader = capture, .dynamic = true, .grass = true},
      {.hash = 0x5EED0023, .capture_shader = capture, .terrain = true, .dynamic = true},
      {.hash = 0x5EED0024, .capture_shader = capture, .dynamic = true, .thin = true},
      {.hash = 0x5EED0025, .capture_shader = capture, .dynamic = true, .foliage = true},
      {.hash = 0x5EED0026, .capture_shader = capture},
      {.hash = 0x5EED0027, .terrain = true, .dynamic = true, .tessellated = true},
      {.hash = 0x5EED0028, .capture_shader = capture, .rows_shader = rows, .foliage = true, .grass = true},
      {.hash = 0x5EED0029, .capture_shader = capture, .rows_shader = rows, .foliage = true},
      {.hash = 0x5EED002A, .capture_shader = capture, .rows_shader = rows, .upright_rows_shader = rows, .rest_shaders = {capture, capture}, .plant_facts_shader = facts, .sways = true},
      {.hash = 0x5EED002B, .capture_shader = capture, .rows_shader = rows, .upright_rows_shader = rows, .rest_shaders = {capture, capture}, .plant_facts_shader = facts},
  }};
  scene_shaders = shaders;
  core::Settings settings = {.sun_shadows = true, .grass_sway = true, .debug_log = true, .sprite_shadows = true};
  bool made = true;
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.objects = {};
    made = PrepareDevice(device);
    runtime.objects.context = immediate;
    runtime.settings = settings;
    runtime.timed = true;
    runtime.frame = 30000;
  }

  // The meshes: cells of one grid of vertices, their triangles in no order (sorted by place, a set is another one).
  std::vector<std::array<float, 4>> points;
  for (UINT z = 0; z < GRID; ++z) {
    for (UINT x = 0; x < GRID; ++x) points.push_back({static_cast<float>(x), static_cast<float>((x * 7 + z * 13) % 5) * 0.25f, static_cast<float>(z), 1.f});
  }
  const auto buffer = [device](const void* data, size_t bytes, UINT bind, D3D11_USAGE usage) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = usage, .BindFlags = bind,
                                    .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC) ? D3D11_CPU_ACCESS_WRITE : 0u};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> resource;
    device->CreateBuffer(&desc, &initial, &resource);
    return resource;
  };
  struct Mesh {
    std::vector<uint32_t> indices;
    ComPtr<ID3D11Buffer> buffer;
  };
  const auto shuffled = [&](UINT cells, uint32_t seed) {
    std::vector<std::array<uint32_t, 3>> triangles;
    for (UINT cell = 0; cell < cells; ++cell) {
      const uint32_t corner = ((cell / (GRID - 1)) * GRID) + (cell % (GRID - 1));
      triangles.push_back({corner, corner + 1, corner + GRID});
      triangles.push_back({corner + 1, corner + GRID + 1, corner + GRID});
    }
    for (size_t left = triangles.size(); left > 1; --left) {
      seed = (seed * 1664525u) + 1013904223u;
      std::swap(triangles[left - 1], triangles[(seed >> 8) % left]);
    }
    std::vector<uint32_t> indices;
    for (const auto& triangle : triangles) indices.insert(indices.end(), triangle.begin(), triangle.end());
    return indices;
  };
  const auto make_mesh = [&](UINT cells, uint32_t seed, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
    Mesh mesh = {.indices = shuffled(cells, seed)};
    mesh.buffer = buffer(mesh.indices.data(), mesh.indices.size() * 4, D3D11_BIND_INDEX_BUFFER, usage);
    return mesh;
  };
  const auto corners_of = [&](const std::vector<uint32_t>& indices) {
    std::vector<std::array<float, 4>> corners;
    for (const uint32_t index : indices) corners.push_back(points[index]);
    return corners;
  };
  const auto sorted_set = [&](const Mesh& mesh) {
    std::vector<uint32_t> indices = mesh.indices;
    bridge_api::SortTriangles(indices, corners_of(indices));
    std::vector<std::array<float, 3>> places;
    for (const auto& [x, y, z, w] : points) places.push_back({x, y, z});
    return bridge_api::MakeClusterSet(indices, places);
  };

  const auto vertices = buffer(points.data(), points.size() * 16, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
  const auto camera = buffer(std::array<float, 64>{}.data(), 256, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT);
  const auto game_output = buffer(std::array<float, 64>{}.data(), 256, D3D11_BIND_STREAM_OUTPUT, D3D11_USAGE_DEFAULT);
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11InputLayout> layout;
  constexpr D3D11_INPUT_ELEMENT_DESC ELEMENT = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  device->CreateVertexShader(game_code_blob->GetBufferPointer(), game_code_blob->GetBufferSize(), nullptr, &vertex_shader);
  device->CreatePixelShader(pixel_blob->GetBufferPointer(), pixel_blob->GetBufferSize(), nullptr, &pixel_shader);
  device->CreateInputLayout(&ELEMENT, 1, game_code_blob->GetBufferPointer(), game_code_blob->GetBufferSize(), &layout);
  const D3D11_TEXTURE2D_DESC depth_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  const D3D11_TEXTURE2D_DESC colour_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11Texture2D> colour;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11RenderTargetView> colour_view;
  device->CreateTexture2D(&depth_desc, nullptr, &depth);
  device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view);
  device->CreateTexture2D(&colour_desc, nullptr, &colour);
  device->CreateRenderTargetView(colour.Get(), nullptr, &colour_view);
  const auto mask = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM, 1.f);
  constexpr UINT STRIDE = 16;
  constexpr UINT OFFSET = 0;
  immediate->ClearState();
  immediate->IASetInputLayout(layout.Get());
  immediate->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
  immediate->VSSetShader(vertex_shader.Get(), nullptr, 0);
  immediate->PSSetShader(pixel_shader.Get(), nullptr, 0);
  immediate->PSSetShaderResources(shaders[PLACED_GRASS_AT].mask_slot, 1, mask.srv.GetAddressOf());
  immediate->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
  const std::array<ID3D11RenderTargetView*, 1> targets = {colour_view.Get()};
  immediate->OMSetRenderTargets(1, targets.data(), depth_view.Get());

  ComPtr<ID3D11Query> idle;
  constexpr D3D11_QUERY_DESC IDLE = {.Query = D3D11_QUERY_EVENT};
  device->CreateQuery(&IDLE, &idle);
  const auto draw = [&](size_t shader, const Mesh& mesh, UINT instances, D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                        INT first_vertex = 0) {
    immediate->IASetIndexBuffer(mesh.buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    immediate->IASetPrimitiveTopology(topology);
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = cmd_list,
        .arguments = {.index_count = static_cast<uint32_t>(mesh.indices.size()), .instance_count = instances, .vertex_offset = first_vertex}};
    Capture(command, scene_shaders[shader]);
  };
  // The frame's end: the GPU and the workers done (so what a frame finds is the same on every PC), then the add-on's present.
  const auto present = [&] {
    immediate->End(idle.Get());
    immediate->Flush();
    const auto deadline = std::chrono::steady_clock::now() + LIMIT;
    while (immediate->GetData(idle.Get(), nullptr, 0, 0) == S_FALSE && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    {
      const std::unique_lock lock(runtime.mutex);
      for (auto& [set_key, mesh] : runtime.cluster_meshes) {
        if (mesh.making.valid()) mesh.making.wait_until(deadline);
      }
    }
    core::Update(settings);
  };
  // Another scene: nothing of the last one's meshes left.
  const auto fresh = [&] {
    present();
    const std::unique_lock lock(runtime.mutex);
    ForgetScene();
    runtime.sets_wait = false;  // No limit by time (SET_MAIN_MS): a slow PC would change the counts of frames.
    runtime.frame += 100;
  };
  const auto held = [&](const Mesh& mesh) -> Runtime::ClusterMesh* {
    const auto found = std::ranges::find_if(runtime.cluster_meshes, [&](const auto& entry) { return entry.second.indices == mesh.buffer; });
    return (found != runtime.cluster_meshes.end()) ? &found->second : nullptr;
  };
  const auto is_set = [&](const Mesh& mesh, const bridge_api::ClusterSetData& set) {
    const auto* entry = held(mesh);
    return entry != nullptr && entry->remap && !entry->unsorted && entry->data == set.data && entry->vertices == set.remap.size()
           && entry->clusters == set.clusters && entry->triangles == set.triangles;
  };
  const auto fill = [&] { runtime.dynamic_vertices = MAX_DYNAMIC_VERTICES; };
  const auto read = [&](ID3D11Buffer* source, UINT first, size_t count) {
    std::vector<std::array<float, 4>> values(count);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(count * 16), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    if (source == nullptr || FAILED(device->CreateBuffer(&desc, nullptr, &staging))) return values;
    const D3D11_BOX range = {.left = first * 16, .top = 0, .front = 0, .right = static_cast<UINT>((first + count) * 16), .bottom = 1, .back = 1};
    immediate->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &range);
    if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(immediate->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(values.data(), mapped.pData, count * 16);
      immediate->Unmap(staging.Get(), 0);
    }
    return values;
  };

  const std::array soldiers = {make_mesh(300, 1), make_mesh(700, 2), make_mesh(1500, 3)};
  std::array<bridge_api::ClusterSetData, soldiers.size()> sets;
  std::ranges::transform(soldiers, sets.begin(), sorted_set);
  expect('0', made && mask.srv && depth_view && colour_view && vertex_shader && layout, "the device's objects");

  // i. Nothing left out, 200 frames: every step as in the header before the small forms (its digest, from this case built with
  // it: TW_RT_STATE_PARENT). Pointers (the keys) stay out of it, and the captures and clusters, which hang on the things (B to E).
  {
    fresh();
    const std::array others = {make_mesh(40, 4), make_mesh(90, 5), make_mesh(500, 6), make_mesh(30, 7)};
    uint64_t digest = 14695981039346656037ull;
    for (int frame = 0; frame < 200; ++frame) {
      const auto step = [&] {
        for (const uint64_t value : {uint64_t{runtime.captured_vertices}, uint64_t{runtime.captured_keys.size()},
                                     uint64_t{runtime.dynamic_vertices}, uint64_t{runtime.dynamic_triangles},
                                     uint64_t{runtime.unit_vertices}, uint64_t{runtime.grass_vertices}, uint64_t{runtime.compact.size()},
                                     uint64_t{runtime.new_sets.size()}, uint64_t{runtime.set_builds}, uint64_t{runtime.cluster_meshes.size()}}) {
          digest = (digest ^ value) * 1099511628211ull;
        }
      };
      for (size_t mesh = 0; mesh < soldiers.size(); ++mesh) {
        draw(SOLDIERS_AT, soldiers[mesh], static_cast<UINT>(2 + mesh));
        step();
      }
      draw(DRAWN_GRASS_AT, others[0], 5);
      step();
      draw(SHEETS_AT, others[1], 1);
      step();
      draw(TERRAIN_AT, others[2], 1);
      step();
      present();
    }
    constexpr uint64_t PARENT = 0xAAC4192676C074AFull;
    expect('i', digest == PARENT, std::format("200 frames with nothing left out: digest 0x{:016X} against 0x{:016X} before", digest, PARENT));
  }

#ifndef TW_RT_STATE_PARENT
  // a. No room in any frame.
  {
    std::array<std::vector<uint8_t>, soldiers.size()> captured_sets;
    fresh();
    for (int frame = 0; frame < 8; ++frame) {
      for (const auto& mesh : soldiers) draw(SOLDIERS_AT, mesh, 3);
      present();
    }
    bool full_captures = true;
    for (size_t index = 0; index < soldiers.size(); ++index) {
      const auto unsorted = bridge_api::MakeClusterSet(soldiers[index].indices);
      const size_t triangles_end = (size_t{unsorted.clusters} * 16) + (size_t{unsorted.triangles} * 3);
      full_captures = full_captures && is_set(soldiers[index], sets[index])
                      && !std::ranges::equal(std::span(sets[index].data).first(triangles_end), std::span(unsorted.data).first(triangles_end));
      if (const auto* entry = held(soldiers[index]); entry != nullptr) captured_sets[index] = entry->data;
    }
    // q. Behind each set's triangles its first pose (v70): the first instance's corner of the mesh vertex each place streams, bit for bit.
    size_t places = 0;
    size_t wrong_places = 0;
    bool whole = true;
    for (size_t index = 0; index < soldiers.size(); ++index) {
      const bridge_api::RtClusterSet sent = {.vertices = static_cast<uint32_t>(sets[index].remap.size()), .clusters = sets[index].clusters,
                                             .triangles = sets[index].triangles};
      const size_t pose_bytes = sets[index].remap.size() * 12;
      const bool sized = captured_sets[index].size() == bridge_api::ClusterSetBytes(sent, bridge_api::VERSION) && captured_sets[index].size() > pose_bytes;
      whole = whole && sized;
      for (size_t place = 0; sized && place < sets[index].remap.size(); ++place) {
        const uint8_t* pose = captured_sets[index].data() + (captured_sets[index].size() - pose_bytes) + (place * 12);
        wrong_places += (std::memcmp(pose, points[sets[index].remap[place]].data(), 12) != 0) ? 1u : 0u;
        ++places;
      }
    }
    expect('q', whole && places != 0 && wrong_places == 0, std::format("the sets' first poses: {} places, {} wrong, their sizes {}", places, wrong_places, whole));
    fresh();
    int frames = 0;
    size_t captured = 0;
    const auto all_made = [&] { return std::ranges::all_of(soldiers, [&](const Mesh& mesh) { const auto* entry = held(mesh); return entry != nullptr && entry->remap; }); };
    for (; frames < 12 && !all_made(); ++frames) {
      fill();
      for (const auto& mesh : soldiers) draw(SOLDIERS_AT, mesh, 3);
      captured += runtime.captures.size() + runtime.compact.size();
      present();
    }
    bool equal = true;
    for (size_t index = 0; index < soldiers.size(); ++index) {
      const auto* entry = held(soldiers[index]);
      equal = equal && is_set(soldiers[index], sets[index]) && entry->data == captured_sets[index];
    }
    expect('a', full_captures && equal && captured == 0,
           std::format("3 soldier meshes never in: sets made after {} frames, each the one of a full capture: {} (that one the CPU's sorted: {}), {} captures", frames,
                       equal, full_captures, captured));
  }

  // b. The frame's bookkeeping and the game's state round the corners' draw.
  {
    fresh();
    fill();
    runtime.captured_vertices = 5000;
    immediate->SOSetTargets(1, game_output.GetAddressOf(), &OFFSET);
    immediate->IASetIndexBuffer(soldiers[0].buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto books = [&] {
      return std::array<uint64_t, 13>{runtime.captures.size(), runtime.captured_keys.size(), runtime.captured_vertices, runtime.dynamic_vertices,
                                      runtime.dynamic_triangles, runtime.dynamic_clusters, runtime.unit_vertices, runtime.unit_triangles, runtime.unit_clusters,
                                      runtime.compact.size(), runtime.placements.size(), runtime.new_sets.size(), runtime.masks.size()};
    };
    const auto bound = [&] {
      ComPtr<ID3D11VertexShader> vs;
      ComPtr<ID3D11GeometryShader> gs;
      ComPtr<ID3D11PixelShader> ps;
      ComPtr<ID3D11Buffer> so;
      ComPtr<ID3D11Buffer> ib;
      ComPtr<ID3D11InputLayout> il;
      DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
      UINT offset = 0;
      D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      immediate->VSGetShader(&vs, nullptr, nullptr);
      immediate->GSGetShader(&gs, nullptr, nullptr);
      immediate->PSGetShader(&ps, nullptr, nullptr);
      immediate->SOGetTargets(1, &so);
      immediate->IAGetIndexBuffer(&ib, &format, &offset);
      immediate->IAGetInputLayout(&il);
      immediate->IAGetPrimitiveTopology(&topology);
      return std::array<uint64_t, 9>{reinterpret_cast<uintptr_t>(vs.Get()), reinterpret_cast<uintptr_t>(gs.Get()), reinterpret_cast<uintptr_t>(ps.Get()),
                                     reinterpret_cast<uintptr_t>(so.Get()), reinterpret_cast<uintptr_t>(ib.Get()), reinterpret_cast<uintptr_t>(il.Get()),
                                     static_cast<uint64_t>(format), offset, static_cast<uint64_t>(topology)};
    };
    const auto books_before = books();
    const auto bound_before = bound();
    // The frame's first draw left out late (it tells the main view), its second early.
    draw(SOLDIERS_AT, soldiers[0], 3);
    const bool late = books() == books_before && bound() == bound_before;
    const auto* first = held(soldiers[0]);
    draw(SOLDIERS_AT, soldiers[1], 3);
    immediate->IASetIndexBuffer(soldiers[0].buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    const bool early = books() == books_before && bound() == bound_before;
    const auto* second = held(soldiers[1]);
    const bool drawn = first != nullptr && first->corners && second != nullptr && second->corners;
    expect('b', late && early && drawn, std::format("lists, room and bindings as before the draw: late {}, early {}; the corners taken: {}", late, early, drawn));
    ID3D11Buffer* none = nullptr;
    immediate->SOSetTargets(1, &none, &OFFSET);
  }

  // c. A draw that fits right after one that does not: each its own corners.
  {
    fresh();
    fill();
    draw(SOLDIERS_AT, soldiers[0], 3);
    runtime.dynamic_vertices = 0;
    const UINT first = runtime.captured_vertices;
    draw(SOLDIERS_AT, soldiers[1], 2);
    const auto expected = corners_of(soldiers[1].indices);
    auto expected_second = expected;
    for (auto& corner : expected_second) corner[0] += 1000.f;
    const bool captured = runtime.captures.size() == 1 && read(runtime.objects.captured.Get(), first, expected.size()) == expected
                          && read(runtime.objects.captured.Get(), first + static_cast<UINT>(expected.size()), expected.size()) == expected_second;
    const auto* waiting = held(soldiers[0]);
    const bool own = waiting != nullptr && waiting->corners && read(waiting->corners.Get(), 0, soldiers[0].indices.size()) == corners_of(soldiers[0].indices);
    expect('c', captured && own, std::format("the captured draw's corners its own: {}, the waiting mesh's its own: {}", captured, own));
  }

  // d. Room for the small form alone.
  {
    fresh();
    constexpr UINT INSTANCES = 3;
    const auto small_texels = static_cast<uint32_t>(sets[2].remap.size() * INSTANCES);
    int made_at = -1;
    int in_at = -1;
    size_t captures = 0;
    for (int frame = 0; frame < 12 && in_at < 0; ++frame) {
      runtime.dynamic_vertices = MAX_DYNAMIC_VERTICES - small_texels;
      draw(SOLDIERS_AT, soldiers[2], INSTANCES);
      captures += runtime.captures.size();
      if (const auto* entry = held(soldiers[2]); made_at < 0 && entry != nullptr && entry->remap) made_at = frame;
      if (runtime.compact.size() == 1 && runtime.captured_vertices == small_texels) in_at = frame;
      present();
    }
    expect('d', made_at >= 0 && in_at == made_at + 1 && captures == 0,
           std::format("{} texels of room, {} asked at first: the set taken in frame {}, in the scene in frame {}", small_texels, soldiers[2].indices.size() * INSTANCES, made_at, in_at));
  }

  // e. Many new meshes in a frame.
  {
    fresh();
    std::vector<Mesh> many;
    for (uint32_t index = 0; index < 40; ++index) many.push_back(make_mesh(10 + index, 100 + index));
    size_t first = 0;
    size_t ready = 0;
    int frames = 0;
    for (; frames < 60 && ready < many.size(); ++frames) {
      fill();
      for (const auto& mesh : many) draw(SOLDIERS_AT, mesh, 2);
      if (frames == 0) first = static_cast<size_t>(std::ranges::count_if(many, [&](const Mesh& mesh) { return held(mesh) != nullptr && held(mesh)->corners; }));
      present();
      ready = static_cast<size_t>(std::ranges::count_if(many, [&](const Mesh& mesh) { const auto* entry = held(mesh); return entry != nullptr && entry->remap && !entry->unsorted; }));
    }
    expect('e', first == many.size() && ready == many.size() && frames <= 6,
           std::format("40 new meshes: {} begun in the first frame, {} made after {} frames", first, ready, frames));
  }

  // f. No room even for one instance's corners, 60 frames.
  {
    fresh();
    bool waited = true;
    for (int frame = 0; frame < 60; ++frame) {
      fill();
      runtime.captured_vertices = MAX_VERTICES - 10;
      draw(SOLDIERS_AT, soldiers[0], 3);
      const auto* entry = held(soldiers[0]);
      waited = waited && entry != nullptr && entry->staging && !entry->corners && !entry->making.valid() && !entry->remap;
      present();
    }
    int frames = 0;
    for (; frames < 12 && !(held(soldiers[0]) != nullptr && held(soldiers[0])->remap); ++frames) {
      fill();
      draw(SOLDIERS_AT, soldiers[0], 3);
      present();
    }
    const bool sorted = is_set(soldiers[0], sets[0]);
    expect('f', waited && sorted, std::format("no set in 60 frames without its corners: {}; {} frames after there is room, in order: {}", waited, frames, sorted));
  }

  // g. The game writes other indices while the mesh is left out: before its set is made, and after.
  {
    fresh();
    Mesh changing = make_mesh(400, 21);
    const auto rewrite = [&](uint32_t seed) {
      changing.indices = shuffled(400, seed);
      immediate->UpdateSubresource(changing.buffer.Get(), 0, nullptr, changing.indices.data(), 0, 0);
      OnIndexWrite(cmd_list->get_device(), {reinterpret_cast<uint64_t>(changing.buffer.Get())}, 0, UINT64_MAX, INDEX_COPY);
    };
    const auto frames_left_out = [&](int frames) {
      for (int frame = 0; frame < frames; ++frame) {
        fill();
        draw(SOLDIERS_AT, changing, 3);
        present();
      }
    };
    frames_left_out(1);
    rewrite(22);
    frames_left_out(10);
    const bool before = is_set(changing, sorted_set(changing));
    rewrite(23);
    frames_left_out(10);
    const bool after = is_set(changing, sorted_set(changing));
    expect('g', before && after, std::format("the set of the new indices: written before it was made {}, after {}", before, after));
  }

  // h. An index buffer the game writes as it likes: no set, so no draw for its corners.
  {
    fresh();
    const Mesh dynamic = make_mesh(300, 31, D3D11_USAGE_DYNAMIC);
    constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_SO_STATISTICS};
    const auto streamed = [&](const Mesh& mesh, int frames) {
      uint64_t written = 0;
      for (int frame = 0; frame < frames; ++frame) {
        ComPtr<ID3D11Query> query;
        device->CreateQuery(&STATISTICS, &query);
        fill();
        immediate->Begin(query.Get());
        draw(SOLDIERS_AT, mesh, 3);
        immediate->End(query.Get());
        present();
        D3D11_QUERY_DATA_SO_STATISTICS counted = {};
        immediate->GetData(query.Get(), &counted, sizeof(counted), 0);
        written += counted.NumPrimitivesWritten;
      }
      return written;
    };
    const uint64_t dynamic_written = streamed(dynamic, 5);
    const uint64_t static_written = streamed(soldiers[0], 5);
    expect('h', dynamic_written == 0 && static_written == soldiers[0].indices.size() / 3,
           std::format("a dynamic index buffer's draws streamed {} triangles in 5 frames; CONTROL a static one's {} (one instance, once)", dynamic_written, static_written));
  }

  // j. The units' three quarters full, the frame's room not.
  {
    fresh();
    const Mesh card = make_mesh(1, 41);
    runtime.unit_vertices = MAX_DYNAMIC_VERTICES / 4 * 3;
    draw(SPRITES_AT, card, 7);
    const bool sprites = runtime.captures.size() == 1;
    draw(SOLDIERS_AT, soldiers[0], 1);
    expect('j', sprites && runtime.captures.size() == 1, std::format("the units' share full: the sprite soldiers in {}, the soldiers left out {}", sprites, runtime.captures.size() == 1));
  }

  // k. What is asked, in and missing: a draw of each kind and set state in a frame with each share, list and buffer full in turn.
  {
    const Mesh dynamic = make_mesh(200, 51, D3D11_USAGE_DYNAMIC);
    const std::array fresh_meshes = {make_mesh(150, 52), make_mesh(20, 53), make_mesh(80, 54), make_mesh(600, 55), make_mesh(60, 56), make_mesh(70, 57), make_mesh(50, 58)};
    // `things`: each instance has its own clusters (not grass and sprite soldiers).
    const auto large = [](const Mesh& mesh, UINT instances, bool never, bool things = true) {
      const uint64_t corners = mesh.indices.size() * instances;
      SceneSum sum = {.draws = 1, .triangles = corners / 3, .corners = corners, .small_corners = corners};
      const uint64_t in_a_row = things ? (sum.triangles / instances) : sum.triangles;
      sum.clusters = (in_a_row + bridge_api::RT_CAPTURE_CLUSTER_TRIANGLES - 1) / bridge_api::RT_CAPTURE_CLUSTER_TRIANGLES * (things ? instances : 1);
      if (!never) {
        sum.small_corners = static_cast<uint64_t>(static_cast<double>(sum.triangles) * 0.84);
        sum.guessed_corners = sum.small_corners;
      }
      return sum;
    };
    struct Asked {
      size_t kind = 0;
      SetState state = SET_NEVER;
      SceneSum sum;
      size_t answer = SCENE_IN;
    };
    struct Full {
      const char* name;
      void (*fill)();
      size_t answer;  // of the draws `past` names, by their place in the frame below
      std::vector<size_t> past;
    };
    // The frame: 0 a soldier mesh in its small form, 1 one without a set, 2 one that never gets one, 3 sprites, 4 grass, 5 terrain, 6 sheets,
    // 7 leaves without a mask, 8 a line list, 9 patches without a query; and a static mesh.
    const std::vector<size_t> all = {0, 1, 2, 3, 4, 5, 6, 7, 9};
    const std::vector<Full> cases = {
        {"room for all", [] {}, SCENE_IN, {}},
        {"dynamic texels", [] { runtime.dynamic_vertices = MAX_DYNAMIC_VERTICES; }, MISSING_TEXELS, all},
        {"triangles", [] { runtime.dynamic_triangles = bridge_api::RT_DYNAMIC_TRIANGLES; }, MISSING_TRIANGLES, all},
        {"clusters", [] { runtime.dynamic_clusters = bridge_api::RT_DYNAMIC_CLUSTERS; }, MISSING_CLUSTERS, all},
        {"grass corners", [] { runtime.grass_vertices = runtime.grass_share; }, MISSING_GRASS_SHARE, {4}},
        {"units' three quarters", [] { runtime.unit_triangles = bridge_api::RT_DYNAMIC_TRIANGLES / 4 * 3; }, MISSING_UNIT_SHARE, {0, 1, 2, 5, 7}},  // the terrain's own dynamic draws too, as before
        {"texels, triangles and units", [] {
           runtime.dynamic_vertices = MAX_DYNAMIC_VERTICES;
           runtime.dynamic_triangles = bridge_api::RT_DYNAMIC_TRIANGLES;
           runtime.unit_triangles = bridge_api::RT_DYNAMIC_TRIANGLES / 4 * 3;
         }, MISSING_TEXELS, all},
        {"list of captures", [] {
           runtime.captures.assign(bridge_api::RT_CAPTURES, {.flags = UINT32_MAX});
           runtime.masks.assign(bridge_api::RT_CAPTURES, {});
         }, MISSING_CAPTURE_LIST, {1, 2, 3, 4, 5, 6, 7, 9}},
        {"list of compact draws", [] { runtime.compact.assign(bridge_api::RT_COMPACT_DRAWS, {}); }, MISSING_COMPACT_LIST, {0}},
        {"vertex texture", [] { runtime.captured_vertices = MAX_VERTICES - 1; }, MISSING_CORNER_ROOM, all},
    };
    for (const Full& full : cases) {
      fresh();
      for (int frame = 0; frame < 6; ++frame) {
        draw(SOLDIERS_AT, soldiers[0], 3);
        draw(SOLDIERS_AT, dynamic, 2);
        present();
      }
      const bool ready = is_set(soldiers[0], sets[0]);
      full.fill();
      runtime.tessellated_draws = static_cast<uint32_t>(runtime.objects.tessellated_queries.size());
      draw(SOLDIERS_AT, soldiers[0], 3);
      draw(SOLDIERS_AT, fresh_meshes[0], 4);
      draw(SOLDIERS_AT, dynamic, 2);
      draw(SPRITES_AT, fresh_meshes[1], 9);
      draw(DRAWN_GRASS_AT, fresh_meshes[2], 5);
      draw(TERRAIN_AT, fresh_meshes[3], 1);
      draw(SHEETS_AT, fresh_meshes[4], 1);
      {
        ID3D11ShaderResourceView* none = nullptr;
        immediate->PSSetShaderResources(shaders[NO_MASK_AT].mask_slot, 1, &none);
        draw(NO_MASK_AT, fresh_meshes[5], 2);
        immediate->PSSetShaderResources(shaders[NO_MASK_AT].mask_slot, 1, mask.srv.GetAddressOf());
      }
      draw(SOLDIERS_AT, fresh_meshes[6], 2, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
      {
        immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST);
        action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = 64, .instance_count = 1}};
        Capture(command, scene_shaders[PATCHES_AT]);
      }
      draw(STATIC_AT, fresh_meshes[6], 1);
      SceneSum lines = large(fresh_meshes[6], 2, true);
      lines.clusters = 0;
      std::vector<Asked> asked = {
          {SCENE_SOLDIERS, SET_MADE, {.draws = 1, .triangles = sets[0].triangles * 3ull, .corners = soldiers[0].indices.size() * 3, .small_corners = sets[0].remap.size() * 3,
                                      .clusters = sets[0].clusters * 3ull}},
          {SCENE_SOLDIERS, SET_NOT_YET, large(fresh_meshes[0], 4, false)},
          {SCENE_SOLDIERS, SET_NEVER, large(dynamic, 2, true)},
          {SCENE_CARDS, SET_NEVER, large(fresh_meshes[1], 9, true, false)},
          {SCENE_GRASS, SET_NOT_YET, large(fresh_meshes[2], 5, false, false)},
          {SCENE_TERRAIN, SET_NOT_YET, large(fresh_meshes[3], 1, false)},
          {SCENE_REST, SET_NOT_YET, large(fresh_meshes[4], 1, false)},
          {SCENE_SOLDIERS, SET_NOT_YET, large(fresh_meshes[5], 2, false), MISSING_MASK},
          {SCENE_SOLDIERS, SET_NEVER, lines, MISSING_SIZE},
          {SCENE_TERRAIN, SET_NEVER, {.draws = 1}, MISSING_QUERY},
      };
      for (const size_t past : full.past) asked[past].answer = full.answer;
      SceneCounts planted;
      const auto add = [](SceneSum* to, const SceneSum& sum) {
        *to = {.draws = to->draws + sum.draws, .triangles = to->triangles + sum.triangles, .corners = to->corners + sum.corners,
               .small_corners = to->small_corners + sum.small_corners, .guessed_corners = to->guessed_corners + sum.guessed_corners, .clusters = to->clusters + sum.clusters};
      };
      for (const Asked& each : asked) {
        add(&planted.asked[each.kind], each.sum);
        planted.set_draws[each.state] += 1;
        if (each.answer == SCENE_IN) {
          add(&planted.in[each.kind], each.sum);
        } else {
          add(&planted.missing[each.answer][each.kind], each.sum);
          add(&planted.missing_by_set[each.state], each.sum);
        }
      }
      if (full.answer == MISSING_CAPTURE_LIST || full.answer == MISSING_CORNER_ROOM) {
        planted.still_missing[full.answer] = {.draws = 1, .triangles = fresh_meshes[6].indices.size() / 3, .corners = fresh_meshes[6].indices.size(),
                                              .small_corners = fresh_meshes[6].indices.size()};
      }
      const auto words = [](const SceneCounts& counts) { return std::span(reinterpret_cast<const uint64_t*>(&counts), sizeof(counts) / 8); };
      const auto [counted, wanted] = std::ranges::mismatch(words(runtime.scene), words(planted));
      const bool equal = counted == words(runtime.scene).end();
      expect('k', ready && equal,
             std::format("{} full: {}", full.name, equal ? std::string("every number as planted")
                                                        : std::format("word {} is {}, planted {}", counted - words(runtime.scene).begin(), *counted, *wanted)));
    }
  }

  // l. The swaying copies of placed grass and leaves: in, and past each of their shares and lists.
  {
    const Mesh grass = make_mesh(100, 61);
    const auto set = bridge_api::MakeClusterSet(grass.indices);
    constexpr UINT INSTANCES = 6;
    struct Full {
      const char* name;
      size_t shader;
      void (*fill)();
      size_t answer;
    };
    // Views of arrays that take every id a texture can have (HIT_TEXTURE_COUNT, a layer each).
    static std::vector<ComPtr<ID3D11ShaderResourceView>> other_textures;
    {
      constexpr UINT LAYERS = D3D11_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION;
      const D3D11_TEXTURE2D_DESC layers_desc = {1, 1, 1, LAYERS, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
      ComPtr<ID3D11Texture2D> layers;
      device->CreateTexture2D(&layers_desc, nullptr, &layers);
      for (UINT ids = 0, first = 0; ids + 1 < HIT_TEXTURE_COUNT; ++first) {
        const UINT count = (ids + (LAYERS - first) + twattila::hit_textures::FIRST_ID <= HIT_TEXTURE_COUNT) ? LAYERS - first : 1;
        const CD3D11_SHADER_RESOURCE_VIEW_DESC view_desc(D3D11_SRV_DIMENSION_TEXTURE2DARRAY, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1, first, count);
        device->CreateShaderResourceView(layers.Get(), &view_desc, &other_textures.emplace_back());
        ids += count;
      }
    }
    constexpr auto take_every_id = [] {
      twattila::hit_textures::pages.Reset();
      for (const auto& view : other_textures) twattila::hit_textures::pages.Use(view.Get());
    };
    constexpr std::array CASES = {
        Full{"room", PLACED_GRASS_AT, [] {}, SCENE_IN},
        Full{"room (leaves)", PLACED_LEAVES_AT, [] {}, SCENE_IN},
        Full{"the grass's corners", PLACED_GRASS_AT, [] { runtime.grass_vertices = runtime.grass_share; }, MISSING_GRASS_SHARE},
        Full{"the leaves' share", PLACED_LEAVES_AT, [] { runtime.tree_vertices = MAX_TREE_VERTICES; }, MISSING_TREE_SHARE},
        Full{"dynamic texels", PLACED_GRASS_AT, [] { runtime.dynamic_vertices = MAX_DYNAMIC_VERTICES; }, MISSING_TEXELS},
        Full{"triangles", PLACED_GRASS_AT, [] { runtime.dynamic_triangles = bridge_api::RT_DYNAMIC_TRIANGLES; }, MISSING_TRIANGLES},
        Full{"clusters", PLACED_GRASS_AT, [] { runtime.dynamic_clusters = bridge_api::RT_DYNAMIC_CLUSTERS; }, MISSING_CLUSTERS},
        Full{"list of compact draws", PLACED_GRASS_AT, [] { runtime.compact.assign(bridge_api::RT_COMPACT_DRAWS, {}); }, MISSING_COMPACT_LIST},
        Full{"list of placements", PLACED_GRASS_AT, [] { runtime.placements.assign(bridge_api::RT_PLACEMENTS, {}); }, MISSING_PLACEMENT_LIST},
        Full{"no id for its mask", PLACED_GRASS_AT, take_every_id, MISSING_MASK},
        Full{"room (trunks), no id for a mask", PLACED_TRUNKS_AT, take_every_id, SCENE_IN},
        Full{"the trunks' room", PLACED_TRUNKS_AT, [] { runtime.trunk_vertices = MAX_TRUNK_VERTICES; }, MISSING_TREE_SHARE},
        Full{"the leaves' share, a trunk", PLACED_TRUNKS_AT, [] { runtime.tree_vertices = MAX_TREE_VERTICES; runtime.tree_corners = runtime.tree_share; }, SCENE_IN},
        Full{"the trunks' room, a leaf", PLACED_LEAVES_AT, [] { runtime.trunk_vertices = MAX_TRUNK_VERTICES; }, SCENE_IN},
        Full{"dynamic texels, a trunk", PLACED_TRUNKS_AT, [] { runtime.dynamic_vertices = MAX_DYNAMIC_VERTICES; }, MISSING_TEXELS},
    };
    for (const Full& full : CASES) {
      fresh();
      twattila::hit_textures::pages.Reset();  // a case before may have taken every id
      for (uint32_t frame = 0; frame < PLACE_TURNS * 8; ++frame) {  // its set is looked after in its turns alone
        draw(full.shader, grass, INSTANCES);
        runtime.known[runtime.last_key].frame = runtime.frame;  // as after a trace that took it
        present();
      }
      const auto* entry = held(grass);
      const bool ready = entry != nullptr && entry->remap;
      const uint64_t small_texels = ready ? entry->vertices * uint64_t{INSTANCES} : 0u;
      const uint64_t clusters = ready ? entry->clusters * uint64_t{INSTANCES} : 0u;
      full.fill();
      draw(full.shader, grass, INSTANCES);
      const size_t kind = (full.shader == PLACED_GRASS_AT) ? SCENE_GRASS : SCENE_REST;
      const SceneSum& asked = runtime.scene.asked[kind];
      const SceneSum& answer = (full.answer == SCENE_IN) ? runtime.scene.in[kind] : runtime.scene.missing[full.answer][kind];
      const SceneSum planted = {.draws = 1, .triangles = set.triangles * uint64_t{INSTANCES}, .corners = grass.indices.size() * INSTANCES, .small_corners = small_texels, .clusters = clusters};
      uint64_t draws = 0;
      for (const auto& each : runtime.scene.asked) draws += each.draws;
      const uint64_t still = runtime.scene.still_missing[MISSING_PLACEMENT_LIST].draws;
      const bool swayed = runtime.compact.size() == 1;
      const bool good = ready && std::memcmp(&asked, &planted, sizeof(planted)) == 0 && std::memcmp(&answer, &planted, sizeof(planted)) == 0 && draws == 1
                        && still == (full.answer == MISSING_PLACEMENT_LIST ? 1u : 0u) && (swayed == (full.answer == SCENE_IN));
      expect('l', good, std::format("placed plants, {}: {} triangles asked of {}, {} so answered; its set made {}, swaying {}", full.name, asked.triangles, planted.triangles,
                                    answer.triangles, ready, swayed));
    }
  }

  // l, too: trunks the wind does not move, and ones whose facts are not read, ask for nothing; their still copy stays (placed, or in its turn).
  for (const bool read : {true, false}) {
    fresh();
    const Mesh trunk = make_mesh(100, 63);
    for (uint32_t frame = 0; frame < PLACE_TURNS * 8; ++frame) {
      draw(PLACED_TRUNKS_AT, trunk, 6);
      runtime.known[runtime.last_key].frame = runtime.frame;
      present();
    }
    for (auto& [key, plant] : runtime.plants) {
      plant.sway = read ? 0.f : plant.sway;
      plant.read = read;
    }
    draw(PLACED_TRUNKS_AT, trunk, 6);
    const auto* entry = held(trunk);
    expect('l', entry != nullptr && entry->remap && runtime.plants.size() == 1 && runtime.compact.empty() && runtime.scene.asked[SCENE_REST].draws == 0
                    && runtime.known[runtime.last_key].frame == runtime.frame,
           std::format("a trunk {}: {} swaying copies, its still copy drawn {}", read ? "no wind moves" : "whose facts are not read", runtime.compact.size(),
                       runtime.known[runtime.last_key].frame == runtime.frame));
  }

  // B to E. The things in a capture.
  {
    constexpr auto STRIP = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    // A draw of so many corners; its indices in a dynamic buffer, so that a list never gets a small form.
    const auto row_of = [&](size_t corners) {
      Mesh mesh;
      for (size_t corner = 0; corner < corners; ++corner) mesh.indices.push_back(static_cast<uint32_t>(corner % points.size()));
      mesh.buffer = buffer(mesh.indices.data(), mesh.indices.size() * 4, D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DYNAMIC);
      return mesh;
    };
    // The frame's captures: their triangles and those of a thing. {0, 0} for one that does not begin where the one before ended.
    using Told = std::vector<std::array<uint32_t, 2>>;
    const auto told = [] {
      Told captures;
      uint32_t end = 0;
      for (const auto& capture : runtime.captures) {
        captures.push_back(capture.first_vertex == end ? std::array{capture.vertex_count / 3, capture.instances} : std::array{0u, 0u});
        end = capture.first_vertex + capture.vertex_count;
      }
      return captures;
    };
    const auto text = [](const Told& captures) {
      std::string line = std::format("{} captures", captures.size());
      for (const auto& [triangles, thing] : std::span(captures).first(std::min<size_t>(captures.size(), 8))) line += std::format(", {} of {}", triangles, thing);
      return line;
    };
    const auto is = [&](char letter, const char* what, const Told& wanted) {
      const Told found = told();
      expect(letter, found == wanted, std::format("{}: {}{}", what, text(found), found == wanted ? "" : "; planted " + text(wanted)));
    };
    const std::map<uint32_t, Mesh> ropes = [&] {
      std::map<uint32_t, Mesh> made_ropes;
      for (const auto& [corners, count] : tw_test::FLEET) {
        if (!made_ropes.contains(corners)) made_ropes.emplace(corners, row_of(corners));
      }
      return made_ropes;
    }();
    // Each rope has vertices of its own, as the game's: the same ones drawn again are another pass's draw, captured once (Runtime::captured_keys).
    std::map<uint32_t, INT> drawn_ropes;
    const auto draw_rope = [&](uint32_t corners) { draw(SOLDIERS_AT, ropes.at(corners), 1, STRIP, drawn_ropes[corners]++); };

    fresh();
    for (const uint32_t corners : {24u, 24u, 34u, 24u}) draw_rope(corners);
    draw(SOLDIERS_AT, row_of(300), 1);
    is('B', "ropes of 22, 22, 32, 22 triangles, a list of 100", {{44, 22}, {32, 32}, {22, 22}, {100, 100}});
    fresh();
    draw(SPRITES_AT, row_of(12), 7);
    draw(DRAWN_GRASS_AT, row_of(60), 2);
    draw(DRAWN_GRASS_AT, row_of(90), 1);
    is('B', "sprite soldiers, then two draws of grass", {{28, 0}, {70, 0}});
    fresh();
    Told fleet;
    for (const auto& [corners, count] : tw_test::FLEET) {
      for (uint32_t rope = 0; rope < count; ++rope) draw_rope(corners);
      fleet.push_back({(corners - 2) * count, corners - 2});
    }
    is('B', "the largest recorded sea battle's ropes", fleet);
    expect('B', runtime.dynamic_clusters == tw_test::FLEET_ROPES && runtime.captured_vertices == tw_test::FLEET_TRIANGLES * 3,
           std::format("their {} clusters asked for, {} corners", runtime.dynamic_clusters, runtime.captured_vertices));

    fresh();
    draw(SOLDIERS_AT, ropes.at(24), 3, STRIP);
    draw(SOLDIERS_AT, ropes.at(24), 1, STRIP);
    is('C', "three instances of a rope and one more", {{88, 22}});

    fresh();
    const Mesh man = row_of(193 * 3);
    const Mesh heavy_man = row_of(3667 * 3);
    draw(SOLDIERS_AT, man, 4);
    draw(SOLDIERS_AT, man, 1);
    draw(SOLDIERS_AT, heavy_man, 2);
    is('D', "men of 193 and 3,667 triangles", {{965, 193}, {7334, 3667}});
    expect('D', runtime.dynamic_clusters == (5 * 3) + (2 * 44), std::format("their {} clusters asked for", runtime.dynamic_clusters));
    fresh();
    draw(SOLDIERS_AT, row_of(65535 * 3), 1);
    draw(SOLDIERS_AT, row_of(65536 * 3), 1);
    is('D', "things of 65,535 triangles and one more", {{65535, 65535}, {65536, 0}});

    fresh();
    constexpr size_t LENGTHS = 832;
    constexpr uint32_t MANY = 1000;
    const uint64_t mixed_before = runtime.costs.mixed_draws;
    Told turns;
    for (uint32_t rope = 0; rope < MANY; ++rope) {
      const uint32_t corners = std::array{10u, 14u, 18u}[rope % 3];
      draw_rope(corners);
      if (rope <= LENGTHS) turns.push_back({0u, rope < LENGTHS ? corners - 2 : 0u});
      turns.back()[0] += corners - 2;
    }
    const Mesh ground = make_mesh(600, 55, D3D11_USAGE_DYNAMIC);
    draw(TERRAIN_AT, ground, 1);
    turns.push_back({1200, 0});
    is('E', "1,000 ropes of three lengths in turn, then ground", turns);
    expect('E', runtime.costs.mixed_draws - mixed_before == MANY - LENGTHS + 1, std::format("{} draws counted that share clusters with other sizes", runtime.costs.mixed_draws - mixed_before));
    log_lines.clear();
    runtime.new_static_time = 0;  // the report due
    present();
    expect('E', std::ranges::any_of(log_lines, [](const std::string& line) { return line.find("draws a frame past 832 captures") != std::string::npos; }), "the report tells them");
    // A game whose last frame had 400 captures that no size opened: those and an eighth more keep their room of the 1,024.
    fresh();
    constexpr size_t OTHERS = 400;
    runtime.other_captures = OTHERS;
    for (uint32_t rope = 0; rope < MANY; ++rope) draw_rope(std::array{10u, 14u, 18u}[rope % 3]);
    // The first rope opens one of its own, not for its size; the last one that a size opens holds the rest.
    expect('E', runtime.captures.size() == bridge_api::RT_CAPTURES - OTHERS - (OTHERS / 8) + 2 && runtime.captures.back().instances == 0,
           std::format("1,000 ropes in turn behind a frame of 400 others: {} captures", runtime.captures.size()));
    runtime.other_captures = 0;
  }

  // F. The bodies' records (R-2735).
  {
    static uint32_t bodies_asked = 0;
    static bridge_api::BodyRecord next_body = {};
    static constexpr uint32_t NO_BODY = bridge_api::RT_NO_BODY;
    host.body_record_indexed = [](ID3D11Buffer*, UINT, const action::DrawIndexedArguments&) {
      ++bodies_asked;
      return next_body;
    };
    using Bodies = std::vector<uint32_t>;
    const auto text = [](const Bodies& bodies) {
      std::string line;
      for (const uint32_t body : bodies) line += (body == NO_BODY ? std::string(" none") : std::format(" {}", body));
      return line.empty() ? std::string(" nothing") : line;
    };
    const auto draw_body = [&](size_t shader, const Mesh& mesh, UINT instances, uint32_t frame, uint32_t first) {
      next_body = {.frame = frame, .first = first};
      draw(shader, mesh, instances);
    };
    // As the request reads a list: what stands past its end has none.
    const auto of = [](const Bodies& bodies, size_t entries) {
      Bodies all = bodies;
      all.resize(std::max(entries, all.size()), NO_BODY);
      return all;
    };
    fresh();
    bodies_wanted.store(false);
    for (int frame = 0; frame < 6; ++frame) {
      for (const auto& mesh : soldiers) draw(SOLDIERS_AT, mesh, 2);
      present();
    }
    expect('F', bodies_asked == 0 && runtime.compact_bodies.empty(), std::format("nobody wants the bodies: {} draws asked", bodies_asked));
    bodies_wanted.store(true);
    // Each its own number of men: the same draw again is another pass's and captured once.
    draw_body(SOLDIERS_AT, soldiers[0], 3, 5, 0);
    draw_body(SOLDIERS_AT, soldiers[0], 4, 5, 3);         // goes on: the same entry
    draw_body(SOLDIERS_AT, soldiers[0], 5, 5, 9);         // does not
    draw_body(SOLDIERS_AT, soldiers[0], 2, 0, NO_BODY);   // not followed
    draw_body(SOLDIERS_AT, soldiers[0], 6, 0, NO_BODY);   // nor this one: the same entry
    draw_body(SOLDIERS_AT, soldiers[0], 1, 5, 500);
    draw_body(SOLDIERS_AT, soldiers[1], 2, 5, 501);       // another mesh
    Bodies instances;
    for (const auto& each : runtime.compact) instances.push_back(each.instances);
    const Bodies found = of(runtime.compact_bodies, runtime.compact.size());
    expect('F', instances == Bodies{7, 5, 8, 1, 2} && found == Bodies{0, 9, NO_BODY, 500, 501} && runtime.bodies_frame == 5,
           std::format("soldiers' draws of{} things have the first records{}", text(instances), text(found)));
    present();
    expect('F', runtime.compact_bodies.empty() && runtime.placement_bodies.empty() && runtime.capture_bodies.empty(), "a frame's end lets go of them");
    draw_body(SOLDIERS_AT, soldiers[0], 3, 6, 10);
    draw_body(SOLDIERS_AT, soldiers[1], 3, 7, 20);
    const Bodies later = of(runtime.compact_bodies, runtime.compact.size());
    expect('F', later == Bodies{NO_BODY, 20} && runtime.bodies_frame == 7, std::format("another frame's numbers go: the first records{}", text(later)));
    present();

    // Placed: its mesh's capture first, then its rows, with a swaying copy that has none; the same from a shadow map's draw.
    const Mesh grass = make_mesh(100, 64);
    draw_body(PLACED_GRASS_AT, grass, 6, 8, 40);
    const Bodies captured = of(runtime.capture_bodies, runtime.captures.size());
    expect('F', captured == Bodies{40} && (runtime.captures.empty() ? 0u : runtime.captures[0].instances) == 6, std::format("a placed mesh's capture has the first record{}", text(captured)));
    for (uint32_t frame = 0; frame < PLACE_TURNS * 8; ++frame) {
      runtime.known[runtime.last_key].frame = runtime.frame;
      present();
      draw_body(PLACED_GRASS_AT, grass, 6, 9 + frame, 50);
    }
    const Bodies placed = of(runtime.placement_bodies, runtime.placements.size());
    const Bodies swaying = of(runtime.compact_bodies, runtime.compact.size());
    expect('F', placed == Bodies{50} && swaying == Bodies{NO_BODY}, std::format("its rows{}, its swaying copy{}", text(placed), text(swaying)));
    std::array<core::SceneShader, 1> shadow = {shaders[PLACED_GRASS_AT]};
    shadow[0].cascade_keep = rows;
    shadow[0].cascade_world = true;
    scene_shaders = shadow;
    runtime.settings.casters_out_of_view = true;
    const uint32_t asked_before = bodies_asked;
    draw_body(0, grass, 6, 8 + (PLACE_TURNS * 8), 60);
    const Bodies behind = of(runtime.placement_bodies, runtime.placements.size());
    expect('F', bodies_asked == asked_before && std::ranges::find(behind, 60u) == behind.end(), std::format("a shadow map's draw is not asked for one: the placements'{}", text(behind)));
    runtime.settings.casters_out_of_view = settings.casters_out_of_view;
    scene_shaders = shaders;
    bodies_wanted.store(false);
    host.body_record_indexed = nullptr;
    present();
  }

  // A. The recorded frames' loads (coord_1218/night_1221/branch_motion/loads.txt: a frame's texels, triangles and clusters by kind) put into the
  // frame's counts in four parts a kind, a small draw of its own at the end of each part asking whether it is in; all the trunks first.
  {
    struct Load {
      const char* name;
      size_t shader;
      uint32_t texels;
      uint32_t triangles;
      uint32_t clusters;
    };
    struct Recorded {
      const char* name;
      std::array<Load, 5> loads;
    };
    constexpr std::array FRAMES = {
        Recorded{"stress_test_log2_battle", {{{"terrain", SHEETS_AT, 309000, 370000, 3064}, {"leaves", PLACED_LEAVES_AT, 463000, 182000, 4891},
                                              {"grass", DRAWN_GRASS_AT, 525000, 175000, 6044}, {"soldiers", SOLDIERS_AT, 21549000, 25153000, 243546},
                                              {"the rest", SHEETS_AT, 1610000, 536000, 6347}}}},
        Recorded{"grass_ground", {{{"terrain", SHEETS_AT, 1206000, 1351000, 11045}, {"leaves", PLACED_LEAVES_AT, 1227000, 469000, 12460},
                                   {"grass", DRAWN_GRASS_AT, 16628000, 5543000, 169888}, {"soldiers", SOLDIERS_AT, 5060000, 5715000, 64110},
                                   {"the rest", SHEETS_AT, 710000, 240000, 2913}}}},
    };
    constexpr UINT PARTS = 4;
    constexpr UINT TRUNK_DRAWS = 48;
    constexpr UINT TRUNK_INSTANCES = 100;
    const Mesh trunk = make_mesh(1500, 70);
    std::vector<Mesh> asking;
    for (uint32_t mesh = 0; mesh < std::size(FRAMES[0].loads) * PARTS; ++mesh) asking.push_back(make_mesh(20 + mesh, 71 + mesh));
    const uint32_t uvs_before = std::exchange(shared->rt_dynamic_uvs, bridge_api::RT_DYNAMIC_UVS);  // as on a card of over 20 GB
    for (const Recorded& recorded : FRAMES) {
      std::array<std::vector<bool>, 2> in;  // without swaying trunks, with them
      std::array<uint32_t, 2> trunk_texels = {};
      uint64_t trunks_missing = 0;
      uint64_t offered = 0;
      for (const size_t arm : {size_t{0}, size_t{1}}) {
        const size_t trunk_shader = (arm == 0) ? STILL_TRUNKS_AT : PLACED_TRUNKS_AT;
        fresh();
        for (uint32_t frame = 0; frame <= PLACE_TURNS * 8; ++frame) {
          const bool judged = frame == PLACE_TURNS * 8;
          for (UINT each = 0; each < (judged ? TRUNK_DRAWS : 1u); ++each) {
            draw(trunk_shader, trunk, TRUNK_INSTANCES);
            runtime.known[runtime.last_key].frame = runtime.frame;
          }
          if (judged) {
            trunk_texels[arm] = runtime.trunk_vertices;
            if (arm == 1) {
              trunks_missing = runtime.scene.missing[MISSING_TREE_SHARE][SCENE_REST].draws;
              offered = uint64_t{held(trunk)->vertices} * TRUNK_INSTANCES * TRUNK_DRAWS;
            }
          }
          for (size_t kind = 0; kind < recorded.loads.size(); ++kind) {
            const Load& load = recorded.loads[kind];
            for (UINT part = 0; part < PARTS; ++part) {
              const Mesh& mesh = asking[(kind * PARTS) + part];
              if (judged) {
                const auto triangles = static_cast<uint32_t>(mesh.indices.size() / 3);
                const uint32_t part_texels = (load.texels / PARTS) - (triangles * 3);  // the draw's own at most
                const uint32_t part_triangles = (load.triangles / PARTS) - triangles;
                const uint32_t part_clusters = (load.clusters / PARTS) - 2;
                runtime.captured_vertices += part_texels;
                runtime.dynamic_vertices += part_texels;
                runtime.dynamic_triangles += part_triangles;
                runtime.dynamic_clusters += part_clusters;
                if (load.shader == SOLDIERS_AT) {
                  runtime.unit_vertices += part_texels;
                  runtime.unit_triangles += part_triangles;
                  runtime.unit_clusters += part_clusters;
                } else if (load.shader == DRAWN_GRASS_AT) {
                  runtime.grass_vertices += part_triangles * 3;
                } else if (load.shader == PLACED_LEAVES_AT) {
                  runtime.tree_vertices += part_texels;
                  runtime.tree_corners += part_triangles * 3;
                }
              }
              const auto draws_in = [] {
                uint64_t draws = 0;
                for (const auto& sum : runtime.scene.in) draws += sum.draws;
                return draws;
              };
              const uint64_t before = draws_in();
              draw(load.shader, mesh, 1);
              if (load.shader == PLACED_LEAVES_AT) runtime.known[runtime.last_key].frame = runtime.frame;
              if (judged) in[arm].push_back(draws_in() == before + 1);
            }
          }
          present();
        }
      }
      const auto lost = std::ranges::count(in[1], false);
      const auto lost_before = std::ranges::count(in[0], false);
      const bool room = trunk_texels[0] == 0 && trunk_texels[1] <= MAX_TRUNK_VERTICES && trunk_texels[1] + (offered / TRUNK_DRAWS) > MAX_TRUNK_VERTICES && trunks_missing != 0;
      expect('A', lost_before == 0 && lost == 0 && trunk_texels[1] != 0,
             std::format("{}: of {} draws of the others {} left out without swaying trunks, {} with them; trunks {:.2f} M texels in of {:.2f} M, {} trunk draws stand still", recorded.name,
                         in[1].size(), lost_before, lost, trunk_texels[1] / 1e6, offered / 1e6, trunks_missing));
      expect('l', room, std::format("{}: the trunks fill their room and no more", recorded.name));
    }
    shared->rt_dynamic_uvs = uvs_before;
  }

  // m. A mesh whose set takes 5 frames (its making held back to the third), the report's lines and the profile's row.
  {
    fresh();
    int small_at = -1;
    std::array<uint64_t, 8> without = {};
    uint64_t after = UINT64_MAX;
    core::StartProfile();
    const auto profile_path = runtime.profile.path;
    for (int frame = 0; frame < 8; ++frame) {
      if (auto* entry = held(soldiers[1]); frame == 1 && entry != nullptr) entry->copied_frame = runtime.frame;
      draw(SOLDIERS_AT, soldiers[1], 2);
      if (small_at < 0 && !runtime.compact.empty()) small_at = frame;
      without[frame] = runtime.scene.set_draws[SET_NOT_YET];
      if (const auto* entry = held(soldiers[1]); entry != nullptr && entry->small_after) after = *entry->small_after;
      if (frame == 7) {
        runtime.new_static_time = 0;  // the report due
        runtime.profile.end_time = 0;
        log_lines.clear();
      }
      present();
    }
    const bool states = without == std::array<uint64_t, 8>{1, 1, 1, 1, 1, 0, 0, 0};
    const auto logged = [](const char* text) { return std::ranges::any_of(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }); };
    const bool lines = logged("the scene a frame: soldiers") && logged("in the fullest frame: soldiers") && logged("small forms: 1 meshes, 5 frames")
                       && logged("every draw small 5 frames after the first") && logged("the game's memory: ") && !logged("not known (no IDXGIAdapter3)");
    for (const auto& line : log_lines) {
      if (line.find("the scene ") != std::string::npos || line.find("small forms") != std::string::npos || line.find("game's memory") != std::string::npos) std::printf("    %s\n", line.c_str());
    }
    std::ifstream file(profile_path);
    std::vector<std::vector<std::string>> table;
    for (std::string line; std::getline(file, line);) {
      auto& cells = table.emplace_back();
      for (const auto cell : std::views::split(line, ',')) cells.emplace_back(cell.begin(), cell.end());
    }
    bool columns = table.size() == 9;
    for (const auto& row : table) columns = columns && row.size() == table.front().size();
    const double asked = static_cast<double>(soldiers[1].indices.size() / 3 * 2) / 1.0e6;
    // The last eight, the columns before them as they were.
    const size_t first = columns ? static_cast<size_t>(std::ranges::find(table.front(), "asked_mtriangles") - table.front().begin()) : 0u;
    columns = columns && first + 8 == table.front().size() && table.front()[26] == "light_order" && table.front().back() == "draws_no_set"
              && table[1][first] == std::format("{:.3f}", asked) && table[1][first + 1] == table[1][first] && table[1].back() == "1" && table[8].back() == "0";
    expect('m', small_at == 5 && after == 5 && states && lines && columns,
           std::format("small from frame {} on, told {}; the draws without a set right {}, the report's lines {}, the profile's columns {}", small_at, after, states, lines, columns));
  }

  // n, o. Log Details off after one counted frame, two frames later on again: that frame's profile row holds nothing (none of its
  // draws was counted), and the report's mean is over the two counted frames, not the five.
  {
    fresh();
    runtime.new_static_time = 0;  // a report now: the next one's counts begin here
    present();
    draw(SOLDIERS_AT, soldiers[1], 2);
    settings.debug_log = false;
    present();
    for (int frame = 0; frame < 2; ++frame) {
      draw(SOLDIERS_AT, soldiers[1], 2);
      present();
    }
    settings.debug_log = true;
    core::StartProfile();
    const auto profile_path = runtime.profile.path;
    draw(SOLDIERS_AT, soldiers[1], 2);
    present();
    draw(SOLDIERS_AT, soldiers[1], 2);
    const SceneSum counted = runtime.scene.asked[SCENE_SOLDIERS];
    const uint32_t frames = runtime.costs.frames + 1;
    runtime.new_static_time = 0;
    runtime.profile.end_time = 0;
    log_lines.clear();
    present();
    std::ifstream file(profile_path);
    std::vector<std::string> asked;
    size_t column = 0;
    for (std::string line; std::getline(file, line);) {
      std::vector<std::string> cells;
      for (const auto cell : std::views::split(line, ',')) cells.emplace_back(cell.begin(), cell.end());
      if (asked.empty()) {
        column = static_cast<size_t>(std::ranges::find(cells, "asked_mtriangles") - cells.begin());
      }
      asked.push_back(column < cells.size() ? cells[column] : std::string("no column"));
    }
    const std::string triangles = std::format("{:.3f}", static_cast<double>(counted.triangles) / 1.0e6);
    expect('n', asked.size() == 3 && asked[1] == "0.000" && asked[2] == triangles && triangles != "0.000",
           std::format("the profile's rows after counting came on again: {} M triangles asked, then {}; {} drawn a frame", asked.size() > 1 ? asked[1] : "none",
                       asked.size() > 2 ? asked[2] : "none", triangles));
    const std::string mean = std::format("the scene a frame: soldiers {} M triangles asked, {} M in ({} draws, ", triangles, triangles, counted.draws);
    const bool told = std::ranges::any_of(log_lines, [&](const std::string& line) { return line.find(mean) != std::string::npos; });
    expect('o', told && frames == 5, std::format("the report's mean over the counted frames of {}: \"{}...\" {}", frames, mean, told ? "told" : "not told"));
  }

  // p. A mesh's set and a still mesh carry their mask's micromaps: one index range with two masks, or one mask cut at two values, is
  //    two of them, with the same mask and cut-off one.
  {
    settings.debug_log = false;
    twattila::hit_textures::pages.Reset();  // l took every id
    const auto other_mask = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM, 0.5f);
    const core::MaskLimit low_cut = core::LimitAt(0.35f);
    enum : size_t { MOVING, MOVING_CUT, STILL, STILL_CUT, LEAVES };
    std::array<core::SceneShader, LEAVES> leaves = {shaders[NO_MASK_AT], shaders[NO_MASK_AT], shaders[STATIC_AT], shaders[STATIC_AT]};
    for (core::SceneShader& leaf : leaves) leaf.foliage = true;
    leaves[MOVING_CUT].mask_limit = leaves[STILL_CUT].mask_limit = &low_cut;
    {
      const std::unique_lock lock(runtime.mutex);
      scene_shaders = leaves;
      runtime.objects = {};
      PrepareDevice(device);
      runtime.objects.context = immediate;
    }
    // The sets two draws of one index range leave, and a frame's captures (a still mesh drawn twice is captured once).
    const auto kept_after = [&](size_t first, size_t second, ID3D11ShaderResourceView* second_mask) {
      size_t captured = 0;
      fresh();
      for (int frame = 0; frame < 8; ++frame) {
        for (const auto& [listed, view] : {std::pair{first, mask.srv.Get()}, std::pair{second, second_mask}}) {
          immediate->PSSetShaderResources(leaves[listed].mask_slot, 1, &view);
          draw(listed, soldiers[0], 1);
        }
        captured = runtime.captures.size();
        present();
      }
      return std::pair{std::ranges::count_if(runtime.cluster_meshes, [&](const auto& entry) { return entry.second.indices == soldiers[0].buffer && entry.second.remap; }), captured};
    };
    const auto same_sets = kept_after(MOVING, MOVING, mask.srv.Get()).first;
    const auto mask_sets = kept_after(MOVING, MOVING, other_mask.srv.Get()).first;
    const auto cut_sets = kept_after(MOVING, MOVING_CUT, mask.srv.Get()).first;
    const auto same_still = kept_after(STILL, STILL, mask.srv.Get()).second;
    const auto cut_still = kept_after(STILL, STILL_CUT, mask.srv.Get()).second;
    scene_shaders = shaders;
    expect('p', same_sets == 1 && mask_sets == 2 && cut_sets == 2 && same_still == 1 && cut_still == 2,
           std::format("one index range drawn twice: {} set with one mask (1), {} with two (2), {} with two cut-offs (2); still: {} mesh with one cut-off (1), {} with two (2)",
                       same_sets, mask_sets, cut_sets, same_still, cut_still));
  }

  // r, s, t, u: scene shaders of their own.
  {
    enum : size_t { TILES, GROUND, CARDS, SOLDIER, GRASS, OWN_SHADERS };
    std::array<core::SceneShader, OWN_SHADERS> own = {shaders[TERRAIN_AT], shaders[TERRAIN_AT], shaders[SPRITES_AT], shaders[SOLDIERS_AT], shaders[DRAWN_GRASS_AT]};
    own[TILES].drawn_in_passes = true;
    own[GROUND].hash = 0x5EED002A;
    own[CARDS].foliage = true;
    {
      const std::unique_lock lock(runtime.mutex);
      scene_shaders = own;
      runtime.objects = {};
      PrepareDevice(device);
      runtime.objects.context = immediate;
    }
    const Mesh tile = make_mesh(120, 71);
    const uint32_t triangles = static_cast<uint32_t>(tile.indices.size() / 3);
    const auto instance_rows = buffer(std::array<float, 256>{}.data(), 1024, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
    std::array<ComPtr<ID3D11RenderTargetView>, 3> pass_targets;
    for (auto& target : pass_targets) device->CreateRenderTargetView(colour.Get(), nullptr, &target);
    // A pass's draws of the tile: its own target, its instances in other bytes of the buffer for every draw.
    UINT rows_at = 0;
    const auto pass = [&](size_t target, size_t shader, const std::vector<UINT>& draws) {
      immediate->OMSetRenderTargets(1, pass_targets[target].GetAddressOf(), depth_view.Get());
      for (const UINT instances : draws) {
        rows_at += 16;
        immediate->IASetVertexBuffers(1, 1, instance_rows.GetAddressOf(), &STRIDE, &rows_at);
        draw(shader, tile, instances);
      }
    };
    struct Frame {
      const char* name;
      std::vector<std::pair<size_t, std::vector<UINT>>> passes;
      uint32_t instances = 0;  // in the scene
      size_t shader = TILES;
      bool full_first = false;  // no room in the first pass
    };
    const std::vector<Frame> frames = {
        {"depth, then material", {{0, {2}}, {1, {2}}}, 2},
        {"the campaign map's three passes", {{0, {2}}, {1, {2}}, {2, {2}}}, 2},
        {"two places, each in both passes", {{0, {2, 2}}, {1, {2, 2}}}, 4},
        {"a place more in the second pass", {{0, {2}}, {1, {2, 2}}}, 4},
        {"another number of instances", {{0, {2}}, {1, {3}}}, 5},
        {"the second pass alone", {{1, {2}}}, 2},
        {"no room in the first pass", {{0, {2}}, {1, {2}}, {2, {2}}}, 2, TILES, true},
        {"CONTROL a shader not said to come in passes", {{0, {2}}, {1, {2}}}, 4, GROUND},
    };
    bool good = true;
    std::string wrong;
    for (const Frame& frame : frames) {
      fresh();
      for (int repeat = 0; repeat < 6; ++repeat) {  // in its small form too, once the set is made
        for (size_t index = 0; index < frame.passes.size(); ++index) {
          if (frame.full_first && index < 2) {  // the third pass finds what the second one left
            runtime.dynamic_triangles = (index == 0) ? bridge_api::RT_DYNAMIC_TRIANGLES : 0u;
          }
          pass(frame.passes[index].first, frame.shader, frame.passes[index].second);
        }
        if (runtime.dynamic_triangles != frame.instances * triangles) {
          good = false;
          wrong += std::format("; {}, frame {}: {} triangles, not {}", frame.name, repeat, runtime.dynamic_triangles, frame.instances * triangles);
        }
        present();
      }
    }
    expect('r', good, std::format("a tile of {} triangles in one, two and three passes, {} cases of 6 frames{}", triangles, frames.size(), wrong));
    immediate->OMSetRenderTargets(1, targets.data(), depth_view.Get());

    // The shares after a frame of 500 cards in which grass and leaves asked for so many corners.
    constexpr UINT QUADS = 500;
    constexpr uint32_t CARD_CORNERS = QUADS * 6;
    const Mesh card = make_mesh(1, 72);
    const uint32_t half = bridge_api::DynamicUvs() / 2;
    struct Asked {
      uint32_t grass;
      uint32_t trees;
      std::array<uint32_t, 2> shares;  // grass's, the leaves' and soldiers'
    };
    const std::array<Asked, 5> asked = {{
        {0, 0, {half, half}},
        {half * 2, half - CARD_CORNERS, {half, half - (CARD_CORNERS / 2)}},  // all of it fits but the grass past its half: nothing is taken off it
        {half - 2500, half * 2, {half - (CARD_CORNERS / 2), half - 500}},
        {half + 1000, half - 2000, {half - 1000, half - (CARD_CORNERS / 2)}},
        {UINT32_MAX, UINT32_MAX, {half - (CARD_CORNERS / 2), half - (CARD_CORNERS / 2)}},
    }};
    bool shared = true;
    std::string shares;
    for (const Asked& row : asked) {
      fresh();
      draw(CARDS, card, QUADS);
      runtime.grass_asked = row.grass;
      runtime.tree_asked = row.trees;
      shared = shared && runtime.dynamic_triangles == QUADS * 2;
      present();
      shared = shared && std::array{runtime.grass_share, runtime.tree_share} == row.shares;
      shares += std::format("; {} / {} less than half", half - runtime.grass_share, half - runtime.tree_share);
      present();
      shared = shared && runtime.grass_share == half && runtime.tree_share == half;
    }
    runtime.capture_corners = runtime.grass_asked = runtime.tree_asked = UINT32_MAX;
    present();
    shared = shared && runtime.grass_share == half / 2 && runtime.tree_share == half / 2;
    // What asks is counted, in or left out.
    fresh();
    draw(GRASS, card, QUADS);
    runtime.grass_vertices = runtime.grass_share;
    draw(GRASS, tile, 1);
    const bool counted = runtime.grass_asked == CARD_CORNERS + (triangles * 3);
    expect('s', shared && counted,
           std::format("half of {} cut-out corners each for grass and leaves; after {} cards, by what each asked for{}; what asks counted: {}", half * 2, QUADS, shares, counted));

    const auto game_texture = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM, 0.25f);
    fresh();
    immediate->VSSetShaderResources(own[CARDS].sun_slot, 1, game_texture.srv.GetAddressOf());
    draw(CARDS, card, QUADS);
    ComPtr<ID3D11ShaderResourceView> left;
    immediate->VSGetShaderResources(own[CARDS].sun_slot, 1, &left);
    expect('t', !runtime.captures.empty() && left == game_texture.srv, std::format("the game's vertex texture after a card turned to the sun: {}", left == game_texture.srv ? "its own" : (left ? "ours" : "none")));
    ID3D11ShaderResourceView* no_view = nullptr;
    immediate->VSSetShaderResources(own[CARDS].sun_slot, 1, &no_view);

    std::array<size_t, 2> soldiers_in = {};
    for (const bool world_part : {false, true}) {
      fresh();
      world_captures = world_part;
      runtime.unit_vertices = WORLD_BASE / 4 * 3;
      draw(SOLDIER, soldiers[0], 1);
      soldiers_in[world_part ? 1 : 0] = runtime.captures.size();
      world_captures = false;
    }
    expect('u', soldiers_in[0] == 1 && soldiers_in[1] == 0,
           std::format("soldiers at three quarters of the texels before the world part: {} more in with no world part, {} with one", soldiers_in[0], soldiers_in[1]));
    scene_shaders = shaders;
  }

  // v. The rule alone.
  using Indices = std::vector<uint32_t>;
  using Content = std::vector<bridge_api::VertexContent>;
  const auto vertex_of = [](float x, float y, float z, float u, float v, uint32_t weight) {
    return bridge_api::VertexContent{std::bit_cast<uint32_t>(x), std::bit_cast<uint32_t>(y), std::bit_cast<uint32_t>(z), std::bit_cast<uint32_t>(u), std::bit_cast<uint32_t>(v), weight};
  };
  const auto once = [](Indices* indices, std::vector<std::array<float, 4>>* corners, const Content& vertex) {
    Content content;
    for (const uint32_t index : *indices) content.push_back(vertex[index]);
    return bridge_api::KeepTrianglesOnce(indices, corners, content);
  };
  {
    const Content vertex = {vertex_of(0, 0, 0, 0, 0, 0), vertex_of(1, 0, 0, 0, 0, 0), vertex_of(0, 1, 0, 0, 0, 0),
                            vertex_of(0, 0, 0, 0, 0, 0), vertex_of(1, 0, 0, 0, 0, 0), vertex_of(0, 1, 0, 0, 0, 0),
                            vertex_of(0, 0, 0, 0.5f, 0, 0), vertex_of(0, 1, 0, 0, 0, 7), vertex_of(NAN, 0, 0, 0, 0, 0)};
    struct Case {
      const char* name;
      Indices indices;
      Indices kept;
      uint32_t same_winding = 0;
    };
    const std::vector<Case> cases = {
        {"front, back, front, back", {0, 1, 2, 3, 5, 4, 4, 5, 3, 2, 1, 0}, {0, 1, 2, 4, 5, 3}, 1},
        {"one winding twice", {0, 1, 2, 4, 5, 3}, {0, 1, 2, 4, 5, 3}, 1},
        {"front and back, turned", {0, 1, 2, 5, 4, 3}, {0, 1, 2}},
        {"back first", {3, 5, 4, 0, 1, 2}, {3, 5, 4}},
        {"another UV", {0, 1, 2, 6, 5, 4}, {0, 1, 2, 6, 5, 4}},
        {"another weight", {0, 1, 2, 3, 7, 4}, {0, 1, 2, 3, 7, 4}},
        {"two equal corners", {0, 3, 1, 0, 1, 3}, {0, 3, 1, 0, 1, 3}},
        {"no number", {8, 1, 2, 8, 2, 1}, {8, 1, 2, 8, 2, 1}},
    };
    std::string wrong;
    for (const Case& each : cases) {
      Indices kept = each.indices;
      std::vector<std::array<float, 4>> corners;
      for (const uint32_t index : kept) corners.push_back({static_cast<float>(index)});
      const uint32_t same_winding = once(&kept, &corners, vertex);
      const bool together = std::ranges::equal(kept, corners, {}, {}, [](const std::array<float, 4>& corner) { return static_cast<uint32_t>(corner[0]); });
      if (kept != each.kept || !together || same_winding != each.same_winding) wrong += std::format("; {}", each.name);
    }
    expect('v', wrong.empty(), std::format("each triangle once, {} made cases, wrong: {}", cases.size(), wrong.empty() ? "none" : wrong.substr(2)));

    std::array<char, 1024> files = {};
    GetEnvironmentVariableA("RENODX_TW_GRASS_MESHES", files.data(), static_cast<DWORD>(files.size()));
    for (const auto part : std::views::split(std::string_view(files.data()), ';')) {
      if (part.empty()) continue;
      const std::string path(part.begin(), part.end());
      std::ifstream file(path, std::ios::binary);
      const auto number = [&file] {
        uint32_t value = 0;
        file.read(reinterpret_cast<char*>(&value), 4);
        return value;
      };
      const uint32_t meshes = number();
      bool half = file.good() && meshes != 0;
      std::array<uint64_t, 2> clusters = {};
      std::array<double, 2> areas = {};
      for (uint32_t mesh = 0; mesh < meshes; ++mesh) {
        const uint32_t count = number();
        const uint32_t instances = number();
        std::vector<std::array<float, 4>> corners(count);
        file.read(reinterpret_cast<char*>(corners.data()), std::streamsize{16} * count);
        half = half && file.good();
        if (!half) break;
        Indices list(count);
        std::iota(list.begin(), list.end(), 0u);
        Content content;
        for (const auto& [x, y, z, uv] : corners) content.push_back(vertex_of(x + 0.f, y + 0.f, z + 0.f, uv, 0.f, 0));
        Indices sorted = list;
        bridge_api::SortTriangles(sorted, corners);
        Indices kept = list;
        auto kept_corners = corners;
        const uint32_t same_winding = once(&kept, &kept_corners, content);
        bridge_api::SortTriangles(kept, kept_corners);
        const std::array made_sets = {bridge_api::MakeClusterSet(sorted), bridge_api::MakeClusterSet(kept)};
        half = half && made_sets[1].triangles * 2 == made_sets[0].triangles && same_winding == 0;
        for (size_t form = 0; form < made_sets.size(); ++form) {
          const auto& set = made_sets[form];
          clusters[form] += uint64_t{set.clusters} * instances;
          for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) {
            std::array<uint32_t, 4> entry = {};
            std::memcpy(entry.data(), set.data.data() + (size_t{cluster} * 16), 16);
            std::array<double, 3> low = {1e30, 1e30, 1e30};
            std::array<double, 3> high = {-1e30, -1e30, -1e30};
            for (uint32_t place = entry[0]; place < entry[0] + entry[1]; ++place) {
              for (size_t axis = 0; axis < 3; ++axis) {
                low[axis] = std::min<double>(low[axis], corners[set.remap[place]][axis]);
                high[axis] = std::max<double>(high[axis], corners[set.remap[place]][axis]);
              }
            }
            const std::array<double, 3> size = {high[0] - low[0], high[1] - low[1], high[2] - low[2]};
            areas[form] += 2.0 * instances * ((size[0] * size[1]) + (size[1] * size[2]) + (size[2] * size[0]));
          }
        }
      }
      expect('v', half && areas[1] <= areas[0] * 0.8,
             std::format("{} recorded grass meshes: exactly half the triangles each {}; clusters {} -> {}, their boxes' area x {:.3f}", meshes, half, clusters[0], clusters[1],
                         areas[1] / areas[0]));
    }
  }

  // w, x. Placed grass as the game draws it: 28 bytes a vertex in a buffer of more, a base vertex, a first index; every blade twice, front and
  // back, each with vertices of its own.
  {
    const auto grass_code_blob = Compile("float4 main(float4 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0) : SV_Position { return p + uv.xyxy + c; }", "vs_5_0");
    // The UV's rounding is the game's own captures': nearest while both of them say so.
    const bool nearest = std::ranges::all_of(std::array{"rt_capture_grass_sm4.vs_4_0.hlsl", "rt_capture_grass_sm5.vs_5_0.hlsl"}, [](const char* name) {
      std::ifstream file(std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila" / name);
      return std::string(std::istreambuf_iterator<char>(file), {}).find("#define RT_CAPTURE_UV_NEAREST") != std::string::npos;
    });
    const std::string grass_capture = std::string(nearest ? "#define RT_CAPTURE_UV_NEAREST\n" : "") +
        "#include \"./rt_capture.hlsli\"\n"
        "void main(float4 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 w : TEXCOORD0) {\n"
        "  o = 0.f; w = RtWorldUv(p.xyz + float3(1000.f * i, 0.f, 0.f), uv); }";
    const std::string beside_the_games = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila/grass_capture.hlsl").lexically_normal().string();
    const auto grass_capture_blob = Compile(grass_capture.c_str(), "vs_5_0", beside_the_games.c_str());
    const auto grass_rows_blob = Compile(
        "void main(float4 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 r[4] : TEXCOORD0) {\n"
        "  o = 0.f; r[0] = float4(1.f, 0.f, 0.f, 1000.f * i); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = p; }", "vs_5_0");
    std::array<core::SceneShader, 1> own = {shaders[PLACED_GRASS_AT]};
    own[0].hash = 0x5EED002B;
    own[0].capture_shader = span_of(grass_capture_blob.Get());
    own[0].rows_shader = span_of(grass_rows_blob.Get());
    {
      const std::unique_lock lock(runtime.mutex);
      scene_shaders = own;
      runtime.objects = {};
      PrepareDevice(device);
      runtime.objects.context = immediate;
    }
    constexpr UINT VERTEX_BYTES = 28;
    constexpr UINT BUFFER_OFFSET = 36;
    constexpr UINT BASE_VERTEX = 3;
    constexpr UINT LOWEST = 5;
    constexpr UINT FIRST_INDEX = 6;
    core::KeepGrassPictures();
    struct Field {
      Mesh mesh;  // its indices without the ones before its range
      ComPtr<ID3D11Buffer> vertices;
      ComPtr<ID3D11InputLayout> layout;
      Content content;
      std::vector<std::array<float, 4>> corners;  // by vertex, as captured
      std::vector<uint8_t> bytes;                 // of `vertices`
    };
    // A captured UV: the nearest half, a tie away from 0; what is still under 2^-14 is 0, from 65520 on it is infinite.
    const auto captured_uv = [](const std::array<float, 2>& uv) {
      std::array<uint32_t, 2> halves = {};
      for (size_t axis = 0; axis < uv.size(); ++axis) {
        const double size = std::abs(double{uv[axis]});
        int code = 0;
        if (size >= 65520.) {
          code = 0x7C00;
        } else if (size > 0.) {
          const int exponent = std::ilogb(size);
          code = ((exponent + 14) * 1024) + static_cast<int>(std::floor(std::ldexp(size, 10 - exponent) + 0.5));
        }
        halves[axis] = (std::signbit(uv[axis]) ? 0x8000u : 0u) | (code < 0x400 ? 0u : static_cast<uint32_t>(code));
      }
      return std::bit_cast<float>(halves[0] | (halves[1] << 16));
    };
    using DirectX::PackedVector::XMConvertFloatToHalf;
    using DirectX::PackedVector::XMConvertHalfToFloat;
    // `uv_bits`: floats its UVs are taken from, with both signs.
    const auto grow = [&](bool half_place, bool half_uv, uint32_t seed, D3D11_USAGE usage = D3D11_USAGE_DEFAULT, UINT bind = D3D11_BIND_VERTEX_BUFFER,
                          std::span<const uint32_t> uv_bits = {}) {
      Field field;
      const Indices fronts = shuffled(90, seed);
      field.content.assign(LOWEST, vertex_of(-9, -9, -9, 9, 9, 9));
      std::vector<Indices> triangles;
      for (size_t at = 0; at < fronts.size(); at += 3) {
        for (const bool back : {false, true}) {
          auto& triangle = triangles.emplace_back();
          for (size_t corner = 0; corner < 3; ++corner) {
            const uint32_t point = fronts[at + (back ? 2 - corner : corner)];
            const auto& [x, y, z, w] = points[point];
            std::array<float, 2> uv = {x / 61.f, -z / 61.f};
            if (!uv_bits.empty()) {
              const auto count = static_cast<uint32_t>(uv_bits.size());
              uv = {std::bit_cast<float>(uv_bits[point % count] ^ ((point / count % 2) << 31)), std::bit_cast<float>(uv_bits[((point * 5) + 3) % count] ^ ((point % 2) << 31))};
            }
            if (half_uv) {
              for (float& value : uv) value = XMConvertHalfToFloat(XMConvertFloatToHalf(value));
            }
            triangle.push_back(static_cast<uint32_t>(field.content.size()));
            // The second pair's back sways another way: both stay.
            field.content.push_back(vertex_of(x, y, z, uv[0], uv[1], static_cast<uint32_t>(y * 100.f) + ((at == 3 && back) ? 1u : 0u)));
          }
        }
      }
      for (size_t left = triangles.size(); left > 1; --left) {
        seed = (seed * 1664525u) + 1013904223u;
        std::swap(triangles[left - 1], triangles[(seed >> 8) % left]);
      }
      Indices all(FIRST_INDEX, 0u);
      for (const Indices& triangle : triangles) {
        field.mesh.indices.insert(field.mesh.indices.end(), triangle.begin(), triangle.end());
      }
      all.insert(all.end(), field.mesh.indices.begin(), field.mesh.indices.end());
      field.mesh.buffer = buffer(all.data(), all.size() * 4, D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DEFAULT);
      // The bytes: -0 for every second vertex's x of 0 (the capture above adds to x alone, so it comes out as 0).
      std::vector<uint8_t> bytes(BUFFER_OFFSET + ((BASE_VERTEX + field.content.size() + 1) * VERTEX_BYTES), 0xA5);
      for (size_t vertex = 0; vertex < field.content.size(); ++vertex) {
        const auto& content = field.content[vertex];
        std::vector<uint8_t> packed;
        const auto put = [&packed](const auto& value) {
          const auto* first = reinterpret_cast<const uint8_t*>(&value);
          packed.insert(packed.end(), first, first + sizeof(value));
        };
        for (size_t axis = 0; axis < (half_place ? 4u : 3u); ++axis) {
          float value = (axis == 3 ? 1.f : std::bit_cast<float>(content[axis]));
          if (value == 0.f && axis == 0 && vertex % 2 != 0) value = -0.f;
          if (half_place) {
            put(XMConvertFloatToHalf(value));
          } else {
            put(value);
          }
        }
        const std::array<float, 2> uv = {std::bit_cast<float>(content[3]), std::bit_cast<float>(content[4])};
        for (const float value : uv) {
          if (half_uv) {
            put(XMConvertFloatToHalf(value));
          } else {
            put(value);
          }
        }
        for (const uint32_t other : {uint32_t(vertex * 77), uint32_t(vertex * 99)}) put(other);  // its normals, the front's not the back's
        put(uint32_t{(content[5] << 24) | static_cast<uint32_t>(vertex)});
        std::ranges::copy(packed, bytes.begin() + static_cast<ptrdiff_t>(BUFFER_OFFSET + ((BASE_VERTEX + vertex) * VERTEX_BYTES)));
        field.corners.push_back({std::bit_cast<float>(content[0]), std::bit_cast<float>(content[1]), std::bit_cast<float>(content[2]), captured_uv(uv)});
      }
      field.vertices = buffer(bytes.data(), bytes.size(), bind, usage);
      field.bytes = std::move(bytes);
      // -0 is 0 to the rule.
      for (auto& content : field.content) {
        for (uint32_t& word : content) word = (word == 0x80000000u ? 0u : word);
      }
      const DXGI_FORMAT place_format = (half_place ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32_FLOAT);
      const DXGI_FORMAT uv_format = (half_uv ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R32G32_FLOAT);
      const std::array<D3D11_INPUT_ELEMENT_DESC, 5> elements = {{
          {"POSITION", 0, place_format, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"TEXCOORD", 0, uv_format, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"NORMAL", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      }};
      device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), grass_code_blob->GetBufferPointer(), grass_code_blob->GetBufferSize(), &field.layout);
      std::vector<reshade::api::input_element> told;
      for (const auto& element : elements) {
        told.push_back({.semantic = element.SemanticName, .semantic_index = element.SemanticIndex, .format = static_cast<reshade::api::format>(element.Format),
                        .buffer_binding = element.InputSlot, .offset = element.AlignedByteOffset});
      }
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = static_cast<uint32_t>(told.size()), .data = told.data()};
      OnInitGrassLayout(cmd_list->get_device(), {}, 1, &subobject, {reinterpret_cast<uint64_t>(field.layout.Get())});
      return field;
    };
    // The set with each triangle once (or the game's), made here from the mesh as drawn; its list of kept triangles.
    const auto kept_of = [&](const Field& field, bool all) {
      std::vector<std::array<float, 4>> corners;
      for (const uint32_t index : field.mesh.indices) corners.push_back(field.corners[index]);
      Indices kept = field.mesh.indices;
      if (!all) {
        once(&kept, &corners, field.content);
      }
      bridge_api::SortTriangles(kept, corners);
      return kept;
    };
    const auto set_of = [&](const Field& field, bool all) {
      std::vector<std::array<float, 3>> places;
      for (const auto& [x, y, z, w] : field.corners) places.push_back({x, y, z});
      return bridge_api::MakeClusterSet(kept_of(field, all), places);
    };
    const auto draw_field = [&](const Field& field, UINT instances) {
      immediate->IASetInputLayout(field.layout.Get());
      immediate->IASetVertexBuffers(0, 1, field.vertices.GetAddressOf(), &VERTEX_BYTES, &BUFFER_OFFSET);
      immediate->IASetIndexBuffer(field.mesh.buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
      immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      action::CommandContext<action::DrawIndexedArguments> command = {
          .cmd_list = cmd_list, .arguments = {.index_count = static_cast<uint32_t>(field.mesh.indices.size()), .instance_count = instances,
                                              .first_index = FIRST_INDEX, .vertex_offset = static_cast<int32_t>(BASE_VERTEX)}};
      Capture(command, scene_shaders[0]);
    };
    // As after a trace that took the frame's captures.
    const auto take = [&] {
      for (const auto& capture : runtime.captures) {
        auto& known = runtime.known[capture.key];
        known.frame = runtime.frame;
        known.triangles = capture.vertex_count / 3;
      }
    };
    const auto settle = [&](const Field& field) {
      for (uint32_t frame = 0; frame < PLACE_TURNS * 10; ++frame) {
        draw_field(field, 6);
        take();
        present();
      }
    };
    for (const bool half_place : {true, false}) {
      const Field field = grow(half_place, !half_place, half_place ? 81 : 82);
      const auto set = set_of(field, false);
      fresh();
      settle(field);
      const auto* entry = held(field.mesh);
      const uint32_t pairs = static_cast<uint32_t>(field.mesh.indices.size() / 6);
      const bool halved = entry != nullptr && entry->once == ONCE_DONE && set.triangles == pairs + 1 && is_set(field.mesh, set);
      const uint32_t in_set = (entry != nullptr ? entry->triangles : 0u);
      // Writes beside its vertices, then into one of them.
      const uint64_t first_byte = BUFFER_OFFSET + (uint64_t{BASE_VERTEX + LOWEST} * VERTEX_BYTES);
      const reshade::api::resource written = {reinterpret_cast<uint64_t>(field.vertices.Get())};
      const auto marked = [&] { return held(field.mesh) != nullptr && held(field.mesh)->rewritten_frame != 0; };
      OnUpdateIndicesCommand(cmd_list, nullptr, written, 0, first_byte);
      const bool missed = !marked();
      OnUpdateIndicesCommand(cmd_list, nullptr, written, first_byte + (VERTEX_BYTES * 7), 4);
      const bool heard = marked();
      settle(field);
      const bool again = !marked() && is_set(field.mesh, set);
      expect('w', halved && missed && heard && again,
             std::format("grass vertices with {}: {} triangles, {} in its set, {} asked for; a write beside its vertices heard {}, into them {}, the set made again {}",
                         half_place ? "half places and float UVs" : "float places and half UVs", pairs * 2, in_set, set.triangles, !missed, heard, again));
    }
    // The rounding's edges: 0, denormals, both sides of 2^-14 and of its ties, of 1's ties, of 2, of the largest half and of 65520, infinity.
    constexpr std::array<uint32_t, 25> EDGES = {
        0x00000000, 0x00000001, 0x007FFFFF, 0x33800000, 0x37FBA882, 0x387FEFFF, 0x387FF000, 0x387FFFFF, 0x38800000, 0x38800FFF, 0x38801000, 0x38803000, 0x3F800FFF,
        0x3F801000, 0x3F801001, 0x3F803000, 0x3FFFEFFF, 0x3FFFF000, 0x3FFFFFFF, 0x477FE000, 0x477FEFFF, 0x477FF000, 0x4E6E6B28, 0x7F7FFFFF, 0x7F800000};
    for (const bool half_uv : {false, true}) {
      const Field field = grow(true, half_uv, 94, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, EDGES);
      fresh();
      settle(field);
      const auto* entry = held(field.mesh);
      const bool good = entry != nullptr && entry->once == ONCE_DONE && is_set(field.mesh, set_of(field, false));
      expect('w', good, std::format("grass UVs at the edges of the rounding, as {}: each triangle once {}", half_uv ? "halves" : "floats", good));
    }
    std::array<char, 1024> draws = {};
    if (GetEnvironmentVariableA("RENODX_TW_GRASS_DRAWS", draws.data(), static_cast<DWORD>(draws.size())) != 0) {
      std::ifstream file(draws.data(), std::ios::binary);
      const auto number = [&file] {
        uint32_t value = 0;
        file.read(reinterpret_cast<char*>(&value), 4);
        return value;
      };
      const uint32_t meshes = number();
      uint32_t done = 0;
      uint32_t pictures = 0;
      uint32_t let_go = 0;
      uint64_t triangles = 0;
      uint64_t gone = 0;
      for (uint32_t mesh = 0; mesh < meshes; ++mesh) {
        Field field = grow(true, false, 95);  // its layout
        Indices all(FIRST_INDEX + size_t{number()}, 0u);
        const uint32_t count = number();
        file.read(reinterpret_cast<char*>(all.data() + FIRST_INDEX), static_cast<std::streamsize>((all.size() - FIRST_INDEX) * 4));
        const size_t first_byte = BUFFER_OFFSET + (BASE_VERTEX * VERTEX_BYTES);
        field.bytes.assign(first_byte + (size_t{count} * VERTEX_BYTES), 0xA5);
        file.read(reinterpret_cast<char*>(field.bytes.data() + first_byte), std::streamsize{count} * VERTEX_BYTES);
        if (!file.good()) break;
        field.mesh.indices.assign(all.begin() + FIRST_INDEX, all.end());
        field.mesh.buffer = buffer(all.data(), all.size() * 4, D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DEFAULT);
        field.vertices = buffer(field.bytes.data(), field.bytes.size(), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
        field.content.clear();
        field.corners.clear();
        for (uint32_t vertex = 0; vertex < count; ++vertex) {
          const uint8_t* const bytes = field.bytes.data() + first_byte + (size_t{vertex} * VERTEX_BYTES);
          std::array<uint16_t, 3> place = {};
          std::array<float, 2> uv = {};
          std::memcpy(place.data(), bytes, sizeof(place));
          std::memcpy(uv.data(), bytes + 8, sizeof(uv));
          // (+ 0.f: -0 as 0, as the capture's sum and the rule have it.)
          const std::array<float, 3> at = {XMConvertHalfToFloat(place[0]) + 0.f, XMConvertHalfToFloat(place[1]) + 0.f, XMConvertHalfToFloat(place[2]) + 0.f};
          field.content.push_back(vertex_of(at[0], at[1], at[2], uv[0] + 0.f, uv[1] + 0.f, bytes[27]));
          field.corners.push_back({at[0], at[1], at[2], captured_uv(uv)});
        }
        fresh();
        settle(field);
        const auto* entry = held(field.mesh);
        triangles += field.mesh.indices.size() / 3;
        gone += (entry != nullptr ? entry->gone : 0u);
        done += (entry != nullptr && entry->once == ONCE_DONE && is_set(field.mesh, set_of(field, false)) ? 1u : 0u);
        // Faster Grass's list of it (grass_once.hpp), found as its draw names it, and no more once the game writes into its vertices.
        const uint64_t drawn_key = twattila::grass_picture::Mesh{.index_buffer = field.mesh.buffer.Get(), .format = DXGI_FORMAT_R32_UINT, .first_index = FIRST_INDEX,
                                                                 .index_count = static_cast<uint32_t>(field.mesh.indices.size()), .vertices = field.vertices.Get(),
                                                                 .stride = VERTEX_BYTES, .offset = BUFFER_OFFSET, .base_vertex = static_cast<int32_t>(BASE_VERTEX)}
                                       .Key();
        const auto picture = core::FindGrassPicture(drawn_key);
        pictures += (picture.indices && size_t{picture.count} * 2 == field.mesh.indices.size() ? 1u : 0u);
        OnUpdateIndicesCommand(cmd_list, nullptr, {reinterpret_cast<uint64_t>(field.vertices.Get())}, first_byte, field.bytes.size() - first_byte);
        let_go += (core::FindGrassPicture(drawn_key).indices ? 0u : 1u);
      }
      expect('w', meshes != 0 && pictures == meshes && let_go == meshes,
             std::format("Faster Grass's lists of the recorded draws: {} of {} meshes with exactly half the triangles, {} let go after a write", pictures, meshes, let_go));
      expect('w', meshes != 0 && done == meshes && gone != 0,
             std::format("recorded grass draws: {} of {} meshes with each triangle once, {} of {} triangles went", done, meshes, gone, triangles));
    }
    enum Wrong : size_t { OTHER_BYTES, NO_LAYOUT, CARD_WRITES, WRONGS };
    constexpr std::array<GrassOnce, WRONGS> SAID = {ONCE_OTHER_BYTES, ONCE_NO_LAYOUT, ONCE_BUFFER_REFUSED};
    for (size_t wrong = 0; wrong < WRONGS; ++wrong) {
      const Field field = grow(true, false, static_cast<uint32_t>(83 + wrong), D3D11_USAGE_DEFAULT,
                               D3D11_BIND_VERTEX_BUFFER | (wrong == CARD_WRITES ? D3D11_BIND_STREAM_OUTPUT : 0));
      const auto handle = reinterpret_cast<uint64_t>(field.layout.Get());
      if (wrong == OTHER_BYTES) grass_layouts.known.at(handle).uv = 16;
      if (wrong == NO_LAYOUT) grass_layouts.known.erase(handle);
      fresh();
      settle(field);
      const auto* entry = held(field.mesh);
      const bool good = entry != nullptr && entry->once == SAID[wrong] && is_set(field.mesh, set_of(field, true));
      expect('w', good, std::format("grass {}: its triangles as the game has them {}", std::array{"bytes that are not the drawn vertices", "of an unknown layout", "in a buffer the card may write"}[wrong], good));
    }
    // Grass in a dynamic buffer is no placed mesh: captured every frame from the buffer's bytes of that frame, with all the game's triangles, so a
    // write (other grass over the same indices) leaves nothing of the old one and no half set.
    {
      const Field field = grow(true, false, 88, D3D11_USAGE_DYNAMIC);
      const Field later = grow(true, false, 89, D3D11_USAGE_DYNAMIC);
      const auto set = set_of(field, true);
      fresh();
      settle(field);
      const auto as_drawn = [&](const Field& drawn) {
        draw_field(field, 6);
        const auto* entry = held(field.mesh);
        bool right = entry != nullptr && entry->once == ONCE_NOT_YET && !entry->kept && is_set(field.mesh, set) && runtime.captures.empty() && runtime.placements.empty()
                     && runtime.compact.size() == 1 && runtime.compact[0].instances == 6;
        if (right) {
          const auto corners = read(runtime.objects.captured.Get(), runtime.compact[0].first_vertex, set.remap.size() * 6);
          for (size_t corner = 0; corner < corners.size(); ++corner) {
            auto wanted = drawn.corners[set.remap[corner % set.remap.size()]];
            wanted[0] += 1000.f * static_cast<float>(corner / set.remap.size());
            right = right && std::memcmp(&corners[corner], &wanted, 16) == 0;
          }
        }
        take();
        present();
        return right;
      };
      const bool before = as_drawn(field);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      const bool written = later.bytes.size() == field.bytes.size() && later.bytes != field.bytes
                           && SUCCEEDED(immediate->Map(field.vertices.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
      if (written) {
        std::memcpy(mapped.pData, later.bytes.data(), later.bytes.size());
        immediate->Unmap(field.vertices.Get(), 0);
      }
      const bool after = written && as_drawn(later);
      expect('w', before && after,
             std::format("grass in a dynamic buffer: captured every frame with all of its {} triangles {}, after the game wrote it anew as well {}", set.triangles, before, after));
    }
    // x. The still copy: once its set is made, captured one time more with the set's own list, in the first of the frame's draws, and not
    // while there is no room for it (its placed copies go on).
    {
      const Field field = grow(true, false, 87);
      const Indices kept = kept_of(field, false);
      fresh();
      uint32_t whole = 0;         // captures with the game's list
      uint32_t once_captured = 0;  // with the kept one
      uint32_t held_back = 0;     // frames without room for it, both draws placed
      bool corners_right = true;
      bool swaying = false;
      for (uint32_t frame = 0; frame < PLACE_TURNS * 12; ++frame) {
        const auto* before = held(field.mesh);
        const bool no_room = before != nullptr && before->remap && held_back < 6;
        if (no_room) runtime.captured_vertices = MAX_VERTICES - 100;
        runtime.camera_moving = true;  // placed every frame
        draw_field(field, 6);
        const size_t after_first = runtime.captures.size();
        draw_field(field, 4);
        if (no_room && runtime.captures.empty() && runtime.placements.size() == 2) ++held_back;
        corners_right = corners_right && runtime.captures.size() == after_first;
        for (const auto& capture : runtime.captures) {
          if (capture.vertex_count == field.mesh.indices.size()) {
            ++whole;
          } else {
            ++once_captured;
            corners_right = corners_right && capture.vertex_count == kept.size() && capture.instances == 6 && runtime.placements.size() == 1;
            const auto corners = read(runtime.objects.captured.Get(), capture.first_vertex, capture.vertex_count);
            for (size_t corner = 0; corner < std::min(corners.size(), kept.size()); ++corner) {
              corners_right = corners_right && std::memcmp(&corners[corner], &field.corners[kept[corner]], 16) == 0;
            }
          }
        }
        swaying = runtime.compact.size() == 2 && runtime.placements.size() == 2;
        ComPtr<ID3D11Buffer> bound;
        DXGI_FORMAT bound_format = DXGI_FORMAT_UNKNOWN;
        UINT bound_offset = 0;
        immediate->IAGetIndexBuffer(&bound, &bound_format, &bound_offset);
        corners_right = corners_right && bound == field.mesh.buffer;
        take();
        present();
      }
      runtime.camera_moving = false;
      expect('x', whole == 1 && once_captured == 1 && held_back == 6 && corners_right && swaying,
             std::format("a still grass copy of {} corners: captured {} times whole, {} times with its {} kept ones (right {}), {} frames without room placed as before, "
                         "swaying at the end {}", field.mesh.indices.size(), whole, once_captured, kept.size(), corners_right, held_back, swaying));
    }
    // y, z. A mesh of two draws a frame, the camera at rest, y: no room for its swaying copies: the instances of both in the rays in every frame
    // (as the helper has them: a mesh captured anew leaves what it kept of its other draws behind). z: with the grass's sway off, and with a
    // helper that takes no compact draws.
    for (const auto& [letter, sway, compact_draws] : {std::tuple{'y', true, 1u}, std::tuple{'z', false, 1u}, std::tuple{'z', true, 0u}}) {
      const Field field = grow(true, false, 91);
      settings.grass_sway = sway;
      shared->rt_compact_ok = compact_draws;
      fresh();
      std::array<uint32_t, 2> captured = {};  // whole, with the kept list
      uint32_t missing = 0;                   // frames without the second draw's instances
      bool second_in = false;
      bool swayed = false;
      for (uint32_t frame = 0; frame < PLACE_TURNS * 20; ++frame) {
        if (letter == 'y') {
          runtime.grass_vertices = runtime.grass_share;
        }
        draw_field(field, 6);
        draw_field(field, 4);
        const bool placed_now = std::ranges::find(runtime.placements, 4u, &bridge_api::RtPlacement::instances) != runtime.placements.end();
        second_in = placed_now || (second_in && runtime.captures.empty());
        missing += (second_in ? 0u : 1u);
        for (const auto& capture : runtime.captures) ++captured[capture.vertex_count == field.mesh.indices.size() ? 0 : 1];
        swayed = swayed || !runtime.compact.empty();
        take();
        present();
      }
      settings.grass_sway = true;
      shared->rt_compact_ok = 1;
      expect(letter, captured == std::array{1u, 1u} && missing == 0 && !swayed,
             std::format("still grass (sway {}, compact draws {}), the camera at rest: captured {} times whole, {} times with each triangle once, {} frames without its second "
                         "draw's instances", sway, compact_draws, captured[0], captured[1], missing));
    }
    // x. Other grass written over the same indices: the still copy is captured whole again, then once more with the new list.
    for (const bool moving_camera : {true, false}) {
      const Field field = grow(true, false, 92);
      const Field later = grow(true, false, 93);
      Field mixed = field;
      mixed.content = later.content;
      mixed.corners = later.corners;
      fresh();
      std::vector<std::array<float, 4>> last;
      std::array<uint32_t, 2> captured = {};
      const auto run = [&](uint32_t frames) {
        for (uint32_t frame = 0; frame < frames; ++frame) {
          runtime.camera_moving = moving_camera;
          draw_field(field, 6);
          for (const auto& capture : runtime.captures) {
            ++captured[capture.vertex_count == field.mesh.indices.size() ? 0 : 1];
            last = read(runtime.objects.captured.Get(), capture.first_vertex, capture.vertex_count);
          }
          take();
          present();
        }
      };
      const auto same = [&](const Field& wanted) {
        const Indices kept = kept_of(wanted, false);
        bool right = last.size() == kept.size();
        for (size_t corner = 0; right && corner < kept.size(); ++corner) right = std::memcmp(&last[corner], &wanted.corners[kept[corner]], 16) == 0;
        return right;
      };
      run(60);
      const bool before = same(field);
      immediate->UpdateSubresource(field.vertices.Get(), 0, nullptr, later.bytes.data(), 0, 0);
      OnUpdateIndicesCommand(cmd_list, nullptr, {reinterpret_cast<uint64_t>(field.vertices.Get())}, 0, UINT64_MAX);
      run(60);
      runtime.camera_moving = false;
      expect('x', before && same(mixed) && is_set(field.mesh, set_of(mixed, false)),
             std::format("camera moving {}: still copy right before {}, after other grass was written {}, its set {}; captures whole {}, once {}", moving_camera, before, same(mixed),
                         is_set(field.mesh, set_of(mixed, false)), captured[0], captured[1]));
    }
    immediate->IASetInputLayout(layout.Get());
    immediate->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
    scene_shaders = shaders;
  }
#endif

  fresh();
  {
    const std::unique_lock lock(runtime.mutex);
    scene_shaders = {};
    runtime.objects = {};
    PrepareDevice(device);
    runtime.settings = {};
    runtime.timed = false;
    runtime.logged_draws.clear();
    log_lines.clear();
  }
  bridge_api::bridge.shared = nullptr;
  bridge_api::bridge.cluster_data = nullptr;
  bridge_api::bridge.ray_tracing = ray_tracing_before;
  clip_captures = clip_before;
  host = host_before;
  immediate->ClearState();
  return failed;
}

// CPU (R-2372 M2; "cpu" alone, no bar): Capture's CPU time over 646 soldiers' draws a frame past the budget (the 12-20 stress
// replay's), their sets settled (R-2512), then over as many that all fit, with the TW host's own view and camera, in this header and
// (another exe) in the one before.
static void TimeLeftOut(ID3D11Device* device, ID3D11DeviceContext* immediate, mock::CommandList* cmd_list, bridge_api::Shared* shared) {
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
  // The small form's own conditions, so a draw left out looks its set up. The null device reads zeros back: a set without
  // triangles, settled within the first frames, its lookup a made one's.
  std::vector<uint8_t> cluster_data(16);
  bridge_api::bridge.shared = shared;
  bridge_api::bridge.cluster_data = cluster_data.data();
  shared->rt_compact_ok = 1;
  core::internal::clip_captures = false;
  const auto game_code = Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }", "vs_5_0");
  const auto capture_code = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) { o = 0.f; w = p; }", "vs_5_0");
  const std::array soldiers = {core::SceneShader{
      .hash = 0x5EED0010, .capture_shader = std::span(static_cast<const uint8_t*>(capture_code->GetBufferPointer()), capture_code->GetBufferSize()), .dynamic = true}};
  constexpr D3D11_INPUT_ELEMENT_DESC ELEMENT = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  device->CreateVertexShader(game_code->GetBufferPointer(), game_code->GetBufferSize(), nullptr, &vertex_shader);
  device->CreateInputLayout(&ELEMENT, 1, game_code->GetBufferPointer(), game_code->GetBufferSize(), &layout);
  immediate->VSSetShader(vertex_shader.Get(), nullptr, 0);
  immediate->IASetInputLayout(layout.Get());
  core::internal::scene_shaders = soldiers;
  const core::Settings settings = {.sun_shadows = true};
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.objects = {};
    core::internal::PrepareDevice(device);
    runtime.objects.context = immediate;
    runtime.settings = settings;
    runtime.address_space_capture = false;
  }
  const double ticks = tw_test::StartCpuClock();
  for (const bool fits : {false, true}) {
    std::vector<double> times;
    size_t captured = 0;
    for (int frame = 0; frame < 1200; ++frame) {
      core::Update(settings);
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.dynamic_vertices = fits ? 0 : core::internal::MAX_DYNAMIC_VERTICES;
      }
      const uint64_t start = __rdtsc();
      for (size_t index = 0; index < DRAWS; ++index) {
        action::CommandContext<action::DrawIndexedArguments> command = {
            .cmd_list = cmd_list,
            .arguments = {.index_count = fits ? 300u : 3000u, .instance_count = fits ? 1u : 40u, .first_index = static_cast<uint32_t>(index)}};
        core::internal::Capture(command, soldiers[0]);
      }
      if (frame >= 200) times.push_back(static_cast<double>(__rdtsc() - start) / ticks);
      captured = runtime.captures.size() + runtime.compact.size();
    }
    const auto found = tw_test::Times(times);
    const std::unique_lock lock(runtime.mutex);
    std::printf("CPU (not a gate) %zu draws a frame, %s: Capture %.4f ms a frame median, %.4f least of %zu (%zu in the lists, %zu meshes, %zu without a set, main view %d)\n",
                DRAWS, fits ? "all fit" : "all left out", found.median, found.least, times.size(), captured, runtime.cluster_meshes.size(),
                static_cast<size_t>(std::ranges::count_if(runtime.cluster_meshes, [](const auto& entry) { return entry.second.failed; })),
                runtime.main_view_frame == runtime.frame ? 1 : 0);
  }
}

// 12. Capture's own copy of a moved UV's registers: two draws, two buffers bound at an offset, each entry its own six places.
static bool CopiesRegisters(ID3D11Device* device, ID3D11DeviceContext* immediate, mock::CommandList* cmd_list) {
  using twattila::rt_scene::MaskSteps;
  using twattila::rt_scene::MaskTransform;
  auto& runtime = core::internal::runtime;
  const auto host_before = core::internal::host;
  const bool clip_before = std::exchange(core::internal::clip_captures, true);
  const bool ray_tracing_before = std::exchange(bridge_api::bridge.ray_tracing, true);
  core::internal::host = {.camera = [](ID3D11Buffer*, core::Camera*) { return true; },
                          .render_size = [] { return std::array<UINT, 2>{SIDE, SIDE}; },
                          .mask_uv_scales = true};
  constexpr uint32_t LEAF_HASH = 0x5EED0030;
  constexpr UINT CORNERS = 36;
  const auto buffer = [device](const void* data, size_t bytes, UINT bind, D3D11_USAGE usage) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = usage, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> made;
    device->CreateBuffer(&desc, &initial, &made);
    return made;
  };
  const auto code = Compile("float4 main(float4 p : POSITION, out float2 uv : TEXCOORD0) : SV_Position { uv = p.xy; return p; }", "vs_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  constexpr D3D11_INPUT_ELEMENT_DESC ELEMENT = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_shader);
  device->CreateInputLayout(&ELEMENT, 1, code->GetBufferPointer(), code->GetBufferSize(), &layout);
  const auto vertices = buffer(std::vector<float>(CORNERS * 4, 0.5f).data(), CORNERS * 16, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
  const auto camera = buffer(std::array<float, 64>{}.data(), 256, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT);
  const D3D11_TEXTURE2D_DESC depth_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  device->CreateTexture2D(&depth_desc, nullptr, &depth);
  device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view);
  const auto mask = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM, 1.f);
  constexpr UINT STRIDE = 16;
  constexpr UINT OFFSET = 0;
  immediate->ClearState();
  immediate->IASetInputLayout(layout.Get());
  immediate->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
  immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  immediate->VSSetShader(vertex_shader.Get(), nullptr, 0);
  immediate->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
  immediate->PSSetShaderResources(0, 1, mask.srv.GetAddressOf());
  immediate->OMSetRenderTargets(0, nullptr, depth_view.Get());
  ComPtr<ID3D11DeviceContext1> context1;
  immediate->QueryInterface(IID_PPV_ARGS(&context1));
  bool made = false;
  {
    const std::unique_lock lock(runtime.mutex);
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    core::internal::game_code[LEAF_HASH].assign(bytes, bytes + code->GetBufferSize());
    runtime.objects = {};
    made = core::internal::PrepareDevice(device);
    runtime.objects.context = immediate;
    runtime.settings = {.sun_shadows = true};
    core::internal::ForgetScene();
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.captured_vertices = 0;
    runtime.dynamic_vertices = 0;
    runtime.dynamic_triangles = 0;
    runtime.dynamic_clusters = 0;
    runtime.uv_scales.clear();
  }

  std::array<std::array<float, 4>, 64> low;
  std::array<std::array<float, 4>, 64> high;
  for (size_t i = 0; i < low.size(); ++i) {
    low[i].fill(static_cast<float>(i));
    high[i].fill(static_cast<float>(100 + i));
  }
  const auto b2 = buffer(low.data(), sizeof(low), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT);
  const auto b5 = buffer(high.data(), sizeof(high), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT);
  MaskTransform moved;
  moved.registers = {{.slot = 2, .index = 7}, {.slot = 5, .index = 3}};
  moved.steps = {{.operation = MaskSteps::Operation::CONSTANT, .left = 0}, {.operation = MaskSteps::Operation::CONSTANT, .left = 4}, {}};
  moved.matrix = {0, 2, 2, 2, 1, 2};
  const core::SceneShader leaf = {.hash = LEAF_HASH, .dynamic = true, .foliage = true, .uv_semantic = "TEXCOORD", .mask_transform = &moved, .every_draw = true};
  constexpr UINT COUNT = 16;
  action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = CORNERS, .instance_count = 1}};
  for (const auto& [first2, first5] : {std::pair{16u, 32u}, std::pair{32u, 16u}}) {
    context1->PSSetConstantBuffers1(2, 1, b2.GetAddressOf(), &first2, &COUNT);
    context1->PSSetConstantBuffers1(5, 1, b5.GetAddressOf(), &first5, &COUNT);
    core::internal::Capture(command, leaf);
  }
  std::array<std::array<float, 4>, 12> copied = {};
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = sizeof(copied), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  if (runtime.objects.uv_scales && SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &staging))) {
    const D3D11_BOX range = {.left = 0, .top = 0, .front = 0, .right = sizeof(copied), .bottom = 1, .back = 1};
    immediate->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, runtime.objects.uv_scales.Get(), 0, &range);
    if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(immediate->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(copied.data(), mapped.pData, sizeof(copied));
      immediate->Unmap(staging.Get(), 0);
    }
  }
  const bool both = runtime.uv_scales.size() == 2;
  const bool good = made && both && copied[0][0] == 23.f && copied[1][0] == 135.f && copied[6][0] == 39.f && copied[7][0] == 119.f;
  std::printf("12 %s: a moved UV's registers of two draws: %zu entries, %.0f %.0f and %.0f %.0f (23 135 and 39 119)\n", good ? "ok" : (both ? "FAIL" : "NO ENTRIES"),
              runtime.uv_scales.size(), copied[0][0], copied[1][0], copied[6][0], copied[7][0]);

  immediate->ClearState();
  {
    const std::unique_lock lock(runtime.mutex);
    core::internal::game_code.erase(LEAF_HASH);
    core::internal::ForgetScene();
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.captured_vertices = 0;
    runtime.dynamic_vertices = 0;
    runtime.dynamic_triangles = 0;
    runtime.dynamic_clusters = 0;
    runtime.uv_scales.clear();
    runtime.settings = {};
    runtime.objects = {};
    core::internal::PrepareDevice(device);
  }
  bridge_api::bridge.ray_tracing = ray_tracing_before;
  core::internal::clip_captures = clip_before;
  core::internal::host = host_before;
  return good;
}

// Every byte of `texture`'s first level (`texel_bytes` a texel).
static std::vector<uint8_t> Bytes(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* texture, UINT texel_bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return {};
  context->CopyResource(staging.Get(), texture);
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<uint8_t> bytes(size_t{desc.Width} * texel_bytes * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(&bytes[size_t{row} * desc.Width * texel_bytes], static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), size_t{desc.Width} * texel_bytes);
  }
  context->Unmap(staging.Get(), 0);
  return bytes;
}

// Part 13. `held`: DropTrace called under the anti-aliasing's lock; true then: the two threads stopped each other.
static bool SetExchanged(ID3D11Device* device, ID3D11DeviceContext* context, mock::CommandList* cmd_list, bridge_api::Shared* shared, bool held) {
  constexpr UINT DRAWN = SIDE / 2;
  constexpr UINT AO_SLOT = 5;
  namespace aa = twattila::anti_aliasing;
  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  const auto host_before = core::internal::host;
  const bounce::SunDraw sun_draw = {.shader_hash = 0x5EED0013, .ao_slot = AO_SLOT};
  action::CommandContext<action::DrawArguments> draw = {.cmd_list = cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &sun_draw};
  core::internal::host.render_size = [] { return std::array<UINT, 2>{DRAWN, DRAWN}; };
  core::internal::host.camera = [](ID3D11Buffer* buffer, core::Camera* main) {
    for (size_t axis = 0; axis < 4; ++axis) {
      main->view_projection[axis * 5] = 1.f;
      main->inverse_view_projection[axis * 5] = 1.f;
    }
    return buffer != nullptr;
  };
  const auto depth = MakeTexture(device, DXGI_FORMAT_R32_FLOAT, 0.5f);
  const auto game_ao = MakeTexture(device, DXGI_FORMAT_R32_FLOAT, 0.4f);
  // The rays' AO: a value of its own in each drawn texel, 0.9 outside them.
  const auto rays_ao = [&](UINT side) {
    std::vector<float> values(size_t{side} * side, 0.9f);
    for (UINT y = 0; y < DRAWN; ++y) {
      for (UINT x = 0; x < DRAWN; ++x) values[size_t{y} * side + x] = static_cast<float>((x * 7 + y * 13) % 101) / 128.f;
    }
    const D3D11_TEXTURE2D_DESC desc = {side, side, 1, 1, DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    const D3D11_SUBRESOURCE_DATA data = {values.data(), side * 4, 0};
    bridge_api::Texture made;
    if (SUCCEEDED(device->CreateTexture2D(&desc, &data, &made.texture))) {
      device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
      device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
    }
    return made;
  };
  const auto set_of = [&](UINT side) {
    bridge.input_width = side;
    bridge.input_height = side;
    bridge.rt_light_tile_row = side;
    bridge.rt_ambient = rays_ao(side);
    bridge.rt_visibility = MakeTexture(device, DXGI_FORMAT_R32_FLOAT, 0.25f);
  };
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Device5> device5;
  if (!depth.srv || !game_ao.srv || FAILED(device->CreateBuffer(&camera_desc, nullptr, &camera)) || FAILED(device->QueryInterface(IID_PPV_ARGS(&device5)))
      || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf())))) {
    return false;
  }
  for (auto* texture : {&bridge.rt_positions, &bridge.rt_sun, &bridge.rt_vertices}) *texture = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.shared = shared;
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
  core::Settings settings;
  settings.sun_shadows = true;
  settings.ambient_occlusion = true;
  settings.shadows_only = true;
  const bool installed_before = std::exchange(core::internal::shadows_only_installed, true);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(DRAWN), static_cast<float>(DRAWN), 0.f, 1.f};
  const auto sun_draws = [&] {
    context->RSSetViewports(1, &viewport);
    context->PSSetShaderResources(sun_draw.gbuffer_slot + 3, 1, depth.srv.GetAddressOf());
    context->PSSetShaderResources(AO_SLOT, 1, game_ao.srv.GetAddressOf());
    context->PSSetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
    core::OnSunDraw.template operator()<bounce::SunDraw>(draw);
  };
  const auto sun_draws_ao = [&] {
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(AO_SLOT, 1, &bound);
    return bound;
  };
  // A frame with its trace: the sun draws' AO as they read it.
  const auto traced_frame = [&](UINT side) {
    std::vector<uint8_t> seen;
    set_of(side);
    core::Update(settings);
    sun_draws();
    core::Occlusion(context, nullptr);
    core::internal::shadow_map.store(1);  // the casters' map, as the game's sun draws name it
    const auto bound = sun_draws_ao();
    D3D11_TEXTURE2D_DESC desc = {};
    if (bound && bound == runtime.objects.combined_srv) {
      runtime.objects.combined->GetDesc(&desc);
      seen = Bytes(device, context, runtime.objects.combined.Get(), 8);
    }
    std::printf("13 inputs of %u x %u: traced %d, the sun draws' AO %u x %u\n", side, side, runtime.traced_frame == runtime.frame ? 1 : 0, desc.Width, desc.Height);
    return (desc.Width == SIDE && desc.Height == SIDE) ? seen : std::vector<uint8_t>{};
  };

  runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
  // T17.
  const auto in_corner = traced_frame(SIDE);
  const auto sized = traced_frame(DRAWN);
  size_t right = 0;
  for (UINT y = 0; y < SIDE && in_corner.size() == size_t{SIDE} * SIDE * 8; ++y) {
    for (UINT x = 0; x < SIDE; ++x) {
      uint16_t half = 0;
      std::memcpy(&half, &in_corner[(size_t{y} * SIDE + x) * 8], 2);
      const float wanted = (x < DRAWN && y < DRAWN) ? static_cast<float>((x * 7 + y * 13) % 101) / 128.f : 0.4f;
      right += (std::abs(renodx::utils::float16::Decode(half) - wanted) < 0.001f) ? 1 : 0;
    }
  }
  const bool same = !in_corner.empty() && in_corner == sized && right == size_t{SIDE} * SIDE;
  std::printf("13 the sun draws' AO in both: %s, %zu of %u texels as meant\n", same ? "the same bytes" : "DIFFERENT", right, SIDE * SIDE);

  // T15. After a traced frame the next present: as published, then after DropTrace.
  const auto published_right = [&] {
    const bool published = core::AmbientReplaced();
    const std::unique_lock lock(runtime.mutex);
    return published == core::internal::AmbientReplacedNow();
  };
  core::Update(settings);
  const std::array before = {core::AmbientReplaced(), core::CastersSkipped()};
  core::DropTrace();
  const std::array after = {core::AmbientReplaced(), core::CastersSkipped()};
  const bool told = published_right();
  set_of(SIDE);
  bridge.failed = true;
  sun_draws();
  bridge.failed = false;
  core::internal::shadow_map.store(1);
  const bool games_ao = sun_draws_ao() == game_ao.srv;
  const bool no_shadow = core::Occlusion(context, nullptr) == nullptr && runtime.traced_frame != runtime.frame;
  const std::array refused = {core::AmbientReplaced(), core::CastersSkipped()};
  const size_t mismatches = Lines("State check: ");
  std::printf("13 AO replaced / casters out at the next present: %d %d; after DropTrace %d %d (published %s); the first trace refused %d %d, the game's AO %s, traced shadow %s; state "
              "check's lines %zu\n",
              before[0] ? 1 : 0, before[1] ? 1 : 0, after[0] ? 1 : 0, after[1] ? 1 : 0, told ? "right" : "WRONG", refused[0] ? 1 : 0, refused[1] ? 1 : 0,
              games_ao ? "at the sun draw" : "GONE", no_shadow ? "none" : "LEFT", mismatches);
  constexpr std::array<bool, 2> NEITHER = {};
  const bool dropped = before == std::array{true, true} && after == NEITHER && told && refused == NEITHER && games_ao && no_shadow && mismatches == 0;

  // The upscaler's history after an exchange; `uncounted`, `traced`: the two frames as Trace left them.
  bool all_traced = true;
  const auto restarts_history = [&](uint64_t uncounted, uint64_t traced) {
    runtime.uncounted_frame = uncounted;
    runtime.traced_frame = traced;
    core::DropTrace();
    bridge.reset_next = {};
    traced_frame(SIDE);
    all_traced = all_traced && runtime.traced_frame == runtime.frame;
    return bridge.reset_next[bridge_api::EVALUATE];
  };
  traced_frame(SIDE);
  const bool ended_wait = restarts_history(runtime.frame - 1, runtime.frame);
  const bool running_wait = restarts_history(runtime.frame, runtime.frame - 1);
  bridge.nrd_ambient = true;
  runtime.paths_replace = true;
  core::DropTrace();
  const bool blurs = !bridge_api::bridge.nrd_ambient;
  const bool paths_stay = core::AmbientReplaced() && !core::CastersSkipped();
  runtime.paths_replace = false;
  std::printf("13 the upscaler's history after an exchange: %s behind a wait that ended, %s in a wait (traced %d); the game's blurs %s, Path-Traced Ambient %s\n",
              ended_wait ? "STARTS AGAIN" : "goes on", running_wait ? "starts again" : "GOES ON", all_traced ? 1 : 0, blurs ? "back" : "LEFT OUT", paths_stay ? "stays" : "GONE");
  const bool history = all_traced && !ended_wait && running_wait && blurs && paths_stay;

  // T18: the sun draws on another thread (the rays' lock, the anti-aliasing's inside it), presents here. No D3D here: nothing of
  // `occlusion` is left for DropTrace to unbind.
  aa::internal::camera_watched.store(true);
  mock::Swapchain swapchain;
  swapchain.owner = cmd_list->owner;
  std::atomic<uint64_t> drawn = 0;
  std::atomic<uint64_t> presented = 0;
  bridge.failed = true;  // no trace: its request would wait for the helper
  std::thread sun([&] {
    // Beside the presents: on a busy PC all draws were over before the other thread had begun.
    while (presented.load() == 0) std::this_thread::yield();
    for (int index = 0; index < 20000; ++index) {
      sun_draws();
      ++drawn;
    }
  });
  std::thread presents([&] {
    while (drawn.load() < 20000) {
      if (held) {
        const std::unique_lock lock(aa::internal::runtime.mutex);
        core::DropTrace();
      } else {
        aa::SetWillChange(&swapchain);
        core::DropTrace();
      }
      ++presented;
    }
  });
  // Stopped: neither count moves for a second.
  bool stopped = false;
  uint64_t longest = 0;
  uint64_t last_present = 0;
  for (uint64_t since = GetTickCount64(), last_draw = 0; drawn.load() < 20000 && !stopped; Sleep(1)) {
    const uint64_t now = GetTickCount64();
    if (const uint64_t count = presented.load(); count != last_present) {
      last_present = count;
      since = now;
    }
    longest = std::max(longest, now - since);
    if (now - since > 1000) {
      last_draw = drawn.load();
      Sleep(1000);
      stopped = held ? drawn.load() == last_draw : true;
    }
  }
  std::printf("13 %llu sun draws beside %llu presents: the longest present %llu ms%s\n", drawn.load(), presented.load(), longest, stopped ? ", STOPPED" : "");
  if (stopped || held) {
    std::fflush(stdout);
    std::_Exit(stopped == held ? 0 : 1);  // the two threads can not be ended
  }
  sun.join();
  presents.join();
  helper_stop.store(true);
  SetEvent(bridge.request);
  helper.join();
  for (HANDLE* handle : {&bridge.request, &bridge.done, &bridge.process}) CloseHandle(std::exchange(*handle, nullptr));
  bridge.fence.Reset();
  bridge.ray_tracing = false;
  bridge.input_width = SIDE;
  bridge.input_height = SIDE;
  aa::internal::camera_watched.store(false);
  core::internal::shadows_only_installed = installed_before;
  core::internal::shadow_map.store(0);
  core::internal::host = host_before;
  context->ClearState();
  return same && dropped && history;
}

// 14.
static bool LightTold(ID3D11Device* device, ID3D11DeviceContext* immediate, bridge_api::Shared* shared) {
  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  const auto wrong_light = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM);
  const auto right_light = MakeTexture(device, DXGI_FORMAT_R11G11B10_FLOAT);
  bridge.rt_light = MakeTexture(device, DXGI_FORMAT_R11G11B10_FLOAT);
  bridge.rt_reflection = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT);
  ComPtr<ID3D11Device5> device5;
  if (!wrong_light.srv || !right_light.srv || !bridge.rt_light.texture || !bridge.rt_reflection.srv || FAILED(device->QueryInterface(IID_PPV_ARGS(&device5)))
      || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf())))) {
    std::printf("14 NOT SET UP\n");
    return false;
  }
  const bool ray_tracing_before = std::exchange(bridge.ray_tracing, true);
  const bool failed_before = std::exchange(bridge.failed, false);
  bridge.shared = shared;
  shared->ready = 1;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::atomic_bool helper_stop = false;
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
      shared->evaluated = 1;
      shared->done_value = shared->value;
      SetEvent(bridge.done);
    }
  });
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {};
    runtime.settings.reflections = true;
    runtime.frame = 1000;
    runtime.traced_size = {SIDE, SIDE};
    runtime.light_missing_logged = false;
  }
  constexpr uint32_t FRAMES = 10;
  // Of FRAMES frames with `light`: those the helper answered, those with the two bits, and the log's lines.
  const auto told = [&](ID3D11ShaderResourceView* light) {
    std::array<size_t, 4> counts = {};
    const size_t lines_before = Lines("light could not be copied");
    for (uint32_t index = 0; index < FRAMES; ++index) {
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.traced_frame = ++runtime.frame;
      }
      counts[0] += (core::Reflections(immediate, nullptr, light)[0] != nullptr ? 1 : 0);
      counts[1] += ((shared->rt_reflection_flags & bridge_api::RT_REFLECTION_LIGHT_MISSING) != 0u ? 1 : 0);
      counts[2] += ((shared->rt_path_flags & bridge_api::RT_REFLECTIONS_LIGHT) != 0u ? 1 : 0);
    }
    counts[3] = Lines("light could not be copied") - lines_before;
    return counts;
  };
  const std::array missing = told(wrong_light.srv.Get());
  const std::array copied = told(right_light.srv.Get());
  const std::array none = told(nullptr);
  helper_stop.store(true);
  SetEvent(bridge.request);
  helper.join();
  for (HANDLE* handle : {&bridge.request, &bridge.done, &bridge.process}) CloseHandle(std::exchange(*handle, nullptr));
  bridge.fence.Reset();
  bridge.ray_tracing = ray_tracing_before;
  bridge.failed = failed_before;
  bridge.rt_light = {};
  bridge.rt_reflection = {};
  immediate->ClearState();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {};
  }
  const bool good = missing == std::array<size_t, 4>{FRAMES, FRAMES, 0, 1} && copied == std::array<size_t, 4>{FRAMES, 0, FRAMES, 0}
                    && none == std::array<size_t, 4>{FRAMES, 0, 0, 0};
  std::printf("14 of %u frames each, answered / told that the light is missing / that it is there, log lines: a light in another format %zu %zu %zu, %zu; "
              "copied %zu %zu %zu, %zu; none %zu %zu %zu, %zu: %s\n",
              FRAMES, missing[0], missing[1], missing[2], missing[3], copied[0], copied[1], copied[2], copied[3], none[0], none[1], none[2], none[3],
              good ? "ok" : "FAIL");
  return good;
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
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
  bridge.input_width = SIDE;
  bridge.input_height = SIDE;

  if (cpu_alone) {
    bridge.ray_tracing = true;
    TimeLeftOut(device.Get(), immediate.Get(), &cmd_list, shared.get());
    std::fflush(stdout);
    std::_Exit(0);
  }

  if (argc > 1 && std::strcmp(argv[1], "small") == 0) {
    const std::string failed = SmallForms(device.Get(), immediate.Get(), &cmd_list, shared.get());
    const std::string_view wanted = (argc > 2) ? argv[2] : "";
    const bool good = (wanted.empty() ? failed.empty() : std::ranges::all_of(wanted, [&](char letter) { return failed.find(letter) != std::string::npos; }));
    std::printf("11 failed: \"%s\"%s\n", failed.c_str(), wanted.empty() ? "" : (good ? " (CONTROL caught)" : " (CONTROL NOT caught)"));
    std::_Exit(good ? 0 : 1);
  }

  if (argc > 1 && std::strcmp(argv[1], "uv_copy") == 0) {
    const bool good = CopiesRegisters(device.Get(), immediate.Get(), &cmd_list) != control;
    std::printf("%s\n", good ? "uv_copy: as expected" : "uv_copy: NOT as expected");
    std::fflush(stdout);
    std::_Exit(good ? 0 : 1);
  }

  if (argc > 1 && std::strcmp(argv[1], "exchange") == 0) {
    SetEnvironmentVariableA("RENODX_TW_STATE_CHECK", "1");  // before its first question: read once
    const bool good = SetExchanged(device.Get(), immediate.Get(), &cmd_list, shared.get(), argc > 2 && std::strcmp(argv[2], "held") == 0) != control;
    std::printf("%s\n", good ? "exchange: as expected" : "exchange: NOT as expected");
    std::fflush(stdout);
    std::_Exit(good ? 0 : 1);
  }

  if (argc > 1 && std::strcmp(argv[1], "light") == 0) {
    const bool good = LightTold(device.Get(), immediate.Get(), shared.get()) != control;
    std::printf("%s\n", good ? "light: as expected" : "light: NOT as expected");
    std::fflush(stdout);
    std::_Exit(good ? 0 : 1);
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

  CHECK(SmallForms(device.Get(), immediate.Get(), &cmd_list, shared.get()).empty());
  CHECK(CopiesRegisters(device.Get(), immediate.Get(), &cmd_list));
  CHECK(LightTold(device.Get(), immediate.Get(), shared.get()));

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
    sss::internal::extra_occlusion = [](ID3D11DeviceContext*, ID3D11ShaderResourceView*, bool high_definition) -> ID3D11ShaderResourceView* {
      ++rays_asked;
      high_definition_asked = high_definition;
      free_at_rays = Free(&sss::internal::runtime.mutex);
      return nullptr;
    };
    immediate->PSSetShaderResources(sun_draw.gbuffer_slot + 3, 1, depth.srv.GetAddressOf());
    draw.callback_data = &sun_draw;
    sss::OnSunDraw.template operator()<bounce::SunDraw>(draw);
    CHECK(rays_asked == 1 && high_definition_asked);
    const bounce::SunDraw low_draw = {.shader_hash = SUN_SHADER, .low_definition = true};
    draw.callback_data = &low_draw;
    sss::OnSunDraw.template operator()<bounce::SunDraw>(draw);
    CHECK(rays_asked == 2 && !high_definition_asked);
    draw.callback_data = &sun_draw;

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
    const bool cube_out = bound_lighting && bound_lighting != lighting && bound_lighting == runtime.objects.no_ambient_cube.constants;
    std::printf("4 the other module asked without the own lock: %d by the sun draw, %d by the ambient draw (it waited %d, the cube out after it %d)\n",
                free_at_rays ? 1 : 0, free_at_shadows ? 1 : 0, waited ? 1 : 0, cube_out ? 1 : 0);
    CHECK(free_at_rays && free_at_shadows && waited && cube_out);
    {
      std::array<float, 48> numbers = {};  // Attila's lighting_VS_PS: the environment's number first, the cube from the ninth on
      for (size_t at = 0; at < numbers.size(); ++at) numbers[at] = 1.f + static_cast<float>(at);
      const D3D11_BUFFER_DESC numbers_desc = {.ByteWidth = sizeof(numbers), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_BUFFER_DESC read_desc = {.ByteWidth = sizeof(numbers), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = numbers.data()};
      ComPtr<ID3D11Buffer> game;
      ComPtr<ID3D11Buffer> read;
      CHECK(SUCCEEDED(device->CreateBuffer(&numbers_desc, &data, &game)) && SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, &read)));
      const auto left_out = [&](ID3D11Buffer* buffer, bool environment, bool cube) {
        if (buffer == nullptr) return false;
        std::array<float, 48> wanted = numbers;
        if (environment) wanted[0] = 0.f;
        if (cube) std::fill_n(wanted.begin() + 8, 24, 0.f);
        immediate->CopyResource(read.Get(), buffer);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(immediate->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        const bool same = std::memcmp(mapped.pData, wanted.data(), sizeof(wanted)) == 0;
        immediate->Unmap(read.Get(), 0);
        return same;
      };
      const std::unique_lock lock(runtime.mutex);
      const UINT cube_before = std::exchange(core::internal::ambient_cube, 8u);
      ID3D11Buffer* const no_cube = core::internal::WithoutAmbientCube(immediate.Get(), game.Get());
      const bool cube_alone = left_out(no_cube, false, true) && !left_out(no_cube, true, false);
      const bool environment_alone = left_out(core::internal::WithoutEnvironment(immediate.Get(), game.Get()), true, false);
      const bool both = left_out(core::internal::WithoutEnvironment(immediate.Get(), no_cube), true, true);
      // Another lighting buffer of the game's in the same frame, without both: the second copy is made of the first one again.
      for (float& number : numbers) number += 100.f;
      ComPtr<ID3D11Buffer> other_game;
      CHECK(SUCCEEDED(device->CreateBuffer(&numbers_desc, &data, &other_game)));
      const bool both_of_other = left_out(core::internal::WithoutEnvironment(immediate.Get(), core::internal::WithoutAmbientCube(immediate.Get(), other_game.Get())), true, true);
      for (float& number : numbers) number -= 100.f;
      const bool alone_again = left_out(core::internal::WithoutEnvironment(immediate.Get(), game.Get()), true, false);
      core::internal::ambient_cube = cube_before;
      runtime.objects.no_environment.source.Reset();
      std::printf("4 the lighting without the cube %d, without the environment %d, without both %d, another buffer without both %d, the first buffer again %d, the game's as it was %d\n",
                  cube_alone ? 1 : 0, environment_alone ? 1 : 0, both ? 1 : 0, both_of_other ? 1 : 0, alone_again ? 1 : 0, left_out(game.Get(), false, false) ? 1 : 0);
      CHECK(cube_alone && environment_alone && both && both_of_other && alone_again && left_out(game.Get(), false, false));
    }
    sss::internal::extra_occlusion = nullptr;
    draw.callback_data = nullptr;
    immediate->ClearState();
    const std::unique_lock lock(runtime.mutex);
    runtime.paths_replace = false;
    runtime.ambient_game_lighting.Reset();
    runtime.objects.no_ambient_cube.source.Reset();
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

    // Sprite Soldiers in Ray Tracing (Off, Sun Only, Every Ray): a game where the row was On or Off comes to the new one, then starts again
    // with what the player picked. What is saved after it (-1: nothing, the default).
    const auto saved_after = [&](const char* before, const char* picked) {
      config.clear();
      rows({});
      if (before != nullptr) config[{preset, "RayTracedSpriteShadows"}] = before;
      const auto now = rows({.sprites_every_ray = true});
      if (picked != nullptr) {
        config[{preset, "RayTracedSpriteShadows"}] = picked;
        rows({.sprites_every_ray = true});
      }
      const auto found = config.find({preset, "RayTracedSpriteShadows"});
      const auto row = std::ranges::find_if(now, [](const Setting* setting) { return setting->key == "RayTracedSpriteShadows"; });
      CHECK(row != now.end() && (*row)->default_value == 2.f && (*row)->labels.size() == 3 && (*row)->value_type == renodx::utils::settings::SettingValueType::INTEGER);
      return found == config.end() ? -1 : std::atoi(found->second.c_str());
    };
    const std::array picks = {saved_after(nullptr, nullptr), saved_after("1", nullptr), saved_after("0", nullptr), saved_after("1", "1"), saved_after("1", "0")};
    std::printf("6 Sprite Soldiers in Ray Tracing, saved after the update: none %d, was On %d, was Off %d; Sun Only picked and started again %d, Off %d\n", picks[0], picks[1], picks[2], picks[3], picks[4]);
    CHECK(picks == (std::array{-1, -1, 0, 1, 0}));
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
    const auto prepare = [&](bool directional) { return bounce::internal::Prepare(immediate.Get(), device.Get(), light, light.Format, 2, directional, {}); };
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
        runtime.masks_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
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
    runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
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
