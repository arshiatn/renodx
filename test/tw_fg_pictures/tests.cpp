// The pictures AMD's and Intel's frame generation make in the real helper, against the exact middle picture (R-2908), and with the
// heat haze's distortion field (R-2906). The scene is a formula of time (scene.hlsl). What the helper shows is copied from DXGI's own
// swap chain by the two proxies (watch.hpp). Everything runs on a desktop of its own: nothing on the player's screen, no input.
// Error: mean difference to the exact middle picture in parts of the PQ range, over the whole picture and around the box (its
// outline +- 48 pixels).
// Bars (12-23, before any run; N\fg_wiring\test_5090.md):
// 1 each planted fault (motion turned, motion doubled, depth turned round) gives at least 3 x the right inputs' error around the box;
//   the last frame kept over a cut gives at least 3 x the error of the same cut with its reset. XeSS's depth: 1.15 x (after the first
//   run, 1.6 x and 1.3 x): it only widens the low-resolution motion of the nearer surface there [Intel: XeSS-FG guide "Motion
//   Vectors"], a few pixels of the 96 judged, where FSR sorts its whole motion field by it; the same inputs give the same bits.
// 2 the same inputs again: the same picture with FSR, within 5 % of the error with XeSS.
// 3 the haze (KeepHaze, the add-on's own code): with the field the error around the box is lower than without it (what players have
//   today) and than with the field's sign turned; and the whole picture's error is at most 1.25 x that without it (after the first run on
//   the screen: DLSS had 3.5 x, by a field whose way there missed by 1.5 pixels, and the box alone did not show it; FSR 1.08 x).
// 4 the field: its way back is the haze's own to 1.1e-5 of the picture (after the first run, 1.05e-5: D3D11 cuts to a half float toward 0,
//   up to 2^-17 on each axis at these offsets, 1.08e-5 together, 0.04 pixel), its way there misses by at most 2e-5.
// 5 XeSS, the marker of a HUD: composition off, within 4 pixels of its middle place.
// 6 DLSS Frame Generation: the haze as in 3 (its answers are not the same bits twice). It generates for the foreground window only: on
//   the hidden desktop it may show no generated picture, which is said and not judged; "screen" as the second argument (only on the
//   maintainer's word) runs the parts on the player's own desktop.
// 7 Streamline: a camera place left out gives its warning in the helper's log.
// 8 every picture asked for comes, but the first generated one after a cut with its reset; the helper runs to the part's end, with no
//   fault in its log (12-23: it had crashed, its last three pictures were missing, and the test passed).
// 9 h: the HUD as FSR's own picture (R-2402; tw_fg_hud's frame and its bars T3a to T3d, over the panel): layer - E0 (no panel) at most .5 x
//   (mask - E0) with brown 30 % (both blends) and black 80 % (in the signal), .75 x with black 50 % (as the game); solid: at most the
//   mask's + 1 ten-bit step. mask: the frame with its HUD and the HUD-less image beside it, the arm of a set without the HUD's opacity.
//   The rendered frame, and a menu's (without inputs, with a HUD-less image and without), within 1 ten-bit step in every pixel.
//   Planted: the motion turned (3 x E0); in the proxy (watch_fsr.cpp, run.ps1 -Fault): the picture left out, taken as not multiplied.
//   NVIDIA room for h, a and b: none. They ask what our classes hand to the makers' libraries and what comes back, no light (test/AGENTS.md, rule 3).
// 10 a: an RTX 40 or 50 with GPU scheduling off: Auto's line for FSR names what the player can do for DLSS; b: a GPU without it: no word.
// Reported: which inputs change nothing (jitter, near / far, camera place, axes, frame time), XeSS's middle between two flat SDR
// greys, the marker with composition on, the field's cost.
// tests.exe [<parts of fxdhab> [screen]] | [child <part> [screen]]: exit code = the parts that failed as bits (f 1, x 2, d 4, h 8, a 32,
// b 64), 16 not run.
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include "../no_dialogs.hpp"
#include "src/games/twattila/frame_generation.hpp"
#include "test/tw_helper_log.hpp"

#include "scene_picture.h"
#include "scene_guides.h"
#include "scene_misses.h"
#include "scene_hud.h"
#include "fg_haze.h"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX frame generation pictures test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  [log] %s\n", message); }

using Microsoft::WRL::ComPtr;
namespace bridge_api = twattila::dlaa_bridge;
namespace generation = twattila::frame_generation;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int NOT_RUN = 16;
constexpr int NOT_JUDGED = 8;  // a child's: passed, but no picture was judged (bar 6)
constexpr int FRAMES = 10;
constexpr float WALL_STEP = -12.f;
constexpr float FOCAL = 2.f;
constexpr double WHOLE_WITH_FIELD = 1.25;  // bar 3
constexpr std::string_view PARTS = "fxdhab";
constexpr std::array<int, PARTS.size()> PART_BITS = {1, 2, 4, 8, 32, 64};
constexpr std::array<UINT, 4> PANEL = {1200, 700, 2400, 1300};  // left, top, right, bottom

using Picture = std::vector<uint32_t>;

struct SceneConstants {
  float size[2] = {WIDTH, HEIGHT};
  float render[2] = {WIDTH, HEIGHT};
  float time = 0.f;
  float bent = 0.f;
  float seed = 0.f;
  float flat_grey = 0.f;
  float wall_step[2] = {WALL_STEP, 0.f};
  float box_step[2] = {28.f, -10.f};
  float box_start[2] = {1500.f, 1200.f};
  float box_half[2] = {300.f, 220.f};
  float marker[2] = {-1.f, -1.f};
  float motion_scale = 1.f;
  float depth_turned = 0.f;
};
static_assert(sizeof(SceneConstants) == 80);

// ../tw_fg_hud/hud.hlsl's.
struct PanelConstants {
  std::array<float, 4> colour = {};
  std::array<float, 4> area = {PANEL[0], PANEL[1], PANEL[2], PANEL[3]};
  float level = 0.5f;
  uint32_t as_game = 0;
  uint32_t planted = 0;
  uint32_t text = 0;
};

