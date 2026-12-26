/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A copy of the finished frame into an 8-bit texture (a capture or fade), on the CPU: the add-on's copy_resource
 * handler (late_targets.hpp OnCopyResource) and then utils' (resource_upgrade.hpp OnCopyResource), in ReShade's order, on
 * resource records as the swap chain module leaves them. The command list records the copy utils issues. Its device is
 * D3D11 without utils' 8-bit draw (EightBitCopyData; test/resource_upgrade_transfer runs that draw): where utils would
 * draw an RGBA16F texture into an 8-bit one, no copy is issued, since D3D11 has no plain copy between the two.
 *  scrgb    scRGB: buffer 0 is the real RGBA16F buffer, its clone (the swap chain pass's copy) off. The capture's clone
 *           and its view made before the copy turn on, and buffer 0 is copied into the clone. CONTROL: before the fix
 *           the capture's clone stays off and the copy misses it (in game utils draws it into the 8-bit capture: clamped). Run here
 *           without the add-on's handler (plain).
 *  hdr10    HDR10: buffer 0's clone on; its clone is copied into the capture's clone, the capture's view reads it.
 *  early    before the tone mapper: the capture's clone and view stay off.
 *  into_bb  a copy into buffer 0 in scRGB: its clone and view stay off (the pass would overwrite it: black), the copy
 *           lands in the real buffer 0.
 *  stock    an 8-bit texture without an active clone: nothing turns on, the plain copy.
 *  float    CONTROL: an RGBA16F texture that is no swap chain buffer (clone off) turns nothing on.
 * Run by test/tw_tales_unit (after the talesofarise target); exit code 0 when every check holds.
 */

#include <cstdint>
#include <cstdio>
#include <exception>
#include <utility>
#include <vector>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-designated-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include "../addon.cpp"

#include "../../expeditionsrome/tests/reshade_mocks.hpp"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include "../../../../test/no_dialogs.hpp"

// The ReShade exports the utilities call (no ReShade in this process; ReShadeGetConfigValue is reshade_mocks.hpp's).
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace copy_test {

using namespace reshade::api;  // NOLINT(google-build-using-namespace)
namespace res = renodx::utils::resource;

struct Device : mock::Device {
  // None of utils' own objects on this device.
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { *data = 0u; }
};

// Records the copies utils issues; any other call throws.
struct CommandList : mock::CommandList {
  std::vector<std::pair<uint64_t, uint64_t>> copies;
  void copy_resource(resource source, resource dest) override { copies.emplace_back(source.handle, dest.handle); }
};

// A 1280x720 texture: its record and one shader resource view made with it (before any copy, as UE4's RHI makes a render
// target's views), their clones already made (no device call), enabled or not.
struct Texture {
  uint64_t handle = 0u;
  format format = format::unknown;
  bool swap_chain = false;
  res::ResourceUpgradeInfo* clone_target = nullptr;
  bool clone_enabled = false;
};

constexpr uint64_t CLONE = 0x1000u;  // a texture's clone handle: its handle + CLONE
constexpr uint64_t VIEW = 0x100u;    // its view: its handle + VIEW (the view's clone: + VIEW + CLONE)

struct Result {
  bool dest_clone_enabled = false;
  uint64_t dest_view = 0u;  // what a later bind of the destination's view reads: its clone view, or 0 (the original)
  std::vector<std::pair<uint64_t, uint64_t>> copies;
};

}  // namespace copy_test

int main() try {
  using namespace copy_test;  // NOLINT(google-build-using-namespace)
  renodx::utils::resource::upgrade::Use(DLL_PROCESS_ATTACH);
  // The swap chain module's targets: a back buffer's clone, and the post-tone-mapper frame's (addon.cpp ConfigureAddon).
  res::ResourceUpgradeInfo swap_chain_clone = {.old_format = format::r10g10b10a2_unorm, .new_format = format::r16g16b16a16_float};
  res::ResourceUpgradeInfo frame_clone = {.old_format = format::r8g8b8a8_unorm, .new_format = format::r16g16b16a16_float,
                                          .use_resource_view_cloning = true, .use_resource_view_hot_swap = true};
  const Texture scrgb_buffer = {.handle = 0x10000u, .format = format::r16g16b16a16_float, .swap_chain = true,
                                .clone_target = &swap_chain_clone, .clone_enabled = false};
  const Texture hdr10_buffer = {.handle = 0x20000u, .format = format::r10g10b10a2_unorm, .swap_chain = true,
                                .clone_target = &swap_chain_clone, .clone_enabled = true};
  const Texture capture = {.handle = 0x30000u, .format = format::r8g8b8a8_unorm, .clone_target = &frame_clone};
  const Texture capture_on = {.handle = 0x30000u, .format = format::r8g8b8a8_unorm, .clone_target = &frame_clone, .clone_enabled = true};
  const Texture stock = {.handle = 0x40000u, .format = format::r8g8b8a8_unorm};
  const Texture float_texture = {.handle = 0x50000u, .format = format::r16g16b16a16_float};

  // One game copy through both handlers, as ReShade calls them (the add-on registered before utils).
  Device device;
  const auto copy = [&device](const Texture& source, const Texture& dest, bool tonemapped, bool with_addon = true) {
    for (const Texture* texture : {&source, &dest}) {
      res::UpsertResourceInfo({texture->handle}, [texture](res::ResourceInfo* info, bool) {
        *info = {
            .desc = resource_desc(1280u, 720u, 1u, 1u, texture->format, 1u, memory_heap::gpu_only,
                                  resource_usage::render_target | resource_usage::shader_resource | resource_usage::copy_dest),
            .clone_desc = resource_desc(1280u, 720u, 1u, 1u, format::r16g16b16a16_float, 1u, memory_heap::gpu_only,
                                        resource_usage::render_target | resource_usage::shader_resource | resource_usage::copy_dest),
            .resource = {texture->handle},
            .clone = {texture->handle + CLONE},
            .clone_enabled = texture->clone_enabled,
            .is_swap_chain = texture->swap_chain,
            .clone_target = texture->clone_target,
        };
        info->resource_view_handles.insert(texture->handle + VIEW);
      });
      res::UpsertResourceViewInfo({texture->handle + VIEW}, [texture](res::ResourceViewInfo* info, bool) {
        *info = {
            .view = {texture->handle + VIEW},
            .clone = {texture->handle + VIEW + CLONE},
            .clone_enabled = texture->clone_enabled,
            .original_resource = {texture->handle},
            .clone_resource = {texture->handle + CLONE},
            .clone_target = texture->clone_target,
            .usage = resource_usage::shader_resource,
            .is_swap_chain = texture->swap_chain,
        };
      });
    }
    talesofarise::late_targets::frame_tonemapped.store(tonemapped);
    CommandList commands;
    commands.owner = &device;
    if (with_addon) {
      talesofarise::late_targets::OnCopyResource(&commands, {source.handle}, {dest.handle});
    }
    renodx::utils::resource::upgrade::OnCopyResource(&commands, {source.handle}, {dest.handle});
    Result result = {.dest_view = renodx::utils::resource::upgrade::GetResourceViewClone({dest.handle + VIEW}).handle,
                     .copies = commands.copies};
    res::GetResourceInfo({dest.handle}, [&result](const res::ResourceInfo& info) { result.dest_clone_enabled = info.clone_enabled; });
    return result;
  };

  int failures = 0;
  const auto check = [&failures](bool condition, const char* label) {
    std::printf("%s %s\n", condition ? "PASS" : "FAIL", label);
    failures += condition ? 0 : 1;
  };
  using Copies = std::vector<std::pair<uint64_t, uint64_t>>;
  const uint64_t capture_clone_view = capture.handle + VIEW + CLONE;

  const Result scrgb = copy(scrgb_buffer, capture, true);
  check(scrgb.dest_clone_enabled, "scrgb: the capture's clone turns on");
  check(scrgb.copies == Copies{{scrgb_buffer.handle, capture.handle + CLONE}}, "scrgb: buffer 0 copied into the capture's clone");
  check(scrgb.dest_view == capture_clone_view, "scrgb: the capture's view (made before the copy) then reads its clone");

  const Result plain = copy(scrgb_buffer, capture, true, false);
  check(!plain.dest_clone_enabled && plain.dest_view == 0u && plain.copies.empty(),
        "CONTROL, plain: without the add-on's handler the capture's clone and view stay off, and nothing is copied into it");

  const Result hdr10 = copy(hdr10_buffer, capture, true);
  check(hdr10.dest_clone_enabled, "hdr10: the capture's clone turns on");
  check(hdr10.copies == Copies{{hdr10_buffer.handle + CLONE, capture.handle + CLONE}}, "hdr10: buffer 0's clone copied into the capture's clone");
  check(hdr10.dest_view == capture_clone_view, "hdr10: the capture's view then reads its clone");

  const Result early = copy(scrgb_buffer, capture, false);
  check(!early.dest_clone_enabled && early.dest_view == 0u, "early: before the tone mapper the capture's clone and view stay off");
  check(early.copies.empty(), "early: no plain copy of RGBA16F into 8 bits");

  const Result into_bb = copy(capture_on, scrgb_buffer, true);
  check(!into_bb.dest_clone_enabled && into_bb.dest_view == 0u, "into_bb: buffer 0's clone and view stay off");
  check(into_bb.copies == Copies{{capture.handle + CLONE, scrgb_buffer.handle}}, "into_bb: the capture's clone copied into the real buffer 0");

  const Result stock_copy = copy(stock, capture, true);
  check(!stock_copy.dest_clone_enabled, "stock: an 8-bit source turns no clone on");
  check(stock_copy.copies == Copies{{stock.handle, capture.handle}}, "stock: the plain copy");

  // CONTROL: an RGBA16F texture that is no swap chain buffer, its clone off, is not the frame.
  const Result float_copy = copy(float_texture, capture, true);
  check(!float_copy.dest_clone_enabled && float_copy.dest_view == 0u, "float: a non-swap-chain RGBA16F source turns no clone on");
  check(float_copy.copies.empty(), "float: no plain copy of RGBA16F into 8 bits");

  std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAILED: %s\n", error.what());
  return 1;
}
