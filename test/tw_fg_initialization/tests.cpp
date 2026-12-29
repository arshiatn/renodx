#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "./mock_runtime.hpp"
#include "src/games/twattila/frame_generation.hpp"
// utils/settings.hpp declares the add-on's NAME (addon.cpp defines it): the test exe's own.
extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX FG Initialization Test";
static int log_lines = 0;
static std::string last_line;
static std::vector<std::string> all_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  ++log_lines;
  last_line = message;
  all_lines.emplace_back(message);
}
// Which callbacks stand registered.
static std::map<reshade::addon_event, std::vector<void*>> event_lists;
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* callback) { event_lists[event].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event event, void* callback) { std::erase(event_lists[event], callback); }
}
using Microsoft::WRL::ComPtr;
namespace fg = twattila::frame_generation::internal;
// The hook R.U.S.E.'s add-on puts into the same slot before frame generation's.
static fg::PresentFunction below_original = nullptr;
static HRESULT STDMETHODCALLTYPE BelowPresent(IDXGISwapChain* chain, UINT interval, UINT flags) { return below_original(chain, interval, flags); }
// The last CHECK that held, the test's sign of life (EndWhenStuck).
static std::atomic<uint64_t> alive_ms = 0;
static std::atomic<int> alive_line = 0;
#define CHECK(x)                                  \
  do {                                            \
    if (!(x)) {                                   \
      std::printf("FAIL %d: %s\n", __LINE__, #x); \
      std::abort();                               \
    }                                             \
    alive_line = __LINE__;                        \
    alive_ms = GetTickCount64();                  \
  } while (false)
// A wait without an end (the card waiting for a fence that nobody signals; 12-27: 11 minutes in a Map) ends the program with a red line
// instead of holding the card.
static void EndWhenStuck() {
  constexpr uint64_t LIMIT_MS = 20000;
  alive_ms = GetTickCount64();
  std::thread([] {
    while (GetTickCount64() < alive_ms + LIMIT_MS) Sleep(250);
    std::printf("FAIL: stuck, no CHECK since line %d for %llu s\n", alive_line.load(), LIMIT_MS / 1000);
    TerminateProcess(GetCurrentProcess(), 3);
  }).detach();
}
#include "./hud_layer.hpp"
// An scRGB chain that shows SDR for a while (output_encoding.hpp's Follow, R-475), through OnReshadePresent and a helper that
// only answers: both passes' shader by the add-on's flag, one reset a change of sdr_output, the screenshot key's rule.
static void ScrgbChainInSdr(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain, UINT width, UINT height) {
  auto& bridge = twattila::dlaa_bridge::bridge;
  const auto shader = [](const char* source) {
    ComPtr<ID3DBlob> blob;
    CHECK(SUCCEEDED(D3DCompile(source, strlen(source), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &blob, nullptr)));
    return blob;
  };
  const auto hdr10 = shader("float4 main():SV_Target{return float4(1,0,0,1);}");
  const auto sdr = shader("float4 main():SV_Target{return float4(0,1,0,1);}");
  const std::span<const uint8_t> hdr10_code = {static_cast<const uint8_t*>(hdr10->GetBufferPointer()), hdr10->GetBufferSize()};
  const std::span<const uint8_t> sdr_code = {static_cast<const uint8_t*>(sdr->GetBufferPointer()), sdr->GetBufferSize()};
  constexpr uint32_t HDR10_PIXEL = 1023u | (3u << 30);
  constexpr uint32_t SDR_PIXEL = (1023u << 10) | (3u << 30);

  const auto texture = [&](DXGI_FORMAT format, ID3D11RenderTargetView** view) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> made;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made)));
    if (view != nullptr) {
      CHECK(SUCCEEDED(device->CreateRenderTargetView(made.Get(), nullptr, view)));
    }
    return made;
  };
  const auto pixel_of = [&](ID3D11Texture2D* from) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R10G10B10A2_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> staging;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
    const D3D11_BOX box = {.left = width / 2, .top = height / 2, .front = 0, .right = width / 2 + 1, .bottom = height / 2 + 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, from, 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const uint32_t pixel = *static_cast<const uint32_t*>(mapped.pData);
    context->Unmap(staging.Get(), 0);
    return pixel;
  };
  const auto scene = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr);
  const auto float_buffer = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr);
  const auto ten_bit_buffer = texture(DXGI_FORMAT_R10G10B10A2_UNORM, nullptr);
  bridge.fg_hudless_rtv.Reset();
  bridge.fg_frame = texture(DXGI_FORMAT_R10G10B10A2_UNORM, &bridge.fg_frame_rtv);
  bridge.fg_hudless = texture(DXGI_FORMAT_R10G10B10A2_UNORM, &bridge.fg_hudless_rtv);
  bridge.fg_format = DXGI_FORMAT_R10G10B10A2_UNORM;
  CHECK(SUCCEEDED(ComPtr<ID3D11Device>(device).As(&bridge.device)));
  CHECK(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&bridge.fence))));
  ComPtr<ID3D11DeviceContext4> context4;
  CHECK(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&context4))));

  static twattila::dlaa_bridge::Shared shared = {};
  shared.ready = twattila::dlaa_bridge::READY_UP;
  bridge.started = true;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
  std::atomic<bool> stop = false;
  std::atomic<int> requests = 0;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      shared.evaluated = 1;
      shared.done_value = shared.value + 1;
      ++requests;
      SetEvent(bridge.done);
    }
  });

  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  mock::Queue queue;
  queue.commands = &commands;
  mock::Runtime runtime;
  runtime.queue = &queue;
  runtime.chain = chain;
  runtime.back_buffer = float_buffer.Get();

  float sdr_linear_output = 0.f;
  fg::state.objects = {};
  fg::state.hdr10_pixel_code = hdr10_code;
  fg::state.sdr_linear_pixel_code = sdr_code;
  fg::state.sdr_linear_output = &sdr_linear_output;
  fg::state.settings = {.multiplier = 2};
  // A frame as the add-on makes it: the HUD-less image, then the settings of its present, then the present.
  const auto frame = [&](bool sdr_output, bool inputs_reset = false) {
    twattila::frame_generation::KeepFrame(context, scene.Get(), {.width = width, .height = height, .reset = inputs_reset});
    fg::state.settings.sdr_output = sdr_output;
    const int before = requests;
    fg::OnReshadePresent(&runtime);
    if (requests != before) {
      CHECK(SUCCEEDED(context4->Signal(bridge.fence.Get(), shared.done_value)));
    }
    return requests != before;
  };
  // The first present finds the chain's format; its picture's texture comes with the next HUD-less image.
  fg::state.scrgb = false;
  CHECK(!frame(false));
  const auto shows = [&](uint32_t pixel) { return pixel_of(bridge.fg_frame.Get()) == pixel && pixel_of(bridge.fg_hudless.Get()) == pixel; };
  CHECK(frame(false) && shared.fg_inputs == 1 && shared.reset == 0 && shared.fg_sdr == 0 && shows(HDR10_PIXEL));
  CHECK(frame(false) && shared.reset == 0);
  // Windows HDR goes: the flag turns after a present, the settings at the next. The first HUD-less image is SDR already.
  sdr_linear_output = 1.f;
  CHECK(frame(true) && shared.fg_sdr == 1);
  CHECK(shared.reset == 1);
  CHECK(pixel_of(bridge.fg_frame.Get()) == SDR_PIXEL);
  const uint32_t first_hudless = pixel_of(bridge.fg_hudless.Get());
  CHECK(frame(true) && shared.reset == 0 && pixel_of(bridge.fg_frame.Get()) == SDR_PIXEL);
  CHECK(pixel_of(bridge.fg_hudless.Get()) == SDR_PIXEL);
  CHECK(first_hudless == SDR_PIXEL);
  CHECK(frame(true, true) && shared.reset == 1);
  // It comes back while ReShade's menu is open: the menu's frames carry the new value, the first frame after them resets.
  sdr_linear_output = 0.f;
  fg::OnOpenOverlay(&runtime, true, {});
  CHECK(frame(false) && shared.fg_multiplier == 0 && shared.fg_sdr == 0);
  fg::OnOpenOverlay(&runtime, false, {});
  CHECK(frame(false) && shared.fg_multiplier == 2 && shared.reset == 1 && shows(HDR10_PIXEL));
  CHECK(frame(false) && shared.reset == 0);
  // The game minimised (a window never shown): one request hides the helper's window, then none until it is back.
  runtime.window = CreateWindowExW(0, L"STATIC", L"tw_fg_minimised", WS_OVERLAPPEDWINDOW | WS_MINIMIZE, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
  CHECK(IsIconic(runtime.window) != FALSE);
  CHECK(frame(false) && shared.fg_multiplier == 0);
  CHECK(!frame(false) && !frame(false));
  DestroyWindow(std::exchange(runtime.window, nullptr));
  CHECK(frame(false) && shared.fg_multiplier == 2 && shared.fg_inputs == 1);
  // The game's pause menu: the frames go on without their inputs, one log line a change.
  // Its function is asked without the state's lock, which another thread can take meanwhile (the lock is not recursive).
  static bool menu = false;
  static uint32_t asked = 0;
  static uint32_t asked_locked = 0;
  twattila::frame_generation::SetMenuOpen([]() noexcept {
    ++asked;
    std::thread([] {
      if (fg::state.mutex.try_lock()) {
        fg::state.mutex.unlock();
      } else {
        ++asked_locked;
      }
    }).join();
    return menu;
  });
  const int lines = log_lines;
  CHECK(frame(false) && shared.fg_inputs == 1 && shared.fg_hudless_valid == 1 && log_lines == lines);
  menu = true;
  CHECK(frame(false) && shared.fg_multiplier == 2 && shared.fg_inputs == 0 && shared.fg_hudless_valid == 0);
  CHECK(log_lines == lines + 1 && last_line.find("menu open") != std::string::npos);
  CHECK(frame(false) && shared.fg_inputs == 0 && log_lines == lines + 1);
  menu = false;
  CHECK(frame(false) && shared.fg_inputs == 1 && shared.fg_hudless_valid == 1 && shows(HDR10_PIXEL));
  CHECK(log_lines == lines + 2 && last_line.find("menu closed") != std::string::npos);
  CHECK(asked == 4 && asked_locked == 0);
  // An add-on that gives no SDR shader (every other game): HDR10's, whatever its flag says.
  fg::state.objects = {};
  fg::state.sdr_linear_pixel_code = {};
  sdr_linear_output = 1.f;
  frame(false);
  CHECK(frame(false) && fg::state.objects.Ready() && !fg::state.objects.sdr_linear_pixel_shader && shows(HDR10_PIXEL));
  // A given SDR shader that cannot be made fails the pass as the others do.
  const uint8_t invalid = 0;
  fg::state.objects = {};
  fg::state.sdr_linear_pixel_code = {&invalid, 1};
  CHECK(!fg::DrawHudless(context, scene.Get()) && !fg::state.objects.device);
  fg::state.setup_skips = 0;

  // R-2535 (bar set before its first run, 12-25): a present that no request can reach the helper for, the set gone after an exchange the card
  // had no room for: the helper's window, which would keep its last picture over the game, is hidden at that present. Here a window of this
  // test's inside a hidden one: nothing on the screen.
  {
    const WNDCLASSW helper_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"RenoDX_TW_FG"};
    CHECK(RegisterClassW(&helper_class) != 0);
    const HWND game_window = CreateWindowExW(0, L"STATIC", L"tw_fg_game", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    const HWND helper_window = CreateWindowExW(0, L"RenoDX_TW_FG", L"", WS_CHILD | WS_VISIBLE, 0, 0, 64, 64, game_window, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(game_window != nullptr && helper_window != nullptr);
    const auto shown = [&] {
      MSG message = {};
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) DispatchMessageW(&message);
      return (GetWindowLongW(helper_window, GWL_STYLE) & WS_VISIBLE) != 0;
    };
    runtime.window = game_window;
    fg::state.sdr_linear_pixel_code = {};
    fg::state.setup_failed = false;
    fg::state.settings = {.multiplier = 2};
    frame(false);
    CHECK(frame(false) && fg::state.presenting && shown());
    const auto frame_texture = std::exchange(bridge.fg_frame, nullptr);
    const auto fence = std::exchange(bridge.fence, nullptr);
    const UINT set_width = std::exchange(bridge.width, 0u);
    CHECK(!twattila::dlaa_bridge::Opening());
    CHECK(!frame(false) && !fg::state.presenting);
    CHECK(!shown());
    bridge.fg_frame = frame_texture;
    bridge.fence = fence;
    bridge.width = set_width;
    runtime.window = nullptr;
    DestroyWindow(game_window);
    UnregisterClassW(L"RenoDX_TW_FG", GetModuleHandleW(nullptr));
  }

  // The HDR screenshot key: HDR only while the output is.
  stop = true;
  helper.join();
  bridge.shared = nullptr;
  fg::state.settings = {};
  fg::state.presenting = false;
  runtime.screenshot_keys = true;
  for (ID3D11Texture2D* buffer : {float_buffer.Get(), ten_bit_buffer.Get()}) {
    for (const bool sdr_output : {false, true}) {
      fg::state.settings.sdr_output = sdr_output;
      runtime.back_buffer = buffer;
      last_line.clear();
      fg::OnReshadePresent(&runtime);
      CHECK((last_line.find("the swap chain is SDR") != std::string::npos) == sdr_output);
      CHECK((last_line.find("needs the helper") != std::string::npos) == !sdr_output);
    }
  }

  // Install hands both over, Uninstall takes them back.
  twattila::frame_generation::Install(fg::state.vertex_code, fg::state.pixel_code, &sdr_linear_output, sizeof(float), hdr10_code, fg::INJECTION_SLOT,
                                      sdr_code, &sdr_linear_output);
  CHECK(fg::state.sdr_linear_pixel_code.data() == sdr_code.data() && fg::state.sdr_linear_output == &sdr_linear_output);
  twattila::frame_generation::Uninstall();
  CHECK(fg::state.sdr_linear_pixel_code.empty() && fg::state.sdr_linear_output == nullptr && fg::state.menu_open == nullptr);
  for (HANDLE* handle : {&bridge.request, &bridge.done, &bridge.process}) {
    CloseHandle(std::exchange(*handle, nullptr));
  }
  bridge.fence.Reset();
  bridge.device.Reset();
  bridge.fg_frame.Reset();
  bridge.fg_frame_rtv.Reset();
  bridge.fg_hudless.Reset();
  std::puts("PASS: an scRGB chain in SDR: both passes by the add-on's flag, one reset a change (kept through the menu), the screenshot key; "
            "no request while minimised, no inputs under the game's menu, asked without the lock");
}