enum class Hud : uint32_t { NONE, MASK, LAYER };
enum class Menu : uint32_t { NONE, WITH_HUDLESS, WITHOUT };

struct Cell {
  const char* name;
  float motion_scale = 1.f;
  bool depth_turned = false;
  bool cut = false;
  bool cut_reset = false;
  float haze = 0.f;        // the picture's
  float haze_field = 0.f;  // the field's strength, 0: none handed over
  bool marker = false;
  bool composition = false;
  bool jitter = false;
  bool planes = false;
  bool place = false;
  bool axes = false;
  bool slow = false;
  bool sdr_greys = false;
  Hud hud = Hud::NONE;  // MASK, LAYER: tw_fg_hud's frame
  PanelConstants panel = {};
  Menu menu = Menu::NONE;  // the last frame's
};

struct Answer {
  bool shown = false;  // a generated picture came
  double whole = 0.;
  double box = 0.;
  double cut = 0.;  // to the nearer of the two frames
  double marker = 0.;
  double grey = 0.;
  Picture picture;
};

double Difference(uint32_t a, uint32_t b) {
  double sum = 0.;
  for (int shift = 0; shift < 30; shift += 10) sum += std::abs(static_cast<int>((a >> shift) & 1023u) - static_cast<int>((b >> shift) & 1023u));
  return sum / (3. * 1023.);
}

