// The shared code under every game's add-on, where no graphics card is needed. Windows on a desktop of their own:
// nothing shows on or takes focus from the user's screen. run.ps1 builds it as shipped and once a planted fault, each of
// which must fail its own part.
// W  utils/windowing.hpp's window hook (the ones put in at an exclusive fullscreen start):
//    W1 typed letters outside the PC's code page reach a Unicode window's procedure as sent, an ANSI window's stay ANSI.
//    W2 a message sent while the hook goes in reaches the window's own procedure (300 windows, each sending all the time).
//    W3 a procedure put above the hook stays when the hook is taken out and works again with the next one.
//    W4 a destroyed window leaves no record.
// S  mods/swapchain_v2.hpp: the device's first swap chain on an excluded window ("dummy" class):
//    S1 the main window's chain after it is upgraded, its back buffer cloned. S2 the excluded chain's present draws no
//    proxy pass. S3 a chain that ends after its device's record leaves its window free for the next one.
// V  utils/settings.hpp: V1 a slider's typed value is held to its range (the flag every float row hands to ImGui).
// D  (64-bit) Dead Unit Detail's hook in each game's own pattern (never run):
//    D1 it stops no thread. D2 it goes in and out while another thread holds the heap's lock half of the time: a hang is a
//    failure after 20 s. The planted stops are seen by D1 alone: with them D2 did not hang (12-25), the heap gives most
//    small blocks out without that lock. That the stop can hang is read from Detours (detours.cpp DetourUpdateThread).
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include "src/mods/swapchain_v2.hpp"
#include "src/utils/settings.hpp"
#include "src/utils/windowing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"
#if defined(_WIN64)
#include "src/games/twpharaohdynasties/dead_units.hpp"
#include "src/games/twwarhammer2/dead_units.hpp"
#include "src/games/twwarhammer3/dead_units.hpp"
#endif

extern "C" __declspec(dllexport) const char* const NAME = "tw_shared_code";
static std::vector<std::string> logged;
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { logged.emplace_back(message); }
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
}

namespace {

int failures = 0;

void Check(bool holds, const std::string& label) {
  std::printf("%s %s\n", holds ? "PASS" : "FAIL", label.c_str());
  failures += holds ? 0 : 1;
}

namespace window_hook {

namespace windowing = renodx::utils::windowing;

constexpr UINT ASK = WM_APP + 1;
constexpr LRESULT ANSWER = 7;

std::vector<WPARAM> typed;  // what the window's own procedure got
int hook_calls = 0;
WNDPROC below = nullptr;

LRESULT CALLBACK OwnProcW(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == ASK) return ANSWER;
  if (message == WM_CHAR) typed.push_back(w);
  return DefWindowProcW(window, message, w, l);
}

LRESULT CALLBACK OwnProcA(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_CHAR) typed.push_back(w);
  return DefWindowProcA(window, message, w, l);
}

LRESULT CALLBACK AboveProc(HWND window, UINT message, WPARAM w, LPARAM l) {
  return CallWindowProcW(below, window, message, w, l);
}

bool OnMessage(HWND, UINT message, WPARAM, LPARAM, LRESULT*, void*) {
  hook_calls += (message == ASK) ? 1 : 0;
  return false;
}