// fg_recovery.exe <the tree with src> [stuck: a fence nobody signals planted, EndWhenStuck must end the program]
int main(int argc, char** argv) {
  EndWhenStuck();
  CHECK(argc == 2 || (argc == 3 && std::string(argv[2]) == "stuck"));
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  ComPtr<ID3D11Device1> device1;
  CHECK(SUCCEEDED(device.As(&device1)));
  const char* vs = "float4 main(uint id:SV_VertexID):SV_Position{return float4((id==2?3:-1),(id==1?3:-1),0,1);}";
  // 0.502, not 0.5: 0.5 x 255 = 127.5 is an exact UNORM tie (spec: 127 or 128); off it every device gives 128.
  const char* ps = "float4 main():SV_Target{return float4(0.25,0.502,0.75,1);}";
  ComPtr<ID3DBlob> vertex, pixel;
  CHECK(SUCCEEDED(D3DCompile(vs, strlen(vs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex, nullptr)));
  CHECK(SUCCEEDED(D3DCompile(ps, strlen(ps), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &pixel, nullptr)));
  fg::state.vertex_code = {static_cast<const uint8_t*>(vertex->GetBufferPointer()), vertex->GetBufferSize()};
  fg::state.pixel_code = {static_cast<const uint8_t*>(pixel->GetBufferPointer()), pixel->GetBufferSize()};
  fg::state.hdr10_pixel_code = fg::state.pixel_code;
  std::array<float, 4> constants = {};
  fg::state.injection = constants.data();
  fg::state.injection_bytes = sizeof(constants);
  // 4K, the size every GPU test runs at.
  constexpr UINT WIDTH = 3840, HEIGHT = 2160;
  D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target, output;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &output)));
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  CHECK(SUCCEEDED(device->CreateRenderTargetView(output.Get(), nullptr, &bridge.fg_hudless_rtv)));
  const auto valid_vertex = fg::state.vertex_code;
  const auto valid_pixel = fg::state.pixel_code;
  const uint8_t invalid = 0;
  for (int failure = 0; failure < 4; ++failure) {
    fg::state.objects = {};
    if (failure == 0) fg::state.vertex_code = {&invalid, 1};
    if (failure == 1) fg::state.pixel_code = {&invalid, 1};
    if (failure == 2) fg::state.hdr10_pixel_code = {&invalid, 1};
    if (failure == 3) fg::state.injection_bytes = 0;
    CHECK(!fg::DrawHudless(context.Get(), target.Get()));
    CHECK(!fg::state.objects.Ready() && !fg::state.objects.device);
    CHECK(!fg::state.objects.vertex_shader && !fg::state.objects.context_state && !fg::state.objects.sampler);
    fg::state.vertex_code = valid_vertex;
    fg::state.pixel_code = valid_pixel;
    fg::state.hdr10_pixel_code = valid_pixel;
    fg::state.injection_bytes = sizeof(constants);
    // One warning a failure streak, and no creation while it backs off.
    CHECK(log_lines == failure + 1 && fg::state.setup_failed && fg::state.setup_skips == fg::SETUP_RETRY_CALLS);
    CHECK(!fg::DrawHudless(context.Get(), target.Get()));
    CHECK(fg::state.setup_skips == fg::SETUP_RETRY_CALLS - 1 && !fg::state.objects.Ready());
    fg::state.setup_skips = 0;
    fg::state.vertex_code = {&invalid, 1};
    CHECK(!fg::DrawHudless(context.Get(), target.Get()));
    CHECK(log_lines == failure + 1);
    fg::state.vertex_code = valid_vertex;
    fg::state.setup_skips = 0;
    CHECK(fg::DrawHudless(context.Get(), target.Get()));
    CHECK(fg::state.objects.Ready() && fg::state.hudless && !fg::state.setup_failed);
  }
  fg::state.scrgb = true;
  CHECK(fg::DrawHudless(context.Get(), target.Get()));
  CHECK(fg::state.hudless && fg::state.objects.scrgb.texture && fg::state.objects.scrgb.srv);
  D3D11_TEXTURE2D_DESC read_desc = desc;
  read_desc.Usage = D3D11_USAGE_STAGING;
  read_desc.BindFlags = 0;
  read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> readback;
  CHECK(SUCCEEDED(device->CreateTexture2D(&read_desc, nullptr, &readback)));
  context->CopyResource(readback.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  CHECK(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  const auto* color = static_cast<const uint8_t*>(mapped.pData);
  std::printf("scRGB intermediate's pixel: %d %d %d %d\n", color[0], color[1], color[2], color[3]);
  CHECK(color[0] == 64 && color[1] == 128 && color[2] == 191 && color[3] == 255);
  context->Unmap(readback.Get(), 0);
  context->ClearState();
  context->Flush();
  // A back buffer the game made readable (Troy's and Pharaoh's BufferUsage 0x30) as the HUD-less image's source is read
  // in place and kept: the game's ResizeBuffers fails until the swap chain's destroy drops it.
  fg::state.scrgb = false;
  ComPtr<IDXGIFactory1> factory;
  CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
  HWND window = CreateWindowExW(0, L"STATIC", L"tw_fg", WS_OVERLAPPEDWINDOW, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, nullptr, nullptr);
  DXGI_SWAP_CHAIN_DESC chain_desc = {
      .BufferDesc = {.Width = WIDTH, .Height = HEIGHT, .Format = DXGI_FORMAT_R8G8B8A8_UNORM},
      .SampleDesc = {.Count = 1},
      .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT,
      .BufferCount = 2,
      .OutputWindow = window,
      .Windowed = TRUE,
      .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
  };
  ComPtr<IDXGISwapChain> chain;
  CHECK(SUCCEEDED(factory->CreateSwapChain(device.Get(), &chain_desc, &chain)));
  {
    ComPtr<ID3D11Texture2D> back_buffer;
    CHECK(SUCCEEDED(chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))));
    CHECK(fg::DrawHudless(context.Get(), back_buffer.Get()));
    CHECK(fg::state.hudless && fg::state.objects.target.Get() == back_buffer.Get() && fg::state.objects.target_srv);
  }
  context->ClearState();
  context->Flush();
  CHECK(chain->ResizeBuffers(2, WIDTH, HEIGHT, DXGI_FORMAT_UNKNOWN, 0) == DXGI_ERROR_INVALID_CALL);
  fg::OnDestroySwapchain(nullptr, true);
  CHECK(!fg::state.objects.target && !fg::state.objects.target_srv);
  context->Flush();
  CHECK(SUCCEEDED(chain->ResizeBuffers(2, WIDTH, HEIGHT, DXGI_FORMAT_UNKNOWN, 0)));
  // The game's sync interval, for V-Sync with frame generation (R-2322b S2): noted at its real presents alone, and the
  // slot given back.
  void** const present_address = *reinterpret_cast<void***>(chain.Get()) + fg::PRESENT_SLOT;
  void* const dxgi_present = *present_address;
  fg::HookPresent(chain.Get());
  fg::HookPresent(chain.Get());
  CHECK(*present_address == reinterpret_cast<void*>(&fg::PresentNotingInterval) && fg::sync_interval == 0);
  CHECK(SUCCEEDED(chain->Present(1, 0)) && fg::sync_interval == 1);
  CHECK(SUCCEEDED(chain->Present(0, DXGI_PRESENT_TEST)) && fg::sync_interval == 1);
  CHECK(SUCCEEDED(chain->Present(0, 0)) && fg::sync_interval == 0);
  fg::game_chain = nullptr;
  CHECK(SUCCEEDED(chain->Present(1, 0)) && fg::sync_interval == 0);
  fg::UnhookPresent();
  CHECK(*present_address == dxgi_present && fg::original_present == nullptr && !fg::present_hook_tried);
  // R.U.S.E.: its own hook in the slot first. It cannot leave while frame generation's lies above it; after
  // UnhookPresent it can, and both go in again (a D3D9 Reset, S05 F1).
  renodx::utils::vtable::Slot<fg::PresentFunction> below = {
      .object = chain.Get(), .index = fg::PRESENT_SLOT, .original = &below_original, .replacement = &BelowPresent};
  for (int reset = 0; reset < 2; ++reset) {
    renodx::utils::vtable::Install(&below);
    fg::HookPresent(chain.Get());
    CHECK(*present_address == reinterpret_cast<void*>(&fg::PresentNotingInterval));
    CHECK(SUCCEEDED(chain->Present(1, 0)) && fg::sync_interval == 1);
    bool refused = false;
    try {
      renodx::utils::vtable::Uninstall(&below);
    } catch (const std::exception&) {
      refused = true;
    }
    CHECK(refused && below.installed_address != nullptr);
    fg::UnhookPresent();
    CHECK(*present_address == reinterpret_cast<void*>(&BelowPresent) && !fg::present_hook_tried);
    renodx::utils::vtable::Uninstall(&below);
    CHECK(*present_address == dxgi_present && below.installed_address == nullptr && below_original == nullptr);
  }
  ScrgbChainInSdr(device.Get(), context.Get(), chain.Get(), WIDTH, HEIGHT);
  const int hud_failures = hud_layer::Test(device.Get(), context.Get(), chain.Get(), argv[1], valid_vertex, valid_pixel, constants, argc == 3);
  chain.Reset();
  DestroyWindow(window);
  fg::state.objects = {};
  bridge.fg_hudless_rtv.Reset();
  std::puts("PASS: four real setup failures logged once a streak, backoff, same-device retry, successful HUD-less draw and scRGB intermediate, "
            "a kept back buffer dropped before ResizeBuffers, the game's sync interval noted at its own presents, and a hook below "
            "ours (R.U.S.E.'s) that leaves after UnhookPresent alone");
  return hud_failures == 0 ? 0 : 1;
}
