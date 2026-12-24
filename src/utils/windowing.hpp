/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <shared_mutex>

#include "./data.hpp"
#include "./log.hpp"
#include "./platform.hpp"

namespace renodx::utils::windowing {

using WindowMessageCallback = bool (*)(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    LRESULT* out_result,
    void* callback_context);

struct WindowProcHookData {
  WNDPROC original_proc = nullptr;
  // The A calls would turn a Unicode window's typed text into the PC's code page.
  bool is_unicode = false;
  WindowMessageCallback callback = nullptr;
  void* callback_context = nullptr;
};

static data::ParallelNodeHashMap<HWND, WindowProcHookData, std::shared_mutex> g_wndprocs;
static std::shared_mutex g_wndproc_hook_mutex;

static bool TryGetClientRect(HWND hwnd, RECT* rect) {
  if (hwnd == nullptr || rect == nullptr) return false;
  return GetClientRect(hwnd, rect) != FALSE;
}

static void RestoreWindowIfMinimized(HWND window, bool allow_activate) {
  if (window == nullptr) return;
  if (IsIconic(window) == FALSE) return;
  ShowWindow(window, allow_activate ? SW_RESTORE : SW_SHOWNOACTIVATE);
}

static bool DefaultSwapchainWindowMessageCallback(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    LRESULT* out_result,
    void* callback_context) {
  if (msg == WM_ACTIVATEAPP && (wparam != FALSE)) {
    RestoreWindowIfMinimized(hwnd, true);
  }
  return false;
}

// The topmost procedure, read with the window's present kind: the other kind's call gives a handle, not the address.
static WNDPROC GetWindowProc(HWND hwnd) {
  const auto get_window_long = (IsWindowUnicode(hwnd) != FALSE ? GetWindowLongPtrW : GetWindowLongPtrA);
  return reinterpret_cast<WNDPROC>(get_window_long(hwnd, GWLP_WNDPROC));
}

static LRESULT CALLBACK SwapchainWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  WindowProcHookData hook_data = {};
  g_wndprocs.if_contains(hwnd, [&hook_data](const std::pair<const HWND, WindowProcHookData>& pair) {
    hook_data = pair.second;
  });
  if (msg == WM_NCDESTROY) {
    g_wndprocs.erase(hwnd);
  }

  if (hook_data.callback != nullptr) {
    LRESULT callback_result = 0;
    if (hook_data.callback(hwnd, msg, wparam, lparam, &callback_result, hook_data.callback_context)) {
      return callback_result;
    }
  }

  if (hook_data.original_proc != nullptr) {
    const auto call_window_proc = (hook_data.is_unicode ? CallWindowProcW : CallWindowProcA);
    return call_window_proc(hook_data.original_proc, hwnd, msg, wparam, lparam);
  }
  const auto def_window_proc = (IsWindowUnicode(hwnd) != FALSE ? DefWindowProcW : DefWindowProcA);
  return def_window_proc(hwnd, msg, wparam, lparam);
}

static bool HookSwapchainWindowProc(
    HWND hwnd,
    WindowMessageCallback callback = DefaultSwapchainWindowMessageCallback,
    void* callback_context = nullptr) {
  if (hwnd == nullptr) return false;
  if (callback == nullptr) {
    callback = DefaultSwapchainWindowMessageCallback;
  }

  const std::scoped_lock lock(g_wndproc_hook_mutex);
  const bool already_hooked = g_wndprocs.modify_if(
      hwnd,
      [callback, callback_context](std::pair<const HWND, WindowProcHookData>& pair) {
        // Left below another procedure by UnhookSwapchainWindowProc.
        if (pair.second.callback == nullptr) {
          pair.second.callback = callback;
          pair.second.callback_context = callback_context;
        }
      });
  if (already_hooked) return true;

  const auto current_proc = GetWindowProc(hwnd);
  if (current_proc == nullptr || current_proc == SwapchainWndProc) {
    reshade::log::message(reshade::log::level::warning,
                          "utils::windowing::HookSwapchainWindowProc(failed)");
    return false;
  }

  // Before the procedure is in: a message in between would miss the window's own one.
  const bool is_unicode = IsWindowUnicode(hwnd) != FALSE;
  g_wndprocs.insert_or_assign(
      hwnd,
      WindowProcHookData{
          .original_proc = current_proc,
          .is_unicode = is_unicode,
          .callback = callback,
          .callback_context = callback_context,
      });

  const auto set_window_long = (is_unicode ? SetWindowLongPtrW : SetWindowLongPtrA);
  const auto original = reinterpret_cast<WNDPROC>(
      set_window_long(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SwapchainWndProc)));
  if (original == nullptr || original == SwapchainWndProc) {
    g_wndprocs.erase(hwnd);
    reshade::log::message(reshade::log::level::warning,
                          "utils::windowing::HookSwapchainWindowProc(failed)");
    return false;
  }

  if (original != current_proc) {
    g_wndprocs.modify_if(hwnd, [original](std::pair<const HWND, WindowProcHookData>& pair) {
      pair.second.original_proc = original;
    });
  }
  return true;
}