int Child(char part, bool screen) {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwFgPictures"};
  RegisterClassW(&window_class);
  const HWND window = CreateWindowExW(0, window_class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, window_class.hInstance, nullptr);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (window == nullptr || FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::puts("NOT RUN: no window or no device");
    return NOT_RUN;
  }
  const HANDLE copying = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, _wgetenv(L"RENODX_TW_TEST_PRESENTS_EVENT"));
  const std::wstring folder = _wgetenv(L"RENODX_TW_TEST_PRESENTS");
  const bool automatic = part == 'a' || part == 'b';
  // sl::Result's eErrorOSDisabledHWS and eErrorNoSupportedAdapterFound; the helper gets it with this process's variables.
  if (automatic) SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_DLSS_REFUSED", (part == 'a' ? L"4" : L"6"));
  const uint32_t backend = (automatic                      ? bridge_api::FG_BACKEND_AUTO
                            : (part == 'f' || part == 'h') ? bridge_api::FG_BACKEND_FSR
                            : part == 'x'                  ? bridge_api::FG_BACKEND_XESS
                                                           : bridge_api::FG_BACKEND_DLSS);
  int failures = 0;
  const auto check = [&](bool passed, const std::string& what) {
    std::printf("%s: %c %s\n", (passed ? "PASS" : "FAIL"), part, what.c_str());
    if (!passed) ++failures;
  };
  const auto helper_runs = [] {
    DWORD code = 0;
    return bridge_api::bridge.process != nullptr && GetExitCodeProcess(bridge_api::bridge.process, &code) != FALSE && code == STILL_ACTIVE;
  };
  // Bar 8, then the helper's and the window's end. `judged`: the part's code when nothing failed.
  const auto finish = [&](int judged) {
    check(helper_runs(), "the helper runs to the part's end");
    bridge_api::Shutdown();
    DestroyWindow(window);
    return (failures == 0 ? judged : 1);
  };

  ComPtr<ID3D11ComputeShader> draw_picture, draw_guides, draw_misses, draw_hud;
  device->CreateComputeShader(SCENE_HUD, sizeof(SCENE_HUD), nullptr, &draw_hud);
  device->CreateComputeShader(SCENE_PICTURE, sizeof(SCENE_PICTURE), nullptr, &draw_picture);
  device->CreateComputeShader(SCENE_GUIDES, sizeof(SCENE_GUIDES), nullptr, &draw_guides);
  device->CreateComputeShader(SCENE_MISSES, sizeof(SCENE_MISSES), nullptr, &draw_misses);
  struct Texture {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
  };
  const auto make = [&](UINT width, UINT height, DXGI_FORMAT format, const void* data = nullptr) {
    Texture made;
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * 4};
    device->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), &made.texture);
    device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
    device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
    return made;
  };
  const auto constant_buffer = [&](UINT bytes) {
    ComPtr<ID3D11Buffer> made;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    device->CreateBuffer(&desc, nullptr, &made);
    return made;
  };
  const ComPtr<ID3D11Buffer> scene_buffer = constant_buffer(sizeof(SceneConstants));
  const ComPtr<ID3D11Buffer> share_buffer = constant_buffer(16);
  const ComPtr<ID3D11Buffer> panel_buffer = constant_buffer(sizeof(PanelConstants));
  const Texture picture = make(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM);
  const Texture hudless = make(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM);
  const Texture misses = make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R32G32B32A32_FLOAT);
  // The haze as the game's: an 8-bit half-size texture, x and y round 127. One drawn over the whole of it, one over its render corner.
  std::array<Texture, 2> hazes;
  for (int half = 0; half < 2; ++half) {
    std::vector<uint32_t> texels(size_t{WIDTH / 2} * (HEIGHT / 2), 0xFFFFu);
    const UINT width = WIDTH / 2 >> half, height = HEIGHT / 2 >> half;
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const double u = (x + 0.5) / width * 16., v = (y + 0.5) / height * 9.;
        const auto code = [](double value) { return static_cast<uint32_t>(std::lround(127. + (110. * value))); };
        texels[(size_t{y} * (WIDTH / 2)) + x] = code(std::sin((v * 2.6) + (u * 0.7))) | (code(std::sin((u * 2.2) - (v * 1.1) + 1.)) << 8);
      }
    }
    hazes[half] = make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R8G8B8A8_UNORM, texels.data());
  }
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &sampler);

  // frame_generation.hpp as its add-on has it after a HUD-less image was drawn; its shaders are not run here.
  float field_strength = 1.f;
  {
    auto& objects = generation::internal::state.objects;
    ComPtr<ID3DBlob> vertex, pixel;
    constexpr char CODE[] = "float4 vs() : SV_POSITION { return 0; } float4 ps() : SV_TARGET { return 0; }";
    D3DCompile(CODE, sizeof(CODE) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vertex, nullptr);
    D3DCompile(CODE, sizeof(CODE) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &pixel, nullptr);
    device.As(&objects.device);
    const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    objects.device->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &objects.context_state);
    device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &objects.vertex_shader);
    device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &objects.pixel_shader);
    objects.hdr10_pixel_shader = objects.pixel_shader;
    objects.sampler = sampler;
    objects.injection = constant_buffer(16);
    generation::Update({.multiplier = 2});
    generation::InstallHaze({.code = FG_HAZE, .strength = &field_strength});
  }

  const auto dispatch = [&](ID3D11ComputeShader* shader, const SceneConstants& constants, std::array<ID3D11UnorderedAccessView*, 4> outputs, UINT width, UINT height, int half) {
    const float share = (half != 0 ? 0.5f : 1.f);
    const std::array<float, 4> shares = {1.f, 1.f, share, share};
    context->UpdateSubresource(scene_buffer.Get(), 0, nullptr, &constants, 0, 0);
    context->UpdateSubresource(share_buffer.Get(), 0, nullptr, shares.data(), 0, 0);
    ID3D11ShaderResourceView* inputs[] = {hazes[half].srv.Get(), (shader == draw_misses.Get() ? bridge_api::bridge.fg_haze.srv.Get() : nullptr)};
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetConstantBuffers(0, 1, scene_buffer.GetAddressOf());
    context->CSSetConstantBuffers(12, 1, share_buffer.GetAddressOf());
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    context->CSSetShaderResources(0, 2, inputs);
    context->CSSetUnorderedAccessViews(0, 4, outputs.data(), nullptr);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    context->ClearState();
  };
  // tw_fg_hud's frame into `picture`, its scene alone into `hudless`, the panel's opacity into `opacity` (null: not kept).
  const auto dispatch_hud = [&](const SceneConstants& constants, const PanelConstants& panel, ID3D11UnorderedAccessView* opacity) {
    context->UpdateSubresource(scene_buffer.Get(), 0, nullptr, &constants, 0, 0);
    context->UpdateSubresource(panel_buffer.Get(), 0, nullptr, &panel, 0, 0);
    const std::array<ID3D11Buffer*, 2> buffers = {scene_buffer.Get(), panel_buffer.Get()};
    const std::array<ID3D11UnorderedAccessView*, 6> outputs = {picture.uav.Get(), nullptr, nullptr, nullptr, hudless.uav.Get(), opacity};
    context->CSSetShader(draw_hud.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
    context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
    context->ClearState();
  };
  const auto read = [&](ID3D11Texture2D* source, auto take) {
    D3D11_TEXTURE2D_DESC desc = {};
    source->GetDesc(&desc);
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->CopyResource(staging.Get(), source);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    for (UINT y = 0; y < desc.Height; ++y) take(y, static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
    context->Unmap(staging.Get(), 0);
  };
  const auto exact = [&](const SceneConstants& constants, int half, const Cell& cell) {
    if (cell.hud != Hud::NONE) {
      dispatch_hud(constants, cell.panel, nullptr);
    } else {
      dispatch(draw_picture.Get(), constants, {picture.uav.Get()}, WIDTH, HEIGHT, half);
    }
    Picture result(size_t{WIDTH} * HEIGHT);
    read(picture.texture.Get(), [&](UINT y, const uint8_t* row) { std::memcpy(result.data() + (size_t{y} * WIDTH), row, WIDTH * 4); });
    return result;
  };

  uint32_t frame_index = 0;
  uint32_t taken = 0;  // of the proxies' files
  bool place_left_out = false;
  const uint32_t upscaler = (part == 'd' ? bridge_api::UPSCALER_FSR : bridge_api::UPSCALER_DLSS);
  double field_ms = 0.;
  bridge_api::first_answer_ms = 300000;
  // One frame of `cell` through the helper. False: not presented.
  const auto present = [&](const Cell& cell, SceneConstants constants, int half, int frame, bool reset, bool copy) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, false, DXGI_FORMAT_R10G10B10A2_UNORM, false, upscaler, backend, 0u, false,
                             {.fg_haze = true, .fg_hud_alpha = cell.hud == Hud::LAYER})) {
      return false;
    }
    const UINT render_width = WIDTH >> half, render_height = HEIGHT >> half;
    constants.render[0] = static_cast<float>(render_width);
    constants.render[1] = static_cast<float>(render_height);
    constants.motion_scale = cell.motion_scale;
    constants.depth_turned = (cell.depth_turned ? 1.f : 0.f);
    bridge_api::BeforeSharedWrites(context.Get());
    dispatch(draw_guides.Get(), constants, {nullptr, bridge_api::bridge.depth.uav.Get(), bridge_api::bridge.motion.uav.Get()}, render_width, render_height, half);
    if (cell.hud != Hud::NONE) {
      dispatch_hud(constants, cell.panel, (cell.hud == Hud::LAYER ? bridge_api::bridge.fg_hud_alpha.uav.Get() : nullptr));
    } else {
      dispatch(draw_picture.Get(), constants, {picture.uav.Get()}, WIDTH, HEIGHT, half);
      constants.marker[0] = -1000.f;
      dispatch(draw_picture.Get(), constants, {hudless.uav.Get()}, WIDTH, HEIGHT, half);
    }
    context->CopyResource(bridge_api::bridge.fg_frame.Get(), picture.texture.Get());
    context->CopyResource(bridge_api::bridge.fg_hudless.Get(), hudless.texture.Get());
    bool haze = false;
    if (cell.haze_field != 0.f) {
      // The output pass's bindings, then the add-on's own code.
      field_strength = cell.haze_field;
      context->UpdateSubresource(share_buffer.Get(), 0, nullptr, std::array<float, 4>{1.f, 1.f, (half != 0 ? 0.5f : 1.f), (half != 0 ? 0.5f : 1.f)}.data(), 0, 0);
      context->PSSetShaderResources(0, 1, hazes[half].srv.GetAddressOf());
      context->PSSetSamplers(3, 1, sampler.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, share_buffer.GetAddressOf());
      generation::internal::state.kept = true;
      ComPtr<ID3D11Query> clock, begin, end;
      const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT}, stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
      device->CreateQuery(&disjoint_desc, &clock);
      device->CreateQuery(&stamp_desc, &begin);
      device->CreateQuery(&stamp_desc, &end);
      if (copy) {
        context->Begin(clock.Get());
        context->End(begin.Get());
      }
      generation::KeepHaze(context.Get());
      if (copy) {
        context->End(end.Get());
        context->End(clock.Get());
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT rate = {};
        UINT64 from = 0, to = 0;
        while (context->GetData(clock.Get(), &rate, sizeof(rate), 0) == S_FALSE) Sleep(1);
        context->GetData(begin.Get(), &from, sizeof(from), 0);
        context->GetData(end.Get(), &to, sizeof(to), 0);
        if (rate.Disjoint == FALSE) field_ms = static_cast<double>(to - from) * 1000. / static_cast<double>(rate.Frequency);
      }
      haze = std::exchange(generation::internal::state.haze, false);
      ComPtr<ID3D11ShaderResourceView> still;
      context->PSGetShaderResources(0, 1, &still);
      if (!haze || still != hazes[half].srv) check(false, std::string(cell.name) + ": KeepHaze wrote no field or left other bindings");
      context->ClearState();
    }
    // The camera slides along the far wall (100 m) as the wall does over the picture.
    const float step = -WALL_STEP * 100.f / (FOCAL * HEIGHT * 0.5f);
    const float x = static_cast<float>(frame) * step;
    constexpr float RATIO = static_cast<float>(HEIGHT) / static_cast<float>(WIDTH);
    constexpr float DEPTH_SCALE = 2000.f / 1999.f;
    bridge_api::FrameRequest request = {.window = window, .multiplier = 2, .hud_recomposition = cell.composition, .sdr_output = cell.sdr_greys, .hudless = true, .inputs = true,
                                        .frame_index = ++frame_index, .width = render_width, .height = render_height, .reset = reset,
                                        .view_to_clip = {FOCAL * RATIO, 0, 0, 0, 0, FOCAL, 0, 0, 0, 0, DEPTH_SCALE, 1, 0, 0, -DEPTH_SCALE, 0},
                                        .camera = {x, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, .near_plane = 1.f, .far_plane = 2000.f};
    request.haze = haze;
    request.hud_alpha = cell.hud == Hud::LAYER;
    if (copy && cell.menu != Menu::NONE) {
      request.inputs = false;
      request.hudless = cell.menu == Menu::WITH_HUDLESS;
      request.hud_alpha = false;
    }
    request.view_projection = request.view_to_clip;
    request.view_projection[12] = -x * request.view_to_clip[0];
    request.previous_view_projection = request.view_projection;
    if (!reset) request.previous_view_projection[12] = -(x - step) * request.view_to_clip[0];
    if (cell.jitter) {
      request.jitter_x = 0.31f;
      request.jitter_y = -0.23f;
    }
    if (cell.planes) {
      request.near_plane = 0.1f;
      request.far_plane = 30000.f;
    }
    if (cell.place) request.world = {1000.f, 20.f, -700.f};
    if (cell.axes) request.camera = {x, 0, 0, 0, 0, -1, 0, 1, 0, 1, 0, 0};
    if (place_left_out) request.camera[0] = FLT_MAX;
    if (copy) SetEvent(copying);
    const bool shown = bridge_api::PresentFrame(context.Get(), request);
    context->Flush();
    return shown;
  };
  // FRAMES frames of `cell`; the pictures shown of the last one, at most two (none: a frame was not presented).
  const auto play = [&](const Cell& cell, int half, const auto& at) {
    for (int frame = 0; frame < FRAMES; ++frame) {
      const bool last = frame == FRAMES - 1;
      if (last) Sleep(150);  // the frames before are all shown
      // The first frame waits for a new chain (SDR and HDR10 have one each).
      const ULONGLONG begun = GetTickCount64();
      while (!present(cell, at(static_cast<float>(frame)), half, frame, frame == 0 || (last && cell.cut_reset), last)) {
        if (frame != 0 || !helper_runs() || GetTickCount64() - begun > 15000) return std::vector<Picture>{};
        Sleep(30);
      }
      Sleep(cell.slow ? 120 : 45);
    }
    std::vector<Picture> shown;
    const ULONGLONG asked = GetTickCount64();
    while (shown.size() < 2 && GetTickCount64() - asked < 3000) {
      const std::wstring name = folder + L"\\p_" + std::to_wstring(taken) + L".raw";
      if (GetFileAttributesW(name.c_str()) == INVALID_FILE_ATTRIBUTES) {
        Sleep(10);
        continue;
      }
      Picture taken_picture(size_t{WIDTH} * HEIGHT);
      if (FILE* file = _wfopen(name.c_str(), L"rb"); file != nullptr) {
        std::fread(taken_picture.data(), 4, taken_picture.size(), file);
        std::fclose(file);
      }
      DeleteFileW(name.c_str());
      ++taken;
      shown.push_back(std::move(taken_picture));
    }
    ResetEvent(copying);
    return shown;
  };
  const auto run = [&](const Cell& cell, int half) {
    SceneConstants constants = {.bent = cell.haze};
    const auto at = [&](float time) {
      SceneConstants moment = constants;
      moment.time = time;
      if (cell.marker) {
        moment.marker[0] = 700.f + (time * 40.f);
        moment.marker[1] = 500.f;
      }
      if (cell.sdr_greys) moment.flat_grey = (time > FRAMES - 1.5f ? 0.7f : 0.3f);
      if (cell.cut && time > FRAMES - 1.5f) {
        moment.seed = 1.7f;
        moment.box_start[0] = 2600.f;
      }
      return moment;
    };
    Answer answer;
    std::vector<Picture> shown = play(cell, half, at);
    const Picture now = exact(at(FRAMES - 1.f), half, cell);
    const Picture before = exact(at(FRAMES - 2.f), half, cell);
    const Picture middle = exact(at(FRAMES - 1.49f - 0.01f), half, cell);
    const auto mean = [&](const Picture& a, const Picture& b) {
      double sum = 0.;
      for (size_t index = 0; index < a.size(); index += 7) sum += Difference(a[index], b[index]);
      return sum / static_cast<double>((a.size() + 6) / 7);
    };
    if (shown.empty()) return answer;
    // The rendered frame is the one shown last; the generated one before it.
    const double real = mean(shown.back(), now);
    if (!cell.marker && !cell.composition && real > 0.002) std::printf("  %s: the last picture shown differs from its frame by %.5f\n", cell.name, real);
    answer.shown = shown.size() >= 2;
    if (!answer.shown) return answer;
    answer.picture = std::move(shown.front());
    const Picture& made = answer.picture;
    answer.whole = mean(made, middle);
    const SceneConstants centre = at(FRAMES - 1.5f);
    const float box_x = centre.box_start[0] + (centre.box_step[0] * centre.time), box_y = centre.box_start[1] + (centre.box_step[1] * centre.time);
    double sum = 0.;
    size_t count = 0;
    double marker_sum = 0.;
    size_t marker_count = 0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const float away = std::max(std::abs(static_cast<float>(x) + 0.5f - box_x) - centre.box_half[0], std::abs(static_cast<float>(y) + 0.5f - box_y) - centre.box_half[1]);
        const size_t index = (size_t{y} * WIDTH) + x;
        if (std::abs(away) < 48.f) {
          sum += Difference(made[index], middle[index]);
          ++count;
        }
        if (cell.marker && y > 440 && y < 560 && (made[index] & 0x3FFFFFFFu) >= 0x3E0F83E0u && (made[index] & 1023u) > 980u) {
          marker_sum += x + 0.5;
          ++marker_count;
        }
      }
    }
    answer.box = sum / static_cast<double>(count);
    answer.cut = std::min(mean(made, now), mean(made, before));
    if (cell.marker) answer.marker = (marker_count != 0 ? marker_sum / static_cast<double>(marker_count) : 0.) - centre.marker[0];
    if (cell.sdr_greys) answer.grey = static_cast<double>(made[(size_t{HEIGHT / 2} * WIDTH) + (WIDTH / 2)] & 1023u) / 1023.;
    if (const wchar_t* keep = _wgetenv(L"RENODX_TW_TEST_KEEP"); keep != nullptr) {
      // The generated picture round the box, as raw 1024 x 768 crops for a look.
      const std::string name = std::string(cell.name) + (half != 0 ? "_50" : "_100");
      for (const auto& [suffix, source] : {std::pair{"_made", &made}, std::pair{"_exact", &middle}}) {
        std::ofstream file(std::wstring(keep) + L"\\" + static_cast<wchar_t>(part) + L"_" + std::wstring(name.begin(), name.end()) + (suffix[1] == 'm' ? L"_made.raw" : L"_exact.raw"), std::ios::binary);
        for (int y = 0; y < 768; ++y) file.write(reinterpret_cast<const char*>(source->data() + ((static_cast<size_t>(box_y) - 384 + y) * WIDTH) + static_cast<size_t>(box_x) - 512), 4096);
      }
    }
    return answer;
  };

  const ULONGLONG asked = GetTickCount64();
  if (part == 'd') {
    // DLSS Frame Generation wants the foreground window, which a program started in the background may take only through the
    // foreground thread's input queue.
    const DWORD foreground_thread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const bool attached = foreground_thread != 0 && AttachThreadInput(GetCurrentThreadId(), foreground_thread, TRUE) != FALSE;
    BringWindowToTop(window);
    SetForegroundWindow(window);
    if (attached) AttachThreadInput(GetCurrentThreadId(), foreground_thread, FALSE);
    constexpr std::array<float, 16> VIEW_TO_CLIP = {FOCAL * 0.5625f, 0, 0, 0, 0, FOCAL, 0, 0, 0, 0, 1.0005f, 1, 0, 0, -1.0005f, 0};
    bool watched = false;
    while (!watched && GetTickCount64() - asked < 300000) {
      if (bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, false, DXGI_FORMAT_R10G10B10A2_UNORM, false, upscaler, backend, 0u, false, {.fg_haze = true})) {
        watched = bridge_api::Evaluate(context.Get(), WIDTH, HEIGHT, 0.f, 0.f, true, 0u, nullptr, &VIEW_TO_CLIP);
      }
      Sleep(20);
    }
    if (!watched) {
      std::printf("NOT RUN: FSR's upscaler did not run: %s\n", bridge_api::bridge.status.c_str());
      bridge_api::Shutdown();
      return NOT_RUN;
    }
  }
  // Its start beside the first requests.
  const Cell plain = {.name = "right inputs"};
  // Streamline looks at the first constants it gets, and only at those.
  place_left_out = part == 'd';
  while (!present(plain, {}, 0, 0, true, false)) {
    if (bridge_api::FrameGenerationFailed() || GetTickCount64() - asked > 300000) {
      std::printf("NOT RUN: %s | %s\n", bridge_api::bridge.status.c_str(), bridge_api::FrameGenerationStatus().c_str());
      bridge_api::Shutdown();
      return NOT_RUN;
    }
    Sleep(30);
  }
  place_left_out = false;
  if (automatic) {
    const std::string status = bridge_api::FrameGenerationStatus();
    std::printf("  status: %s\n", status.c_str());
    check(bridge_api::FrameGenerationBackend() == bridge_api::FG_BACKEND_FSR, "Auto runs FSR's");
    check((status.find("For DLSS" + std::string(part == 'a' ? ": turn on Hardware-accelerated GPU Scheduling" : "")) != std::string::npos) == (part == 'a'),
          (part == 'a' ? "GPU scheduling off: the line names it" : "a GPU without DLSS Frame Generation: no word of it"));
    return finish(0);
  }
  if (part == 'h') {
    constexpr std::array<float, 4> BROWN = {0.35f, 0.2f, 0.1f, 0.3f};
    constexpr std::array<float, 4> SOLID = {0.35f, 0.2f, 0.1f, 1.f};
    constexpr std::array<float, 4> BLACK_DEEP = {0.f, 0.f, 0.f, 0.8f};
    constexpr std::array<float, 4> BLACK_HALF = {0.f, 0.f, 0.f, 0.5f};
    const auto at = [](float time) {
      // The box stands beside the panel.
      return SceneConstants{.time = time, .box_step = {0.f, 0.f}, .box_start = {3200.f, 300.f}, .box_half = {200.f, 150.f}};
    };
    const auto largest = [](const Picture& a, const Picture& b) {
      int most = 0;
      for (size_t index = 0; index < a.size(); ++index) {
        for (int shift = 0; shift < 30; shift += 10) most = std::max(most, std::abs(static_cast<int>((a[index] >> shift) & 1023u) - static_cast<int>((b[index] >> shift) & 1023u)));
      }
      return most;
    };
    // The generated frame's mean error over the panel; negative: none came. The rendered one is judged at once.
    const auto error = [&](const Cell& cell) {
      const std::vector<Picture> shown = play(cell, 0, at);
      if (shown.size() < 2) {
        check(false, std::string(cell.name) + ": " + std::to_string(shown.size()) + " pictures shown (2); " + bridge_api::FrameGenerationStatus());
        return -1.;
      }
      const int frame_off = largest(shown.back(), exact(at(FRAMES - 1.f), 0, cell));
      check(frame_off <= 1, std::string(cell.name) + (cell.hud == Hud::LAYER ? ", layer" : ", mask") + ": the rendered frame off by " + std::to_string(frame_off) + " steps at most (1)");
      const Picture middle = exact(at(FRAMES - 1.5f), 0, cell);
      double sum = 0.;
      for (UINT y = PANEL[1]; y < PANEL[3]; ++y) {
        for (UINT x = PANEL[0]; x < PANEL[2]; ++x) sum += Difference(shown.front()[(size_t{y} * WIDTH) + x], middle[(size_t{y} * WIDTH) + x]);
      }
      return sum / (static_cast<double>(PANEL[2] - PANEL[0]) * (PANEL[3] - PANEL[1]));
    };
    play({.name = "first", .hud = Hud::LAYER}, 0, at);  // the first after a start is not judged
    const double bare = error({.name = "no panel", .hud = Hud::LAYER});
    const double turned = error({.name = "motion turned", .motion_scale = -1.f, .hud = Hud::LAYER});
    check(bare >= 0. && turned >= 3. * bare, "the motion turned: " + std::to_string(turned / bare) + " x (3), no panel " + std::to_string(bare));
    struct Row {
      const char* name;
      std::array<float, 4> colour;
      uint32_t as_game;
      double bar;  // 0: solid's
    };
    constexpr std::array<Row, 6> ROWS = {{{"T3a brown 30 %, in the signal", BROWN, 0, 0.5},
                                          {"T3a brown 30 %, as the game", BROWN, 1, 0.5},
                                          {"T3b black 80 %, in the signal", BLACK_DEEP, 0, 0.5},
                                          {"T3c black 50 %, as the game", BLACK_HALF, 1, 0.75},
                                          {"T3d solid, in the signal", SOLID, 0, 0.},
                                          {"T3d solid, as the game", SOLID, 1, 0.}}};
    // An arm at a time: the other one is a new set and a new chain.
    std::array<std::array<double, ROWS.size()>, 2> errors = {};
    for (const Hud arm : {Hud::LAYER, Hud::MASK}) {
      if (arm == Hud::MASK) play({.name = "first", .hud = arm}, 0, at);
      for (size_t index = 0; index < ROWS.size(); ++index) {
        errors[arm == Hud::LAYER ? 0 : 1][index] = error({.name = ROWS[index].name, .hud = arm, .panel = {.colour = ROWS[index].colour, .as_game = ROWS[index].as_game}});
      }
      // Written every 30 presents: by now it is this arm's.
      const std::string status = bridge_api::FrameGenerationStatus();
      check((status.find("HUD laid over by its own opacity") != std::string::npos) == (arm == Hud::LAYER), (arm == Hud::LAYER ? "the layer's line: " : "the mask's line: ") + status);
    }
    for (size_t index = 0; index < ROWS.size(); ++index) {
      const double layer = errors[0][index], mask = errors[1][index];
      const bool came = layer >= 0. && mask >= 0.;
      const std::string numbers = std::string(ROWS[index].name) + ": mask " + std::to_string(mask) + ", layer " + std::to_string(layer);
      if (ROWS[index].bar != 0.) {
        check(came && mask > bare && layer - bare <= ROWS[index].bar * (mask - bare), numbers + ", its part over E0 " + std::to_string((layer - bare) / (mask - bare)) + " (" + std::to_string(ROWS[index].bar) + ")");
      } else {
        check(came && layer <= mask + (1. / 1023.), numbers + " (the mask's + 1 step)");
      }
    }
    for (const auto& [menu, what] : {std::pair{Menu::WITH_HUDLESS, "a menu's frame with a HUD-less image"}, std::pair{Menu::WITHOUT, "a menu's frame without one"}}) {
      const Cell cell = {.name = what, .hud = Hud::LAYER, .panel = {.colour = BROWN, .as_game = 1}, .menu = menu};
      const std::vector<Picture> shown = play(cell, 0, at);
      const int off = (shown.empty() ? -1 : largest(shown.back(), exact(at(FRAMES - 1.f), 0, cell)));
      check(shown.size() == 1 && off <= 1, std::string(what) + ": " + std::to_string(shown.size()) + " pictures shown (1), off by " + std::to_string(off) + " steps at most (1)");
    }
    return finish(0);
  }
  if (part == 'd') {
    const auto row = [&](const Cell& cell) {
      Answer answer = run(cell, 0);
      std::printf("  %-18s whole %.5f box %.5f%s\n", cell.name, answer.whole, answer.box, (answer.shown ? "" : " (no generated picture)"));
      return answer;
    };
    int judged = 0;
    run(plain, 0);
    if (const Answer right = row(plain); right.shown) {
      const Answer turned_motion = row({.name = "motion turned", .motion_scale = -1.f});
      check(turned_motion.box >= 3. * right.box, "motion turned: " + std::to_string(turned_motion.box / right.box) + " x the error (3)");
      const Answer bare = row({.name = "haze, no field", .haze = 1.f});
      const Answer kept = row({.name = "haze, field", .haze = 1.f, .haze_field = 1.f});
      const Answer turned = row({.name = "haze, field turned", .haze = 1.f, .haze_field = -1.f});
      check(turned_motion.shown && bare.shown && kept.shown && turned.shown, "every picture asked for came");
      check(kept.box < bare.box && kept.box < turned.box && kept.whole <= WHOLE_WITH_FIELD * bare.whole,
            "haze: around the box " + std::to_string(kept.box) + " with the field, " + std::to_string(bare.box) + " without, " + std::to_string(turned.box) + " turned; the whole picture "
                + std::to_string(kept.whole / bare.whole) + " x without (1.25)");
    } else {
      const std::string why = std::string("DLSS Frame Generation showed no generated picture here (foreground window: ") + (GetForegroundWindow() == window ? "this one)" : "another)");
      if (screen) {
        check(false, why);
      } else {
        std::printf("  NOT JUDGED: %s\n", why.c_str());
        judged = NOT_JUDGED;
      }
    }
    std::printf("  status: %s\n", bridge_api::FrameGenerationStatus().c_str());
    return finish(judged);  // main reads the helper's log once the helper has ended
  }
  for (int half = 0; half < 2; ++half) {
    const char* scale = (half != 0 ? "50 %" : "100 %");
    const auto row = [&](const Cell& cell) {
      Answer answer = run(cell, half);
      std::printf("  %s %-18s whole %.5f box %.5f%s\n", scale, cell.name, answer.whole, answer.box, (answer.shown ? "" : (" (no generated picture; " + bridge_api::FrameGenerationStatus() + ")").c_str()));
      if (!answer.shown && !cell.cut_reset) check(false, std::string(scale) + " " + cell.name + ": no generated picture");
      return answer;
    };
    const auto say = [&](const char* format, auto... values) {
      std::array<char, 300> text = {};
      std::snprintf(text.data(), text.size(), format, values...);
      return std::string(scale) + " " + text.data();
    };
    run(plain, half);  // the first after a start or another size is not judged
    const Answer right = row(plain);
    check(right.shown && bridge_api::FrameGenerationBackend() == backend, say("right inputs: error %.5f, around the box %.5f", right.whole, right.box));
    const Answer again = row({.name = "again"});
    const auto same = [&](const Answer& other) {
      size_t different = 0;
      for (size_t index = 0; index < right.picture.size() && index < other.picture.size(); ++index) different += (right.picture[index] != other.picture[index] ? 1 : 0);
      return static_cast<double>(different) / static_cast<double>(right.picture.size());
    };
    const double changed = same(again);
    check(again.shown && (part == 'f' ? changed == 0. : std::abs(again.box - right.box) <= 0.05 * right.box), say("again: %.4f %% of the pixels differ, error %.5f", changed * 100., again.box));
    for (const Cell& fault : {Cell{.name = "motion turned", .motion_scale = -1.f}, Cell{.name = "motion doubled", .motion_scale = 2.f}, Cell{.name = "depth turned", .depth_turned = true}}) {
      const Answer answer = row(fault);
      const double least = (part == 'x' && fault.depth_turned ? 1.15 : 3.);
      check(answer.shown && answer.box >= least * right.box, say("%s: %.2f x the error (%.2f)", fault.name, answer.box / right.box, least));
    }
    const Answer with_reset = row({.name = "cut", .cut = true, .cut_reset = true});
    const Answer without_reset = row({.name = "cut without reset", .cut = true});
    check(without_reset.shown && without_reset.cut >= 3. * std::max(with_reset.cut, 1. / 1023. / 100.),
          say("a cut: to the nearer frame %.5f with its reset%s, %.5f without", with_reset.cut, (with_reset.shown ? "" : " (none generated)"), without_reset.cut));
    if (part == 'f') {
      const Answer bare = row({.name = "haze, no field", .haze = 1.f});
      const Answer kept = row({.name = "haze, field", .haze = 1.f, .haze_field = 1.f});
      dispatch(draw_misses.Get(), {.bent = 1.f}, {nullptr, nullptr, nullptr, misses.uav.Get()}, WIDTH / 2, HEIGHT / 2, half);
      double back = 0., there = 0., far_most = 0.;
      read(misses.texture.Get(), [&](UINT, const uint8_t* texels) {
        const auto* values = reinterpret_cast<const float*>(texels);
        for (UINT x = 0; x < WIDTH / 2; ++x) {
          back = std::max(back, static_cast<double>(values[x * 4]));
          there = std::max(there, static_cast<double>(values[(x * 4) + 1]));
          far_most = std::max(far_most, static_cast<double>(values[(x * 4) + 2]));
        }
      });
      const Answer turned = row({.name = "haze, field turned", .haze = 1.f, .haze_field = -1.f});
      check(back <= 1.1e-5 && there <= 2e-5 && far_most > 5e-3, say("the field: way back off by %.2e (1.1e-5), way there by %.2e (2e-5), longest %.4f", back, there, far_most));
      check(kept.shown && kept.box < bare.box && kept.box < turned.box && kept.whole <= WHOLE_WITH_FIELD * bare.whole,
            say("haze: around the box %.5f with the field, %.5f without, %.5f turned; the whole picture %.2f x without (1.25)", kept.box, bare.box, turned.box, kept.whole / bare.whole));
      std::printf("  REPORT: %s the field's pass %.3f ms (the card shared)\n", scale, field_ms);
    }
    if (half == 0) {
      for (const Cell& input : {Cell{.name = "jitter", .jitter = true}, Cell{.name = "near and far", .planes = true}, Cell{.name = "camera's place", .place = true},
                                Cell{.name = "camera's axes", .axes = true}, Cell{.name = "frame time", .slow = true}}) {
        const Answer answer = row(input);
        std::printf("  REPORT: %s %s: %.4f %% of the pixels change, error around the box %.5f (%.5f)\n", scale, input.name, same(answer) * 100., answer.box, right.box);
      }
      for (const bool composition : {false, true}) {
        const Answer answer = row({.name = (composition ? "HUD composed" : "HUD in the picture"), .marker = true, .composition = composition});
        const std::string text = say("HUD marker, composition %s: %.1f pixels from its middle place", (composition ? "on" : "off"), answer.marker);
        if (part == 'x' && !composition) {
          check(answer.shown && std::abs(answer.marker) <= 4., text);
        } else {
          std::printf("  REPORT: %s\n", text.c_str());
        }
      }
      if (part == 'x') {
        run({.name = "greys", .sdr_greys = true}, half);
        const Answer greys = run({.name = "greys", .sdr_greys = true}, half);
        std::printf("  REPORT: SDR greys 0.3 and 0.7 in 10 bits: the middle is %.3f (0.50 mixed as stored, 0.55 as SDR light, 0.63 as HDR10)%s\n", greys.grey, (greys.shown ? "" : " none generated"));
        run(plain, half);  // back to HDR10
      }
    }
  }
  std::printf("  status: %s\n", bridge_api::FrameGenerationStatus().c_str());
  return finish(0);
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 2 && std::strcmp(argv[1], "child") == 0) return Child(argv[2][0], argc > 3 && std::strcmp(argv[3], "screen") == 0);
  wchar_t desktop_name[] = L"renodx_tw_fg_pictures";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  const HANDLE copying = CreateEventW(nullptr, TRUE, FALSE, L"Local\\renodx_tw_fg_pictures");
  if (desktop == nullptr || copying == nullptr) {
    std::printf("NOT RUN: no desktop or event (%lu)\n", GetLastError());
    return NOT_RUN;
  }
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  const std::wstring folder = path.substr(0, path.find_last_of(L'\\') + 1);
  const std::string wanted = (argc > 1 ? argv[1] : std::string(PARTS));
  const bool screen = argc > 2 && std::strcmp(argv[2], "screen") == 0;
  int failed = 0;
  bool judged = true;
  for (size_t index = 0; index < PARTS.size(); ++index) {
    const char part = PARTS[index];
    if (wanted.find(part) == std::string::npos) continue;
    const std::wstring presents = folder + L"presents_" + static_cast<wchar_t>(part);
    CreateDirectoryW(presents.c_str(), nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_PRESENTS", presents.c_str());
    SetEnvironmentVariableW(L"RENODX_TW_TEST_PRESENTS_EVENT", L"Local\\renodx_tw_fg_pictures");
    ResetEvent(copying);
    if (!tw_test::PutHelperLogAway()) {
      std::printf("FAIL: %c the helper of the run before still holds its log\n", part);
      failed |= PART_BITS[index];
      continue;
    }
    std::wstring command = L"\"" + path + L"\" child " + static_cast<wchar_t>(part) + (screen ? L" screen" : L"");
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = (screen ? nullptr : desktop_name), .dwFlags = STARTF_USESTDHANDLES,
                            .hStdInput = GetStdHandle(STD_INPUT_HANDLE), .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child = {};
    if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) == FALSE) {
      std::printf("NOT RUN: the child did not start (%lu)\n", GetLastError());
      failed |= NOT_RUN;
      break;
    }
    DWORD code = 1;
    if (WaitForSingleObject(child.hProcess, 420000) != WAIT_OBJECT_0) {
      std::puts("FAIL: the child still runs after 420 s: ended");
      TerminateProcess(child.hProcess, 1);
      WaitForSingleObject(child.hProcess, 5000);
    }
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    // The next helper opens the same log: this one's must have let go of it.
    Sleep(3000);
    const std::wstring log = folder + L"helper_" + static_cast<wchar_t>(part) + L".log";
    CopyFileW((folder + L"renodx-tw-dlaa64.log").c_str(), log.c_str(), FALSE);
    std::ifstream file(log);
    std::stringstream text;
    text << file.rdbuf();
    if (code != NOT_RUN && !tw_test::IsHelperLogOf(text.str(), child.dwProcessId)) {
      std::printf("FAIL: %c the log is not this part's own helper's\n", part);
      code = 1;
    }
    if (text.str().find("] Fault ") != std::string::npos) {
      std::printf("FAIL: %c the helper crashed (helper_%c.log's last line)\n", part, part);
      code = 1;
    }
    if (part == 'd' && code != NOT_RUN) {
      size_t lines = 0, left_out = 0;
      for (std::string line; std::getline(text, line);) {
        if (line.find("[streamline][warn]") == std::string::npos) continue;
        ++lines;
        if (line.find("cameraPos") != std::string::npos) ++left_out;
      }
      const bool passed = left_out != 0 && text.str().find("[streamline][info]") == std::string::npos;
      std::printf("%s: d Streamline's warnings in the helper's log: %zu, of the camera place left out %zu; none of its information lines\n", (passed ? "PASS" : "FAIL"), lines, left_out);
      if (!passed) code = 1;
    }
    if (code == NOT_RUN) {
      failed |= NOT_RUN;
    } else if (code == NOT_JUDGED) {
      judged = false;
    } else if (code != 0) {
      failed |= PART_BITS[index];
    }
  }
  CloseDesktop(desktop);
  std::printf("FG PICTURES: %s%s\n", (failed == 0) ? "ALL PASSED" : ("parts not passed, as bits: " + std::to_string(failed)).c_str(),
              (judged ? "" : " (DLSS's pictures NOT JUDGED: none was generated)"));
  return failed;
}