HWND WideWindow() {
  return CreateWindowExW(0, L"tw_shared_code_wide", L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void Run() {
  const WNDCLASSW wide_class = {.lpfnWndProc = OwnProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"tw_shared_code_wide"};
  const WNDCLASSA ansi_class = {.lpfnWndProc = OwnProcA, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = "tw_shared_code_ansi"};
  if (RegisterClassW(&wide_class) == 0 || RegisterClassA(&ansi_class) == 0) throw std::runtime_error("window class");

  // a, e acute, l with stroke, Cyrillic Zhe, Greek Omega, a Chinese character.
  const std::vector<WPARAM> letters = {0x61, 0xE9, 0x142, 0x416, 0x3A9, 0x4E2D};
  const HWND wide = WideWindow();
  Check(windowing::HookSwapchainWindowProc(wide, OnMessage), "W1 hooked");
  for (const WPARAM letter : letters) SendMessageW(wide, WM_CHAR, letter, 1);
  std::string got;
  for (const WPARAM letter : typed) got += " " + std::to_string(letter);
  Check(typed == letters && IsWindowUnicode(wide) != FALSE, "W1 a Unicode window's letters as typed:" + got);
  Check(windowing::UnhookSwapchainWindowProc(wide) && windowing::GetWindowProc(wide) == OwnProcW && IsWindowUnicode(wide) != FALSE,
        "W1 its own procedure back");

  const HWND ansi = CreateWindowExA(0, "tw_shared_code_ansi", "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  typed.clear();
  windowing::HookSwapchainWindowProc(ansi, OnMessage);
  SendMessageA(ansi, WM_CHAR, 0xE9, 1);
  Check(typed == std::vector<WPARAM>{0xE9} && IsWindowUnicode(ansi) == FALSE, "W1 an ANSI window stays one");
  Check(windowing::UnhookSwapchainWindowProc(ansi) && windowing::GetWindowProc(ansi) == OwnProcA, "W1 its own procedure back (ANSI)");
  DestroyWindow(ansi);

  int lost = 0;
  const HDESK desktop = GetThreadDesktop(GetCurrentThreadId());
  for (int index = 0; index < 300; ++index) {
    std::atomic<HWND> window = nullptr;
    std::atomic_bool done = false;
    std::atomic_int wrong = 0;
    std::thread owner([&] {
      SetThreadDesktop(desktop);
      const HWND own = WideWindow();
      for (int turn = 0; turn < 50; ++turn) SendMessageW(own, ASK, 0, 0);
      window = own;
      while (!done) wrong += (SendMessageW(own, ASK, 0, 0) != ANSWER) ? 1 : 0;
      DestroyWindow(own);
    });
    while (window == nullptr) YieldProcessor();
    for (int wait = 0; wait < index * 20; ++wait) YieldProcessor();
    windowing::HookSwapchainWindowProc(window, windowing::DefaultSwapchainWindowMessageCallback);
    done = true;
    owner.join();
    lost += wrong;
  }
  Check(lost == 0, "W2 messages that missed the window's own procedure while the hook went in: " + std::to_string(lost));

  windowing::HookSwapchainWindowProc(wide, OnMessage);
  below = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(wide, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(AboveProc)));
  hook_calls = 0;
  const bool answered = SendMessageW(wide, ASK, 0, 0) == ANSWER;
  Check(answered && hook_calls == 1, "W3 CONTROL a procedure above the hook: both run");
  Check(windowing::UnhookSwapchainWindowProc(wide) && windowing::GetWindowProc(wide) == AboveProc, "W3 hook out: the one above stays");
  Check(SendMessageW(wide, ASK, 0, 0) == ANSWER && hook_calls == 1, "W3 the game's answer, no callback");
  Check(windowing::HookSwapchainWindowProc(wide, OnMessage) && SendMessageW(wide, ASK, 0, 0) == ANSWER && hook_calls == 2
            && windowing::GetWindowProc(wide) == AboveProc,
        "W3 hooked again below it: one callback a message");
  SetWindowLongPtrW(wide, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(below));
  Check(windowing::UnhookSwapchainWindowProc(wide) && windowing::GetWindowProc(wide) == OwnProcW, "W3 the one above gone: hook out for good");

  windowing::HookSwapchainWindowProc(wide, OnMessage);
  DestroyWindow(wide);
  Check(windowing::g_wndprocs.empty(), "W4 no record of a destroyed window: " + std::to_string(windowing::g_wndprocs.size()));
}

}  // namespace window_hook

namespace excluded_window {

namespace swapchain = renodx::mods::swapchain::v2;
namespace resource = renodx::utils::resource;

struct Device : mock::Device {
  std::map<std::array<uint8_t, 16>, uint64_t> private_data;
  static std::array<uint8_t, 16> Key(const uint8_t guid[16]) {
    std::array<uint8_t, 16> key = {};
    std::copy_n(guid, key.size(), key.begin());
    return key;
  }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    const auto found = private_data.find(Key(guid));
    *data = (found == private_data.end() ? 0u : found->second);
  }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { private_data[Key(guid)] = data; }
};

struct Swapchain : mock::Swapchain {
  HWND window = nullptr;
  uint64_t back_buffer = 0u;
  void* get_hwnd() const override { return window; }
  reshade::api::resource get_back_buffer(uint32_t) override { return {back_buffer}; }
};

// Only for the proxy pass of the planted fault, which asks it for its command list.
struct Queue : reshade::api::command_queue {
  Device* owner = nullptr;
  uint64_t get_native() const override { return 0u; }
  reshade::api::device* get_device() override { return owner; }
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0u; }
  void set_private_data(const uint8_t[16], const uint64_t) override {}
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return nullptr; }
  void begin_debug_event(const char*, const float[4] = nullptr) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4] = nullptr) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0u; }
};