static bool UnhookSwapchainWindowProc(HWND hwnd) {
  if (hwnd == nullptr) return false;

  const std::scoped_lock lock(g_wndproc_hook_mutex);
  WindowProcHookData hook_data = {};
  const bool hooked =
      g_wndprocs.if_contains(hwnd, [&hook_data](const std::pair<const HWND, WindowProcHookData>& pair) {
        hook_data = pair.second;
      });
  if (!hooked || hook_data.original_proc == nullptr) return false;

  if (IsWindow(hwnd) == FALSE) {
    g_wndprocs.erase(hwnd);
    return true;
  }

  if (GetWindowProc(hwnd) != SwapchainWndProc) {
    // Putting the old procedure back would cut out the ones above. Ours stays below them and only passes on, so its
    // code must stay loaded.
    if (!platform::PinModule(reinterpret_cast<const void*>(&SwapchainWndProc))) {
      reshade::log::message(reshade::log::level::error,
                            "utils::windowing::UnhookSwapchainWindowProc(module not pinned)");
    }
    g_wndprocs.modify_if(hwnd, [](std::pair<const HWND, WindowProcHookData>& pair) {
      pair.second.callback = nullptr;
      pair.second.callback_context = nullptr;
    });
    return true;
  }

  const auto set_window_long = (hook_data.is_unicode ? SetWindowLongPtrW : SetWindowLongPtrA);
  if (set_window_long(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hook_data.original_proc)) == 0) {
    return false;
  }

  g_wndprocs.erase(hwnd);
  return true;
}

static bool IsBorderlessStyle(LONG_PTR style, LONG_PTR exstyle) {
  return (style & (WS_BORDER | WS_THICKFRAME | WS_DLGFRAME)) == 0
         && (exstyle & (WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE)) == 0;
}

static bool IsBorderlessWindow(HWND hwnd) {
  if (hwnd == nullptr) return false;
  const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
  const LONG_PTR exstyle = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
  return IsBorderlessStyle(style, exstyle);
}

static void RemoveWindowBorder(HWND window) {
  if (window == nullptr) return;

  const auto current_style = GetWindowLongPtr(window, GWL_STYLE);
  if (current_style != 0) {
    const auto new_style = current_style & ~WS_BORDER & ~WS_THICKFRAME & ~WS_DLGFRAME;
    if (new_style != current_style) {
      SetWindowLongPtr(window, GWL_STYLE, new_style);
    }
  }

  const auto current_exstyle = GetWindowLongPtr(window, GWL_EXSTYLE);
  if (current_exstyle != 0) {
    const auto new_exstyle = current_exstyle & ~WS_EX_CLIENTEDGE & ~WS_EX_WINDOWEDGE;
    if (new_exstyle != current_exstyle) {
      SetWindowLongPtr(window, GWL_EXSTYLE, new_exstyle);
    }
  }
}

static bool GetMonitorRect(HWND hwnd, RECT* rect) {
  if (hwnd == nullptr || rect == nullptr) return false;

  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (monitor == nullptr) return false;

  MONITORINFO monitor_info = {};
  monitor_info.cbSize = sizeof(MONITORINFO);
  if (GetMonitorInfo(monitor, &monitor_info) == FALSE) return false;

  *rect = monitor_info.rcMonitor;
  return true;
}

static bool ComputeCenteredRect(const RECT& container, uint32_t width, uint32_t height, RECT* rect) {
  if (rect == nullptr || width == 0 || height == 0) return false;

  const int container_width = container.right - container.left;
  const int container_height = container.bottom - container.top;
  const int target_width = static_cast<int>(width);
  const int target_height = static_cast<int>(height);

  const int left = container.left + std::max((container_width - target_width) / 2, 0);
  const int top = container.top + std::max((container_height - target_height) / 2, 0);

  rect->left = left;
  rect->top = top;
  rect->right = left + target_width;
  rect->bottom = top + target_height;
  return true;
}

