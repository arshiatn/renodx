/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// zz_capture.addon64: the frame as it goes to the display. Its present callback runs after RenoDX's (add-ons register
// in load order, and this file's name sorts after renodx-*), so it sees the swap chain proxy's output, and before
// ReShade's own runtime and GUI draw into the back buffer (the present event comes first).
// RENODX_CAPTURE_EVERY=1: every present; =app: each present with RENODX_CAPTURE_NOW=1 in the app's environment then.
// RENODX_CAPTURE_AT=<s>[,<s>...]: once at each second after the first present.
// Each capture: capture_<present>.raw in RENODX_CAPTURE_DIR (else the exe's folder), a Header then tight rows.
// RENODX_CAPTURE_LOADER_SHOTS=1: also the present after each read-back of the loader's picture (the resource the app
// copies into the swap chain's buffer) into a CPU-readable texture, as loadershot_<n>_<present>.raw, n counted from 1.
// The 64-bit loader takes its ATTILA_TEST_SHOTS pictures that way (Sol 1.3.28 dx11_device.inc dx_test_shot, right
// before its copy into buffer 0). Under RenoDX that read-back stayed empty until R-2335: the picture's clone (RGBA16F)
// does not copy into the RGBA8 texture, and utils::resource::upgrade::OnCopyResource dropped the copy (R-2267); it draws
// the clone into an 8-bit texture now (DrawToEightBit). This frame is the same moment as it goes to the display.

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

extern "C" __declspec(dllexport) const char* NAME = "zz_capture";
extern "C" __declspec(dllexport) const char* DESCRIPTION = "Writes the swap chain's back buffer after the add-ons' present work.";

namespace {

struct Header {
  char magic[8] = {'R', 'D', 'X', 'C', 'A', 'P', '1', 0};
  uint32_t format = 0;  // reshade::api::format
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t row_pitch = 0;  // bytes of one row in the file
  uint32_t present = 0;
  uint16_t api = 0;          // reshade::api::device_api
  uint16_t color_space = 0;  // reshade::api::color_space, the chain's for this present (what its last SetColorSpace1 set)
};

struct Staging {
  reshade::api::device* device = nullptr;
  reshade::api::resource resource = {0};
  reshade::api::resource_desc desc = {};
};

// RENODX_CAPTURE_LOADER_SHOTS: copy_resource and present may come on different threads, and a copy reads the buffer
// and the picture together: one lock for the three.
struct LoaderShots {
  std::shared_mutex mutex;
  uint64_t back_buffer = 0u;  // the swap chain's current buffer at the last present
  uint64_t picture = 0u;      // the last resource the app copied into it
  uint32_t pending = 0u;      // read-backs of the picture since the last present
};

Staging staging;
uint32_t present_count = 0;
std::optional<std::chrono::steady_clock::time_point> first_present;
std::vector<double> capture_seconds;
bool capture_every = false;
bool capture_when_asked = false;
bool follow_loader_shots = false;
LoaderShots loader_shots;
uint32_t loader_shots_taken = 0;  // present thread only, as present_count
std::filesystem::path capture_dir;

void ReleaseStaging() {
  if (staging.device != nullptr && staging.resource.handle != 0u) {
    staging.device->destroy_resource(staging.resource);
  }
  staging = {};
}

void OnDestroyDevice(reshade::api::device* device) {
  if (device == staging.device) {
    ReleaseStaging();
  }
}

// Only watches: the app's copy is never changed (false).
bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource dest) {
  const std::unique_lock lock(loader_shots.mutex);
  if (dest.handle == loader_shots.back_buffer) {
    loader_shots.picture = source.handle;
  } else if (source.handle == loader_shots.picture
             && cmd_list->get_device()->get_resource_desc(dest).heap == reshade::api::memory_heap::gpu_to_cpu) {
    ++loader_shots.pending;
  }
  return false;
}