HWND Window(const wchar_t* class_name) {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = class_name};
  if (RegisterClassW(&window_class) == 0) throw std::runtime_error("window class");
  return CreateWindowExW(0, class_name, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void Run() {
  static constexpr std::array<uint8_t, 4> SHADER = {};
  resource::Use(DLL_PROCESS_ATTACH);
  swapchain::use_resource_cloning = true;
  swapchain::swap_chain_proxy_vertex_shader = SHADER;
  swapchain::swap_chain_proxy_pixel_shader = SHADER;
  // The parts that ask a real swap chain.
  swapchain::prevent_full_screen = false;
  swapchain::force_borderless = false;
  swapchain::set_color_space = false;

  Device device;
  device.back_buffer = {64u, 64u, 1u, 1u, reshade::api::format::r8g8b8a8_unorm, 1u, reshade::api::memory_heap::gpu_only,
                        reshade::api::resource_usage::render_target};
  // A chain as ReShade makes it: the create event, the back buffer's record, the init event.
  const auto make = [&](Swapchain* chain, HWND window, uint64_t back_buffer) {
    chain->owner = &device;
    chain->window = window;
    chain->back_buffer = back_buffer;
    reshade::api::swapchain_desc desc = {};
    desc.back_buffer = device.back_buffer;
    desc.back_buffer_count = 2u;
    desc.present_mode = static_cast<uint32_t>(DXGI_SWAP_EFFECT_FLIP_DISCARD);
    const bool changed = swapchain::OnCreateSwapchain(reshade::api::device_api::d3d11, desc, window);
    resource::UpsertResourceInfo({back_buffer}, [&](resource::ResourceInfo* info, bool) {
      *info = {.device = &device, .desc = desc.back_buffer, .resource = {back_buffer}, .is_swap_chain = true};
    });
    swapchain::OnInitSwapchain(chain, false);
    return changed;
  };
  const auto has_clone_target = [](uint64_t back_buffer) {
    bool found = false;
    resource::GetResourceInfo({back_buffer}, [&](const resource::ResourceInfo& info) { found = info.clone_target != nullptr; });
    return found;
  };

  swapchain::OnInitDevice(&device);
  Swapchain tool;
  Swapchain game;
  const HWND game_window = Window(L"tw_shared_code_game");
  Check(!make(&tool, Window(L"tw_shared_code_Dummy"), 0x1000u) && !has_clone_target(0x1000u), "S1 CONTROL the excluded window's chain is left alone");
  Check(make(&game, game_window, 0x2000u) && swapchain::IsUpgraded(&game) && has_clone_target(0x2000u), "S1 the main window's chain after it is upgraded");
  Queue queue;
  queue.owner = &device;
  logged.clear();
  swapchain::OnPresent(&queue, &tool, nullptr, nullptr, 0u, nullptr);
  Check(renodx::utils::data::Get<swapchain::DeviceData>(&device) != nullptr && logged.empty(),
        "S2 the excluded chain's present draws no proxy pass" + (logged.empty() ? "" : ": " + logged.front()));
  swapchain::OnDestroySwapchain(&tool, false);
  swapchain::OnDestroyDevice(&device);
  swapchain::OnDestroySwapchain(&game, false);
  Check(!swapchain::flip_swapchains_by_window.contains(game_window), "S3 a chain that ended after the device's record: its window is free");
  swapchain::OnInitDevice(&device);
  Swapchain next;
  Check(make(&next, game_window, 0x3000u) && swapchain::IsUpgraded(&next), "S3 the next chain on that window is upgraded");
  swapchain::OnDestroySwapchain(&next, false);
  swapchain::OnDestroyDevice(&device);
}

}  // namespace excluded_window

namespace typed_values {

ImGuiSliderFlags slider_flags = 0;

uintptr_t Nothing() { return 0u; }

void Run() {
  // Every ImGui call answers nothing; the slider's flags are kept.
  using Table = std::remove_cvref_t<decltype(*imgui_function_table_instance())>;
  static std::array<uintptr_t (*)(), sizeof(Table) / sizeof(void*)> calls;
  calls.fill(&Nothing);
  auto* table = reinterpret_cast<Table*>(calls.data());
  table->SliderFloat = [](const char*, float*, float, float, const char*, ImGuiSliderFlags flags) {
    slider_flags = flags;
    return false;
  };
  imgui_function_table_instance() = table;

  namespace settings = renodx::utils::settings;
  float bound = 1.f;
  for (const bool is_logarithmic : {false, true}) {
    settings::Setting row = {
        .key = "Row",
        .binding = &bound,
        .default_value = 1.f,
        .can_reset = false,
        .label = "Row",
        .min = 0.5f,
        .max = 2.f,
        .is_logarithmic = is_logarithmic,
    };
    settings::Settings rows = {&row};
    settings::settings = &rows;
    settings::use_presets = false;
    slider_flags = 0;
    settings::OnRegisterOverlay(nullptr);
    Check((slider_flags & ImGuiSliderFlags_AlwaysClamp) == ImGuiSliderFlags_AlwaysClamp
              && ((slider_flags & ImGuiSliderFlags_Logarithmic) != 0) == is_logarithmic,
          std::string("V1 a typed value is held to the slider's range") + (is_logarithmic ? " (logarithmic)" : ""));
  }
  settings::settings = nullptr;
}

}  // namespace typed_values

