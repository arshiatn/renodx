/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <dxgi.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <format>
#include <string>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"

// Why the game's D3D11 device or swap chain went away, for a report's ReShade.log: a hung device (the game's own GPU
// work, the addon's within it), a reset (another device's work), no memory (the 32-bit games' address space) and the
// game's own teardown (a display or mode change) look alike without it. Its lines only at these two events, nothing per
// frame; GameInFront (device_loss's lines, rt_core's loading-screen test), FreeAddressSpace and AddressSpace serve the
// others too.
namespace twattila::device_end {

// The foreground window is one of this process's (a NULL foreground: not in front).
inline bool GameInFront() {
  DWORD process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &process);
  return process == GetCurrentProcessId();
}

// The address space left: free, of all (cheap).
inline std::string FreeAddressSpace() {
  MEMORYSTATUSEX memory = {.dwLength = sizeof(memory)};
  GlobalMemoryStatusEx(&memory);
  return std::format("address space free {} MB of {} MB", memory.ullAvailVirtual >> 20, memory.ullTotalVirtual >> 20);
}

// RENODX_TW_SO_CRUMBS=1 (a test switch, off; R-954): rt_core's event queries before and after each tessellated stream-output
// draw (WH3's terrain), as (frame << 8) | (draw << 1) | after: the last one put into the context and the last one the GPU
// was seen to pass (polled by the frame thread, which a hung GPU soon stops). A removed device's line says both.
inline std::atomic_uint64_t terrain_crumb_put = 0;
inline std::atomic_uint64_t terrain_crumb_passed = 0;

inline std::string TerrainCrumbs() {
  // 0: none yet (as LogRemoved reads it).
  const auto crumb = [](uint64_t id) -> std::string {
    if (id == 0) return "none";
    return std::format("frame {} draw {} {}", id >> 8, (id >> 1) & 0x7F, ((id & 1) != 0) ? "after" : "before");
  };
  return std::format("terrain crumbs: put {}, passed {}", crumb(terrain_crumb_put.load(std::memory_order_relaxed)),
                     crumb(terrain_crumb_passed.load(std::memory_order_relaxed)));
}

// That and the largest free block: a walk over the process's regions, 19-23 ms of the calling thread in Attila (fa8_ M4),
// so at most one an event (a device's end, a loading screen's release, the alt-tab chain), never per frame.
inline std::string AddressSpace() {
  SYSTEM_INFO system = {};
  GetSystemInfo(&system);
  SIZE_T largest_free = 0;
  auto address = reinterpret_cast<uintptr_t>(system.lpMinimumApplicationAddress);
  MEMORY_BASIC_INFORMATION region = {};
  while (address < reinterpret_cast<uintptr_t>(system.lpMaximumApplicationAddress)
         && VirtualQuery(reinterpret_cast<LPCVOID>(address), &region, sizeof(region)) != 0) {
    if (region.State == MEM_FREE) {
      largest_free = std::max(largest_free, region.RegionSize);
    }
    const uintptr_t next = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
    if (next <= address) break;  // the address space's end
    address = next;
  }
  return std::format("{}, largest free block {} MB", FreeAddressSpace(), largest_free >> 20);
}

// One line: the device's removed reason and, in a 32-bit game, the address space left.
inline void Log(reshade::api::device* device, const char* ended) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  const HRESULT reason = reinterpret_cast<ID3D11Device*>(device->get_native())->GetDeviceRemovedReason();
  std::string line = std::format("[Total War] The game's {} ends: the device's removed reason ", ended);
  switch (reason) {
    case S_OK:
      line += "S_OK (not removed)";
      break;
    case DXGI_ERROR_DEVICE_HUNG:
      line += "HUNG";
      break;
    case DXGI_ERROR_DEVICE_RESET:
      line += "RESET";
      break;
    case DXGI_ERROR_DEVICE_REMOVED:
      line += "REMOVED";
      break;
    case DXGI_ERROR_DRIVER_INTERNAL_ERROR:
      line += "DRIVER_INTERNAL_ERROR";
      break;
    case E_OUTOFMEMORY:
      line += "E_OUTOFMEMORY";
      break;
    default:
      line += std::format("0x{:08X}", static_cast<uint32_t>(reason));
      break;
  }
#if !defined(_WIN64)
  line += "; " + AddressSpace();
#endif
  line += ".";
  if (reason == S_OK) {
    renodx::utils::log::i(line);
  } else {
    renodx::utils::log::w(line);
  }
}

// A resize makes the swap chain again and is no end.
inline void OnDestroySwapchain(reshade::api::swapchain* swapchain, bool resize) {
  if (resize) return;
  Log(swapchain->get_device(), "swap chain");
}

}  // namespace twattila::device_end
