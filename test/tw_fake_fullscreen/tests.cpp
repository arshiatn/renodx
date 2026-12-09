// FF-T1..T8 (R-152 F1a, round_notes\plan_1117\designs\d20_r152_f1a.md section 4): utils::windowing::ApplyFakeFullscreen
// against a counting window procedure, every window on a desktop of its own (nothing shows on or takes focus from the
// user's screen). WM_SIZE is split by origin: received while the window's own WM_WINDOWPOSCHANGED is inside
// DefWindowProc = the system's; any other = ours (the apply's SendMessage).
// New code: every case passes its new expectation (exit 0, else 1). --base (run.ps1 -Base <rev>): the control; it must
// fail exactly T2, T3, T4, T6 and every case must show the base counts, else the test does not see the change (exit 0
// when so, else 1). Exit 2: SKIP-DESKTOP (no desktop or monitor); exit 3: a case hung (5 s watchdog).
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "src/utils/windowing.hpp"

namespace {

constexpr uint32_t TARGET_WIDTH = 3840;
constexpr uint32_t TARGET_HEIGHT = 2160;

std::mutex g_log_mutex;
std::vector<std::string> g_log_lines;

struct WindowCounts {
  std::atomic<int> ours_size = 0;
  std::atomic<int> system_size = 0;
  std::atomic<int> target_size = 0;
  std::atomic<int> pos_changed = 0;
  std::atomic<int> last_pos_width = 0;
  std::atomic<int> last_pos_height = 0;
  int pos_changed_depth = 0;  // Window thread only.
  bool swallow_pos_changed = false;
  int refuse_above_width = 0;
  int refuse_above_height = 0;
};

// WM_GETMINMAXINFO and WM_NCCREATE arrive before GWLP_USERDATA can be set.
thread_local WindowCounts* g_creating_counts = nullptr;

LRESULT CALLBACK CountingWindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  auto* counts = reinterpret_cast<WindowCounts*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (counts == nullptr) counts = g_creating_counts;
  if (counts == nullptr) return DefWindowProcW(hwnd, msg, wparam, lparam);

  switch (msg) {
    case WM_NCCREATE:
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(counts));
      break;
    case WM_GETMINMAXINFO: {
      // Sizes independent of the monitor's: the default track limit is about the screen size.
      auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
      info->ptMaxTrackSize = {.x = 8192, .y = 8192};
      return 0;
    }
    case WM_WINDOWPOSCHANGING: {
      // FF-T8: a game that refuses the size.
      auto* pos = reinterpret_cast<WINDOWPOS*>(lparam);
      if (counts->refuse_above_width != 0 && (pos->flags & SWP_NOSIZE) == 0) {
        pos->cx = std::min(pos->cx, counts->refuse_above_width);
        pos->cy = std::min(pos->cy, counts->refuse_above_height);
      }
      break;
    }
    case WM_WINDOWPOSCHANGED: {
      const auto* pos = reinterpret_cast<const WINDOWPOS*>(lparam);
      ++counts->pos_changed;
      counts->last_pos_width = pos->cx;
      counts->last_pos_height = pos->cy;
      if (counts->swallow_pos_changed) return 0;
      ++counts->pos_changed_depth;
      const LRESULT result = DefWindowProcW(hwnd, msg, wparam, lparam);
      --counts->pos_changed_depth;
      return result;
    }
    case WM_SIZE:
      if (counts->pos_changed_depth > 0) {
        ++counts->system_size;
      } else {
        ++counts->ours_size;
      }
      if (LOWORD(lparam) == TARGET_WIDTH && HIWORD(lparam) == TARGET_HEIGHT) {
        ++counts->target_size;
      }
      break;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

struct Observation {
  int ours_size = 0;
  int system_size = 0;
  int target_size = 0;
  int pos_changed = 0;
  int last_pos_width = 0;
  int last_pos_height = 0;
  LONG client_width = 0;
  LONG client_height = 0;
  bool applied = false;
  std::vector<std::string> lines;
};

struct TestCase {
  const char* id;
  std::function<Observation()> run;
  // Each returns the failed conditions, empty when the case passes.
  std::function<std::string(const Observation&, bool check_lines)> expect_new;
  std::function<std::string(const Observation&)> expect_base;
  bool base_fails_new;  // The control must fail the new expectation (T2, T3, T4, T6).
  bool base_checks_new;  // The control must pass it (T1, T8); T5 / T7 only show the base counts.
};

}  // namespace

extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) {
  return true;
}

extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::lock_guard lock(g_log_mutex);
  g_log_lines.emplace_back(message);
}

int main(int argc, char** argv) {
  const bool base_mode = argc > 1 && std::strcmp(argv[1], "--base") == 0;
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // Window and monitor rects in physical pixels, as a game at 3840x2160 sees them.
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  HDESK desktop = CreateDesktopW(L"renodx_tw_fake_fullscreen", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr || SetThreadDesktop(desktop) == FALSE) {
    std::printf("SKIP-DESKTOP: CreateDesktopW / SetThreadDesktop failed (%lu)\n", GetLastError());
    return 2;
  }

  // One watchdog for every case: a case that is still inside its deadline after 5 s hung.
  std::atomic<ULONGLONG> deadline = 0;
  std::atomic<const char*> running_case = "";
  std::thread([&deadline, &running_case] {
    while (true) {
      Sleep(100);
      const ULONGLONG case_deadline = deadline;
      if (case_deadline != 0 && GetTickCount64() > case_deadline) {
        std::printf("%s FAIL-HANG (5 s watchdog)\n", running_case.load());
        ExitProcess(3);
      }
    }
  }).detach();

  const HINSTANCE instance = GetModuleHandleW(nullptr);
  const wchar_t* class_name = L"RenoDXTwFakeFullscreen";
  const WNDCLASSW window_class = {
      .lpfnWndProc = CountingWindowProc,
      .hInstance = instance,
      .lpszClassName = class_name,
  };
  if (RegisterClassW(&window_class) == 0) {
    std::printf("RegisterClassW failed (%lu)\n", GetLastError());
    return 1;
  }

  auto create_window = [&](DWORD style, const RECT& rect, WindowCounts* counts) {
    g_creating_counts = counts;
    HWND hwnd = CreateWindowExW(
        0, class_name, L"RenoDX fake fullscreen test", style | WS_VISIBLE,
        rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, instance, nullptr);
    g_creating_counts = nullptr;
    return hwnd;
  };

  RECT desired_rect = {};
  {
    WindowCounts probe_counts;
    HWND probe = create_window(WS_POPUP, {.left = 0, .top = 0, .right = 64, .bottom = 64}, &probe_counts);
    RECT monitor_rect = {};
    const bool has_monitor = probe != nullptr
                             && renodx::utils::windowing::GetMonitorRect(probe, &monitor_rect)
                             && renodx::utils::windowing::ComputeCenteredRect(monitor_rect, TARGET_WIDTH, TARGET_HEIGHT, &desired_rect);
    if (probe != nullptr) DestroyWindow(probe);
    if (!has_monitor) {
      std::printf("SKIP-DESKTOP: no monitor for a window on the test desktop\n");
      return 2;
    }
    std::printf("monitor %ld,%ld %ldx%ld, target %ux%u at %ld,%ld%s\n",
                monitor_rect.left, monitor_rect.top, monitor_rect.right - monitor_rect.left,
                monitor_rect.bottom - monitor_rect.top, TARGET_WIDTH, TARGET_HEIGHT, desired_rect.left,
                desired_rect.top, (base_mode ? ", control (base code)" : ""));
  }
  const RECT small_rect = {.left = desired_rect.left + 100, .top = desired_rect.top + 100, .right = desired_rect.left + 1380, .bottom = desired_rect.top + 820};

  // Resets the counts and the captured lines, applies, then reads the client area once the window thread is idle.
  auto observe_apply = [&](HWND hwnd, WindowCounts* counts, bool wait_for_target) {
    counts->ours_size = 0;
    counts->system_size = 0;
    counts->target_size = 0;
    counts->pos_changed = 0;
    counts->last_pos_width = 0;
    counts->last_pos_height = 0;
    {
      const std::lock_guard lock(g_log_mutex);
      g_log_lines.clear();
    }
    Observation observation = {.applied = renodx::utils::windowing::ApplyFakeFullscreen(hwnd, TARGET_WIDTH, TARGET_HEIGHT)};
    RECT client = {};
    while (true) {
      // A posted SetWindowPos (another thread's queue) may still run: WM_NULL returns once that thread is idle.
      SendMessageW(hwnd, WM_NULL, 0, 0);
      GetClientRect(hwnd, &client);
      const bool has_target = client.right == static_cast<LONG>(TARGET_WIDTH) && client.bottom == static_cast<LONG>(TARGET_HEIGHT);
      if (has_target || !wait_for_target) break;
      Sleep(10);
    }
    observation.ours_size = counts->ours_size;
    observation.system_size = counts->system_size;
    observation.target_size = counts->target_size;
    observation.pos_changed = counts->pos_changed;
    observation.last_pos_width = counts->last_pos_width;
    observation.last_pos_height = counts->last_pos_height;
    observation.client_width = client.right - client.left;
    observation.client_height = client.bottom - client.top;
    const std::lock_guard lock(g_log_mutex);
    observation.lines = g_log_lines;
    return observation;
  };

  // A window on the main thread: create, optional setup, apply, destroy.
  auto run_main_thread_case = [&](DWORD style, const RECT& rect, WindowCounts* counts, const std::function<void(HWND)>& setup) {
    HWND hwnd = create_window(style, rect, counts);
    if (hwnd == nullptr) {
      std::printf("CreateWindowExW failed (%lu)\n", GetLastError());
      ExitProcess(1);
    }
    if (setup) setup(hwnd);
    Observation observation = observe_apply(hwnd, counts, false);
    DestroyWindow(hwnd);
    return observation;
  };

  auto check = [](std::string* failures, bool condition, const char* text) {
    if (!condition) {
      *failures += text;
      *failures += "; ";
    }
  };
  auto client_is_target = [](const Observation& observation) {
    return observation.client_width == static_cast<LONG>(TARGET_WIDTH) && observation.client_height == static_cast<LONG>(TARGET_HEIGHT);
  };
  // Exactly one ApplyFakeFullscreen line per apply, and it holds every text.
  auto line_has = [](const Observation& observation, std::initializer_list<const char*> texts) {
    if (observation.lines.size() != 1) return false;
    for (const char* text : texts) {
      if (observation.lines[0].find(text) == std::string::npos) return false;
    }
    return observation.lines[0].starts_with("utils::windowing::ApplyFakeFullscreen(");
  };
  auto sent_agrees = [&line_has](const Observation& observation) {
    return (observation.ours_size == 1 && line_has(observation, {"WM_SIZE sent"}))
           || (observation.ours_size == 0 && line_has(observation, {"WM_SIZE skipped"}));
  };

  std::vector<TestCase> cases;
  cases.push_back({
      .id = "FF-T1",  // borderless popup already at the centred rect: the in-place exit.
      .run = [&] {
        WindowCounts counts;
        return run_main_thread_case(WS_POPUP, desired_rect, &counts, nullptr);
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, o.ours_size == 0 && o.system_size == 0 && o.pos_changed == 0, "ours 0, system 0, 0 WINDOWPOSCHANGED");
        if (check_lines) check(&failures, line_has(o, {"(in place: 3840x2160 at "}), "line 'in place'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 0 && o.system_size == 0 && o.pos_changed == 0 && o.lines.empty(), "base: ours 0, system 0, 0 WINDOWPOSCHANGED, no line");
        return failures;
      },
      .base_fails_new = false,
      .base_checks_new = true,
  });
  cases.push_back({
      .id = "FF-T2",  // borderless 3840x2160 moved by +64,+64: moved, the client keeps its size.
      .run = [&] {
        WindowCounts counts;
        const RECT moved_rect = {.left = desired_rect.left + 64, .top = desired_rect.top + 64, .right = desired_rect.right + 64, .bottom = desired_rect.bottom + 64};
        return run_main_thread_case(WS_POPUP, moved_rect, &counts, nullptr);
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, o.ours_size == 0, "ours 0");
        check(&failures, client_is_target(o), "client 3840x2160");
        if (check_lines) check(&failures, line_has(o, {"(moved: ", "WM_SIZE skipped"}), "line 'moved ... WM_SIZE skipped'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 1, "base: ours 1");
        return failures;
      },
      .base_fails_new = true,
      .base_checks_new = false,
  });
  cases.push_back({
      .id = "FF-T3",  // WS_OVERLAPPEDWINDOW 1280x720 on the same thread: the new-size case.
      .run = [&] {
        WindowCounts counts;
        return run_main_thread_case(WS_OVERLAPPEDWINDOW, small_rect, &counts, nullptr);
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, o.ours_size == 0, "ours 0");
        check(&failures, o.system_size == 1, "system 1");
        check(&failures, o.target_size == 1, "one WM_SIZE of 3840x2160 in total");
        check(&failures, client_is_target(o), "client 3840x2160");
        if (check_lines) check(&failures, line_has(o, {"(moved: ", "-> 3840x2160", "WM_SIZE skipped"}), "line 'moved ... -> 3840x2160 ... WM_SIZE skipped'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 1 && o.system_size == 1, "base: ours 1, system 1");
        return failures;
      },
      .base_fails_new = true,
      .base_checks_new = false,
  });
  cases.push_back({
      .id = "FF-T4",  // as T3, the procedure handles WM_WINDOWPOSCHANGED without DefWindowProc.
      .run = [&] {
        WindowCounts counts;
        counts.swallow_pos_changed = true;
        return run_main_thread_case(WS_OVERLAPPEDWINDOW, small_rect, &counts, nullptr);
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, o.ours_size == 0 && o.system_size == 0, "ours 0, system 0");
        check(&failures, o.pos_changed == 1 && o.last_pos_width == static_cast<int>(TARGET_WIDTH) && o.last_pos_height == static_cast<int>(TARGET_HEIGHT),
              "1 WINDOWPOSCHANGED with cx 3840 cy 2160");
        if (check_lines) check(&failures, line_has(o, {"(moved: ", "WM_SIZE skipped"}), "line 'moved ... WM_SIZE skipped'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 1, "base: ours 1");
        return failures;
      },
      .base_fails_new = true,
      .base_checks_new = false,
  });
  cases.push_back({
      .id = "FF-T5",  // window on a second thread with its own message loop: SWP_ASYNCWINDOWPOS posts the request.
      .run = [&] {
        WindowCounts counts;
        HWND hwnd = nullptr;
        DWORD window_thread_id = 0;
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::thread window_thread([&] {
          window_thread_id = GetCurrentThreadId();
          if (SetThreadDesktop(desktop) != FALSE) {
            hwnd = create_window(WS_OVERLAPPEDWINDOW, small_rect, &counts);
          }
          SetEvent(ready);
          if (hwnd == nullptr) return;
          MSG msg = {};
          while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            DispatchMessageW(&msg);
          }
        });
        WaitForSingleObject(ready, INFINITE);
        CloseHandle(ready);
        if (hwnd == nullptr) {
          std::printf("FF-T5 window thread: no window (%lu)\n", GetLastError());
          ExitProcess(1);
        }
        Observation observation = observe_apply(hwnd, &counts, true);
        SendMessageW(hwnd, WM_CLOSE, 0, 0);
        PostThreadMessageW(window_thread_id, WM_QUIT, 0, 0);
        window_thread.join();
        return observation;
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, client_is_target(o), "final client 3840x2160");
        check(&failures, o.target_size >= 1, ">= 1 WM_SIZE of 3840x2160");
        if (check_lines) check(&failures, sent_agrees(o), "ours 1 exactly when the line says 'sent'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 1, "base: ours 1");
        return failures;
      },
      .base_fails_new = false,
      .base_checks_new = false,
  });
  cases.push_back({
      .id = "FF-T6",  // WS_OVERLAPPEDWINDOW already at the centred rect (N1: the border state before its removal).
      .run = [&] {
        WindowCounts counts;
        return run_main_thread_case(WS_OVERLAPPEDWINDOW, desired_rect, &counts, nullptr);
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, client_is_target(o), "client 3840x2160");
        check(&failures, o.ours_size == 0 && o.system_size == 1, "ours 0, system 1");
        if (check_lines) check(&failures, line_has(o, {"(moved: ", "borderless 0", "WM_SIZE skipped"}), "line 'moved ... borderless 0 ... WM_SIZE skipped'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 0 && o.pos_changed == 0, "base: early exit (ours 0, 0 WINDOWPOSCHANGED)");
        check(&failures, o.client_width < static_cast<LONG>(TARGET_WIDTH) || o.client_height < static_cast<LONG>(TARGET_HEIGHT), "base: client smaller than 3840x2160");
        return failures;
      },
      .base_fails_new = true,
      .base_checks_new = false,
  });
  cases.push_back({
      .id = "FF-T7",  // minimised 1280x720 window: the restore branch.
      .run = [&] {
        WindowCounts counts;
        return run_main_thread_case(WS_OVERLAPPEDWINDOW, small_rect, &counts, [](HWND hwnd) { ShowWindow(hwnd, SW_MINIMIZE); });
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        if (check_lines) {
          check(&failures, line_has(o, {"(moved: ", "restored 1"}), "line 'moved ... restored 1'");
          check(&failures, sent_agrees(o), "ours 1 exactly when the line says 'sent'");
        }
        check(&failures, (o.ours_size == 1) == !client_is_target(o), "ours 1 exactly when the client after the restore is not 3840x2160");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 1, "base: ours 1");
        return failures;
      },
      .base_fails_new = false,
      .base_checks_new = false,
  });
  cases.push_back({
      .id = "FF-T8",  // the procedure refuses sizes above 1920x1080 (WM_WINDOWPOSCHANGING): the size stays pending.
      .run = [&] {
        WindowCounts counts;
        counts.refuse_above_width = 1920;
        counts.refuse_above_height = 1080;
        return run_main_thread_case(WS_OVERLAPPEDWINDOW, small_rect, &counts, nullptr);
      },
      .expect_new = [&](const Observation& o, bool check_lines) {
        std::string failures;
        check(&failures, o.ours_size == 1, "ours 1");
        check(&failures, !client_is_target(o), "client not 3840x2160");
        if (check_lines) check(&failures, line_has(o, {"(moved: ", "WM_SIZE sent"}), "line 'moved ... WM_SIZE sent'");
        return failures;
      },
      .expect_base = [&](const Observation& o) {
        std::string failures;
        check(&failures, o.ours_size == 1, "base: ours 1");
        return failures;
      },
      .base_fails_new = false,
      .base_checks_new = true,
  });

  int failures = 0;
  for (const TestCase& test_case : cases) {
    running_case = test_case.id;
    deadline = GetTickCount64() + 5000;
    const Observation o = test_case.run();
    deadline = 0;

    const std::string new_failures = test_case.expect_new(o, !base_mode);
    std::string verdict = new_failures.empty() ? "new PASS" : ("new FAIL (" + new_failures + ")");
    if (base_mode) {
      const std::string base_failures = test_case.expect_base(o);
      const bool new_as_required = (test_case.base_fails_new && !new_failures.empty())
                                   || (test_case.base_checks_new && new_failures.empty())
                                   || (!test_case.base_fails_new && !test_case.base_checks_new);
      verdict += base_failures.empty() ? ", base counts MATCH" : (", base counts MISMATCH (" + base_failures + ")");
      verdict += new_as_required ? ", control OK" : ", control WRONG";
      if (!base_failures.empty() || !new_as_required) ++failures;
    } else if (!new_failures.empty()) {
      ++failures;
    }
    std::printf("%s applied %d ours %d system %d target_size %d pos_changed %d pos %dx%d client %ldx%ld lines %zu: %s\n",
                test_case.id, o.applied ? 1 : 0, o.ours_size, o.system_size, o.target_size, o.pos_changed,
                o.last_pos_width, o.last_pos_height, o.client_width, o.client_height, o.lines.size(), verdict.c_str());
    for (const std::string& line : o.lines) {
      std::printf("  log: %s\n", line.c_str());
    }
  }
  std::printf("%s: %d failed\n", (base_mode ? "control" : "new"), failures);
  return failures == 0 ? 0 : 1;
}