#if defined(_WIN64)
namespace dead_unit_hooks {

constexpr size_t CODE_SIZE = 0x1000;
constexpr size_t CODE_PLACE = 0x100;

// The pattern's bytes, 0 where it takes any, among int3.
uint8_t* Code(std::string_view pattern) {
  auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, CODE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
  if (code == nullptr) throw std::runtime_error("code memory");
  std::memset(code, 0xCC, CODE_SIZE);
  for (size_t at = 0; at + 1 < pattern.size(); at += 3) {
    code[CODE_PLACE + (at / 3)] = (pattern[at] == '?' ? 0 : static_cast<uint8_t>(std::stoi(std::string(pattern.substr(at, 2)), nullptr, 16)));
  }
  return code;
}

template <typename Install, typename Uninstall>
void Game(const char* name, std::string_view pattern, const Install& install, const Uninstall& uninstall) {
  uint8_t* code = Code(pattern);
  const std::vector<uint8_t> before(code, code + CODE_SIZE);
  const tw::engine_tweaks::Sections sections = {.code = {std::string_view(reinterpret_cast<const char*>(code), CODE_SIZE)}};
  bool works = true;
  for (int turn = 0; turn < 20 && works; ++turn) {
    works = install(sections) == "dead units patched" && std::memcmp(code, before.data(), CODE_SIZE) != 0;
    uninstall();
    works = works && std::memcmp(code, before.data(), CODE_SIZE) == 0;
  }
  Check(works, std::string("D2 ") + name + ": 20 times in and out beside a thread in the heap's lock");
}

void Run() {
  using renodx::utils::detour::ThreadPolicy;
  Check(twpharaohdynasties::dead_units::internal::Hook()[0].thread_policy == ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE
            && twwarhammer2::dead_units::internal::Hook()[0].thread_policy == ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE
            && twwarhammer3::dead_units::internal::Hook()[0].thread_policy == ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE,
        "D1 the hook stops no thread");
  std::atomic_bool done = false;
  std::thread holder([&done] {
    const HANDLE heap = GetProcessHeap();
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    while (!done) {
      HeapLock(heap);
      LARGE_INTEGER start = {};
      LARGE_INTEGER now = {};
      QueryPerformanceCounter(&start);
      do {
        QueryPerformanceCounter(&now);
      } while ((now.QuadPart - start.QuadPart) * 10000 < frequency.QuadPart);  // 0.1 ms
      HeapUnlock(heap);
      // As long without it: a lock taken again at once would keep the other thread out.
      QueryPerformanceCounter(&start);
      do {
        QueryPerformanceCounter(&now);
      } while ((now.QuadPart - start.QuadPart) * 10000 < frequency.QuadPart);
    }
  });
  std::thread watchdog([&done] {
    for (int tenths = 0; tenths < 200 && !done; ++tenths) Sleep(100);
    if (done) return;
    // No allocation and no printf lock: the hung thread may hold either.
    static constexpr std::string_view LINE = "FAIL D2 hung: the hook waits for a lock of a thread it stopped\r\n";
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), LINE.data(), static_cast<DWORD>(LINE.size()), &written, nullptr);
    TerminateProcess(GetCurrentProcess(), 1);
  });
  Game("Pharaoh", twpharaohdynasties::dead_units::internal::PATTERN, twpharaohdynasties::dead_units::internal::Install, twpharaohdynasties::dead_units::Uninstall);
  Game("Warhammer III", twwarhammer3::dead_units::internal::PATTERN, twwarhammer3::dead_units::internal::Install, twwarhammer3::dead_units::Uninstall);
  for (const auto* game : {&twwarhammer2::dead_units::WARHAMMER, &twwarhammer2::dead_units::WARHAMMER_2}) {
    Game(game == &twwarhammer2::dead_units::WARHAMMER ? "Warhammer" : "Warhammer II", game->pattern,
         [game](const auto& sections) { return twwarhammer2::dead_units::internal::Install(sections, *game); }, twwarhammer2::dead_units::Uninstall);
  }
  done = true;
  holder.join();
  watchdog.join();
}

}  // namespace dead_unit_hooks
#endif

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const HDESK desktop = CreateDesktopW(L"renodx_tw_shared_code", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr || SetThreadDesktop(desktop) == FALSE) {
    std::printf("FAIL no desktop of its own (%lu)\n", GetLastError());
    return 2;
  }
  try {
    window_hook::Run();
    excluded_window::Run();
    typed_values::Run();
#if defined(_WIN64)
    dead_unit_hooks::Run();
#endif
  } catch (const std::exception& error) {
    Check(false, std::string("exception: ") + error.what());
  }
  std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
