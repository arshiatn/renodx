// AMD Anti-Lag 2's calls (anti_lag.hpp through reflex.hpp's own present callbacks) against a made driver library that counts them
// (fake_amdxx64.cpp, loaded before as a Radeon's Direct3D 11 device loads the real one). NVIDIA room: none, there is no picture here.
// No graphics card, no window, no game: the device is a made one. What AMD's driver does with the calls is not shown: that needs a Radeon.
// The made library clears the pointer when it refuses; a driver that leaves AMD's request number in it is not shown.
// Bars (12-29, before any run). A frame: the game polls its input (I), presents (P), and the callbacks run around the present.
// L1 a game without the row: AMD's driver never asked, on a Radeon either.
// L2 the row off: the interface made once with its own "off" (AMD's Initialize), then no call in any frame; the row shows.
// L3 on: "on" once, and in each frame exactly one delay, behind the present and before the next poll.
// L4 off again: "off" once, then no call.
// L5 FSR's or XeSS's frame generation presents: "off" once, then no call; on again behind it.
// L6 Frame Rate Limit 60: AMD's driver gets 60 once; 0 takes it off; none by default. Its row shows while Anti-Lag 2 holds it (Paces).
// L7 a test present (no frame): no call.
// L8 the device gone, and the add-on gone: the interface let go once; a new device: made anew.
// L9 a refusal (no library, no interface, "off" refused, not S_OK): the row stays hidden, no call after it, one line in the log.
// L10 a delay that fails: the interface let go, the row hidden, no call after it. S_FALSE is no failure (AMD's header).
// L11 an NVIDIA card: no call, Reflex's own sleep each frame; an Intel card: neither.
// CONTROLS: run.ps1's copies of the headers with one fault each, every one refused.
#include <windows.h>
#include <d3d11.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>
#include "../no_dialogs.hpp"
#if defined(ANTI_LAG_COPY)
#include "reflex_copy.hpp"
#else
#include "src/games/twattila/reflex.hpp"
#endif
#include "../tw_particle_history/mock_reshade.hpp"
#include "fake_amdxx64.h"

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX Anti-Lag 2 test";
extern "C" __declspec(dllexport) void ReShadeRegisterAddon() {}
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon() {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }

namespace {

int failures = 0;
void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  if (!passed) ++failures;
}

std::vector<Call> calls;
void Note(Call call) { calls.push_back(call); }

// A D3D11 device that knows IUnknown alone: every other method ends the test.
HRESULT STDMETHODCALLTYPE NoInterface(IUnknown*, REFIID, void** out) {
  *out = nullptr;
  return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE Count(IUnknown*) { return 1; }
void Unexpected() {
  std::printf("FAIL: a call on the made device\n");
  ExitProcess(3);
}
struct MadeDevice {
  void** methods;
};
std::array<void*, 64> methods = [] {
  std::array<void*, 64> all;
  all.fill(reinterpret_cast<void*>(&Unexpected));
  all[0] = reinterpret_cast<void*>(&NoInterface);
  all[1] = all[2] = reinterpret_cast<void*>(&Count);
  return all;
}();
MadeDevice made = {methods.data()};

struct Device : mock::Device {
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(&made); }
};
struct Swapchain : reshade::api::swapchain {
  Device* owner = nullptr;
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t*) const override {}
  void set_private_data(const uint8_t[16], uint64_t) override {}
  reshade::api::device* get_device() override { return owner; }
  void* get_hwnd() const override { return nullptr; }
  reshade::api::resource get_back_buffer(uint32_t) override { return {0}; }
  uint32_t get_back_buffer_count() const override { return 1; }
  uint32_t get_current_back_buffer_index() const override { return 0; }
  bool check_color_space_support(reshade::api::color_space) const override { return false; }
  reshade::api::color_space get_color_space() const override { return reshade::api::color_space::unknown; }
};