static bool SetWindowPositionAndSize(
    HWND hwnd,
    int left,
    int top,
    uint32_t width,
    uint32_t height,
    UINT flags = SWP_ASYNCWINDOWPOS | SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOZORDER,
    HWND insert_after = nullptr) {
  if (hwnd == nullptr) return false;

  RECT rect = {};
  if (GetWindowRect(hwnd, &rect) == FALSE) return false;

  return SetWindowPos(
             hwnd,
             insert_after,
             left,
             top,
             static_cast<int>(width),
             static_cast<int>(height),
             flags)
         != FALSE;
}

static bool CanApplyFakeFullscreen(HWND hwnd) {
  if (hwnd == nullptr) return false;
  if (IsWindow(hwnd) == FALSE) return false;
  if (IsWindowVisible(hwnd) == FALSE) return false;
  if (IsIconic(hwnd) != FALSE) return false;
  return GetForegroundWindow() == hwnd;
}

static bool ApplyFakeFullscreen(HWND hwnd, uint32_t width, uint32_t height) {
  if (hwnd == nullptr || width == 0 || height == 0) return false;

  RECT monitor_rect = {};
  if (!GetMonitorRect(hwnd, &monitor_rect)) return false;

  RECT desired_rect = {};
  if (!ComputeCenteredRect(monitor_rect, width, height, &desired_rect)) return false;

  // Read before the removal: a border the game put back needs SWP_FRAMECHANGED to give the client area its size.
  const bool was_borderless = IsBorderlessWindow(hwnd);
  RemoveWindowBorder(hwnd);

  RECT current_rect = {};
  if (GetWindowRect(hwnd, &current_rect) == FALSE) return false;
  const bool already_positioned =
      was_borderless
      && current_rect.left == desired_rect.left
      && current_rect.top == desired_rect.top
      && current_rect.right == desired_rect.right
      && current_rect.bottom == desired_rect.bottom;
  if (already_positioned) {
    renodx::utils::log::i("utils::windowing::ApplyFakeFullscreen(in place: ", width, "x", height, " at ", desired_rect.left, ",", desired_rect.top, ")");
    return true;
  }

  RECT client_before = {};
  TryGetClientRect(hwnd, &client_before);

  HWND foreground = GetForegroundWindow();
  const bool was_foreground = (foreground == hwnd);

  if (!SetWindowPositionAndSize(
          hwnd,
          desired_rect.left,
          desired_rect.top,
          width,
          height,
          SWP_ASYNCWINDOWPOS | SWP_FRAMECHANGED | SWP_SHOWWINDOW | (was_foreground ? 0 : SWP_NOACTIVATE),
          HWND_TOP)) {
    return false;
  }

  const bool restored = IsIconic(hwnd) == TRUE;
  if (restored) {
    ShowWindow(hwnd, was_foreground ? SW_RESTORE : SW_SHOWNOACTIVATE);
  }

  UpdateWindow(hwnd);

  // A SetWindowPos or ShowWindow on this input queue has finished here: DefWindowProc's WM_WINDOWPOSCHANGED already
  // sent the game its WM_SIZE (or the game handled WM_WINDOWPOSCHANGED itself), and a client area that kept its size
  // needs none. SWP_ASYNCWINDOWPOS posts the request to another queue's thread, and a game may refuse the size: only
  // while the client area lacks the size is it sent here.
  RECT client_after = {};
  const bool client_has_size = TryGetClientRect(hwnd, &client_after)
                               && client_after.right - client_after.left == static_cast<LONG>(width)
                               && client_after.bottom - client_after.top == static_cast<LONG>(height);
  renodx::utils::log::i(
      "utils::windowing::ApplyFakeFullscreen(moved: window ", current_rect.left, ",", current_rect.top, " ",
      current_rect.right - current_rect.left, "x", current_rect.bottom - current_rect.top,
      ", client ", client_before.right - client_before.left, "x", client_before.bottom - client_before.top,
      " -> ", client_after.right - client_after.left, "x", client_after.bottom - client_after.top,
      ", borderless ", was_borderless, ", restored ", restored, ", WM_SIZE ", (client_has_size ? "skipped" : "sent"), ")");
  if (!client_has_size) {
    SendMessage(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(width, height));
  }

  return true;
}

static bool ApplyFakeFullscreen(reshade::api::swapchain* swapchain, const reshade::api::resource_desc& desc) {
  if (swapchain == nullptr) return false;

  HWND hwnd = static_cast<HWND>(swapchain->get_hwnd());
  if (hwnd == nullptr) return false;

  const uint32_t texture_width = desc.texture.width;
  const uint32_t texture_height = desc.texture.height;
  if (texture_width == 0 || texture_height == 0) return false;

  return ApplyFakeFullscreen(hwnd, texture_width, texture_height);
}

}  // namespace renodx::utils::windowing