void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain, const reshade::api::rect*,
               const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  const uint32_t present = ++present_count;
  const auto now = std::chrono::steady_clock::now();
  if (!first_present.has_value()) {
    first_present = now;
  }
  bool capture = capture_every;
  if (char value[2] = {}; capture_when_asked && GetEnvironmentVariableA("RENODX_CAPTURE_NOW", value, sizeof(value)) == 1) {
    capture = value[0] == '1';
  }
  const double seconds = std::chrono::duration<double>(now - *first_present).count();
  while (!capture_seconds.empty() && seconds >= capture_seconds.front()) {
    capture_seconds.erase(capture_seconds.begin());
    capture = true;
  }
  uint32_t read_backs = 0u;
  if (follow_loader_shots) {
    const std::unique_lock lock(loader_shots.mutex);
    loader_shots.back_buffer = swapchain->get_current_back_buffer().handle;
    read_backs = std::exchange(loader_shots.pending, 0u);
  }
  uint32_t loader_shot = 0u;  // the read-back this present stands in for, counted from 1; 0: none
  if (read_backs != 0u) {
    loader_shot = ++loader_shots_taken;
    if (read_backs > 1u) {
      reshade::log::message(reshade::log::level::warning,
                            std::format("zz_capture: {} read-backs of the picture before present {}: one frame for them", read_backs, present).c_str());
    }
  }
  if (!capture && loader_shot == 0u) return;

  auto* device = swapchain->get_device();
  const reshade::api::resource back_buffer = swapchain->get_current_back_buffer();
  const reshade::api::resource_desc back_desc = device->get_resource_desc(back_buffer);
  if (staging.device != device || staging.desc.texture.width != back_desc.texture.width
      || staging.desc.texture.height != back_desc.texture.height || staging.desc.texture.format != back_desc.texture.format) {
    ReleaseStaging();
    staging.desc = reshade::api::resource_desc(back_desc.texture.width, back_desc.texture.height, 1, 1, back_desc.texture.format, 1,
                                               reshade::api::memory_heap::gpu_to_cpu, reshade::api::resource_usage::copy_dest);
    if (!device->create_resource(staging.desc, nullptr, reshade::api::resource_usage::copy_dest, &staging.resource)) {
      reshade::log::message(reshade::log::level::error, "zz_capture: no staging texture");
      staging = {};
      return;
    }
    staging.device = device;
  }

  auto* cmd_list = queue->get_immediate_command_list();
  cmd_list->barrier(back_buffer, reshade::api::resource_usage::present, reshade::api::resource_usage::copy_source);
  cmd_list->copy_texture_region(back_buffer, 0, nullptr, staging.resource, 0, nullptr);
  cmd_list->barrier(back_buffer, reshade::api::resource_usage::copy_source, reshade::api::resource_usage::present);
  queue->flush_immediate_command_list();
  queue->wait_idle();

  reshade::api::subresource_data mapped = {};
  if (!device->map_texture_region(staging.resource, 0, nullptr, reshade::api::map_access::read_only, &mapped)) {
    reshade::log::message(reshade::log::level::error, "zz_capture: map failed");
    return;
  }
  const Header header = {
      .format = static_cast<uint32_t>(back_desc.texture.format),
      .width = back_desc.texture.width,
      .height = back_desc.texture.height,
      .row_pitch = reshade::api::format_row_pitch(back_desc.texture.format, back_desc.texture.width),
      .present = present,
      .api = static_cast<uint16_t>(device->get_api()),
      .color_space = static_cast<uint16_t>(swapchain->get_color_space()),
  };
  const auto write_frame = [&](const std::filesystem::path& path) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(&header), sizeof(header));
    for (uint32_t row = 0; row < header.height; ++row) {
      file.write(static_cast<const char*>(mapped.data) + (static_cast<size_t>(row) * mapped.row_pitch), header.row_pitch);
    }
  };
  if (capture) {
    write_frame(capture_dir / std::format("capture_{:05}.raw", present));
  }
  if (loader_shot != 0u) {
    write_frame(capture_dir / std::format("loadershot_{}_{:05}.raw", loader_shot, present));
    reshade::log::message(reshade::log::level::info, std::format("zz_capture: loader picture {} at present {}", loader_shot, present).c_str());
  }
  device->unmap_texture_region(staging.resource, 0);
}

void ReadArming() {
  char value[512] = {};
  const bool every_given = GetEnvironmentVariableA("RENODX_CAPTURE_EVERY", value, sizeof(value)) != 0;
  capture_every = every_given && value[0] == '1';
  capture_when_asked = every_given && std::strcmp(value, "app") == 0;
  follow_loader_shots = (GetEnvironmentVariableA("RENODX_CAPTURE_LOADER_SHOTS", value, sizeof(value)) != 0 && value[0] == '1');
  if (GetEnvironmentVariableA("RENODX_CAPTURE_AT", value, sizeof(value)) != 0) {
    char* next = nullptr;
    for (char* token = strtok_s(value, ",", &next); token != nullptr; token = strtok_s(nullptr, ",", &next)) {
      capture_seconds.push_back(std::strtod(token, nullptr));
    }
  }
  wchar_t dir[MAX_PATH] = {};
  if (GetEnvironmentVariableW(L"RENODX_CAPTURE_DIR", dir, MAX_PATH) != 0) {
    capture_dir = dir;
  } else {
    GetModuleFileNameW(nullptr, dir, MAX_PATH);
    capture_dir = std::filesystem::path(dir).parent_path();
  }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  switch (reason) {
    case DLL_PROCESS_ATTACH:
      if (!reshade::register_addon(module)) return FALSE;
      ReadArming();
      reshade::register_event<reshade::addon_event::present>(OnPresent);
      reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
      if (follow_loader_shots) {
        reshade::register_event<reshade::addon_event::copy_resource>(OnCopyResource);
      }
      break;
    case DLL_PROCESS_DETACH:
      if (follow_loader_shots) {
        reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyResource);
      }
      reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
      reshade::unregister_event<reshade::addon_event::present>(OnPresent);
      reshade::unregister_addon(module);
      break;
  }
  return TRUE;
}