int __cdecl TakeSleepMode(IUnknown*, twattila::reflex::internal::SleepModeParams*) { return 0; }
int __cdecl NoteSleep(IUnknown*) {
  Note({'S', 0, 0});
  return 0;
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  namespace reflex = twattila::reflex;
  namespace anti_lag = twattila::anti_lag;
  Device device;
  Swapchain swapchain;
  swapchain.owner = &device;
  static twattila::dlaa_bridge::Shared shared;
  twattila::dlaa_bridge::bridge.shared = &shared;
  uint32_t limit = 0;
  const auto frames = [&](int count) {
    calls.clear();
    for (int index = 0; index < count; ++index) {
      Note({'I', 0, 0});
      reflex::Update(&swapchain, 1, limit);
      reflex::internal::OnPresent(nullptr, &swapchain, nullptr, nullptr, 0, nullptr);
      Note({'P', 0, 0});
      reflex::internal::OnFinishPresent(nullptr, &swapchain);
    }
  };
  // The calls of the last frames: `first` behind the first present, `each` behind every one.
  const auto are = [&](const std::vector<Call>& first, const std::vector<Call>& each) {
    std::vector<Call> expected;
    bool begun = false;
    for (const Call& call : calls) {
      if (call.what != 'I') continue;
      expected.push_back({'I', 0, 0});
      expected.push_back({'P', 0, 0});
      if (!begun) expected.insert(expected.end(), first.begin(), first.end());
      expected.insert(expected.end(), each.begin(), each.end());
      begun = true;
    }
    if (calls == expected) return true;
    std::printf("  calls:");
    for (const Call& call : calls) std::printf(" %c%u/%u", call.what, call.mode, call.limit);
    std::printf("\n");
    return false;
  };
  const auto generation = [&](bool presenting, uint32_t backend) {
    shared.fg_running = backend;
    const std::unique_lock lock(twattila::frame_generation::internal::state.mutex);
    twattila::frame_generation::internal::state.presenting = presenting;
  };
  const auto gone = [&] { reflex::OnDestroyDevice(reinterpret_cast<ID3D11Device*>(&made)); };
  constexpr Call MADE = {'C', 0, 0}, OFF = {'M', 2, 0}, ON = {'M', 1, 0}, DELAY = {'U', 0, 0}, LET_GO = {'R', 0, 0};

  twattila::dlaa_bridge::gpu_vendor = 0x1002;
  // L9's first case, before the library is there. This PC's own driver may have one of that name: then the case is not run.
  if (GetModuleHandleA("amdxx64.dll") == nullptr) {
    anti_lag::row = 1.f;
    frames(3);
    Check(are({}, {}) && !anti_lag::Available() && std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("not available") != std::string::npos; }) == 1,
          "L9 no library: the row hidden, asked once, one line in the log");
    gone();
  } else {
    std::printf("NOT RUN: L9 without a library, amdxx64.dll is loaded already\n");
  }
  std::array<char, MAX_PATH> path = {};
  GetModuleFileNameA(nullptr, path.data(), MAX_PATH);
  const std::string own_path = path.data();
  const HMODULE library = LoadLibraryA((own_path.substr(0, own_path.find_last_of('\\') + 1) + "amdxx64.dll").c_str());
  const auto driver_of = reinterpret_cast<FakeDriver* (*)()>(library != nullptr ? GetProcAddress(library, "Driver") : nullptr);
  if (driver_of == nullptr || GetModuleHandleA("amdxx64.dll") != library) {
    std::printf("NOT RUN: the made library is not the one that is loaded\n");
    return 2;
  }
  FakeDriver& driver = *driver_of();
  driver.note = Note;

  anti_lag::row = -1.f;
  frames(3);
  Check(are({}, {}) && !anti_lag::Available(), "L1 a game without the row: no call");
  anti_lag::row = 0.f;
  frames(1);
  Check(are({MADE, OFF}, {}) && anti_lag::Available(), "L2 off: the interface made once, the row shows");
  frames(5);
  Check(are({}, {}) && !anti_lag::Paces(), "L2 off: no call in a frame");
  anti_lag::row = 1.f;
  frames(5);
  Check(are({ON}, {DELAY}), "L3 on: once told, one delay a frame, behind the present and before the next poll");
  anti_lag::row = 0.f;
  frames(1);
  Check(are({OFF}, {DELAY}), "L4 off again: once told (AMD's Update ends with its call, without effect then)");
  frames(5);
  Check(are({}, {}), "L4 off again: no call");
  anti_lag::row = 1.f;
  for (const uint32_t backend : {twattila::dlaa_bridge::FG_BACKEND_FSR, twattila::dlaa_bridge::FG_BACKEND_XESS}) {
    const std::string name = twattila::dlaa_bridge::FG_BACKEND_NAMES[backend];
    frames(2);
    generation(true, backend);
    frames(1);
    Check(are({OFF}, {DELAY}), "L5 " + name + " presents: told off once");
    frames(5);
    Check(are({}, {}) && anti_lag::Available() && !anti_lag::Paces(), "L5 " + name + " presents: no call, the row stays");
    generation(false, backend);
    frames(5);
    Check(are({ON}, {DELAY}), "L5 " + name + " ended: on again");
  }
  limit = 60;
  frames(5);
  Check(are({{'M', 1, 60}}, {DELAY}) && anti_lag::Paces(), "L6 a limit of 60: told once");
  limit = 0;
  frames(5);
  Check(are({ON}, {DELAY}), "L6 no limit: told once");
  calls.clear();
  reflex::internal::OnFinishPresent(nullptr, &swapchain);
  Check(calls.empty(), "L7 a test present: no call");
  calls.clear();
  gone();
  Check(calls == std::vector<Call>{LET_GO} && !anti_lag::Available(), "L8 the device gone: let go once");
  frames(3);
  Check(are({MADE, OFF, ON}, {DELAY}), "L8 a new device: made anew");
  calls.clear();
  reflex::Uninstall();
  Check(calls == std::vector<Call>{LET_GO} && !anti_lag::Available(), "L8 the add-on gone: let go once");
  gone();
  // With the row off as well: no call would find the refusal out later.
  for (const float row : {0.f, 1.f}) {
    const std::string with = (row == 0.f ? ", the row off" : ", the row on");
    anti_lag::row = row;
    driver.create_answer = E_NOTIMPL;
    frames(3);
    Check(are({MADE}, {}) && !anti_lag::Available(), "L9 no interface: the row hidden, asked once" + with);
    gone();
    driver.create_answer = S_OK;
    driver.mode_answer = E_FAIL;
    frames(3);
    Check(are({MADE, OFF, LET_GO}, {}) && !anti_lag::Available(), "L9 \"off\" refused: the row hidden, let go, asked once" + with);
    gone();
    driver.mode_answer = S_FALSE;
    frames(3);
    Check(are({MADE, OFF, LET_GO}, {}) && !anti_lag::Available(), "L9 an answer that is not S_OK: the same" + with);
    gone();
  }
  driver.mode_answer = S_OK;
  driver.delay_answer = S_FALSE;
  frames(3);
  Check(are({MADE, OFF, ON}, {DELAY}) && anti_lag::Available(), "L10 a delay that answers S_FALSE: on");
  driver.delay_answer = E_FAIL;
  frames(3);
  Check(are({DELAY, LET_GO}, {}) && !anti_lag::Available(), "L10 a delay that fails: let go, the row hidden, no call after it");
  gone();
  driver.delay_answer = S_OK;
  twattila::dlaa_bridge::gpu_vendor = 0x8086;
  frames(3);
  Check(are({}, {}) && !anti_lag::Available(), "L11 an Intel card: no call");
  gone();
  twattila::dlaa_bridge::gpu_vendor = 0x10DE;
  {
    auto& state = reflex::internal::state;
    const std::unique_lock lock(state.mutex);
    state.loaded = true;
    state.set_sleep_mode = TakeSleepMode;
    state.sleep = NoteSleep;
  }
  frames(5);
  Check(are({}, {{'S', 0, 0}}) && !anti_lag::Available(), "L11 an NVIDIA card: Reflex's sleep alone");
  std::printf("ANTI-LAG 2: %s\n", (failures == 0 ? "ALL PASSED" : "FAILED"));
  return failures;
}
