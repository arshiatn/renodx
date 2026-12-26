/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * What the game binds behind its tone mapper (talesofarise/late_targets.hpp as this add-on installs it), on the CPU: the add-on's
 * bind handler and then utils' (resource_upgrade.hpp OnBindRenderTargetsAndDepthStencil), in ReShade's order, on resource records
 * as the swap chain module leaves them. The command list records the targets utils binds: a 16-bit clone keeps a highlight of
 * 4.0, the 8-bit original stops it at 1.
 *  list      the ten tone mappers switch the flag on once drawn, FXAA's four builds switch their target.
 *  late      a pass that stands in no list, behind the tone mapper: its clone is bound. Empty places beside it do not count.
 *            CONTROL: without the add-on's handler the 8-bit target stays.
 *  gbuffer   four targets behind the tone mapper: all stay 8-bit, with the handler installed as the add-on's own line does (read
 *            from addon.cpp: false there fails here). CONTROL: they switch with single targets only off.
 *  early     before the tone mapper nothing switches.
 *  present   behind the next present neither. CONTROL: without the present's handler the target switches.
 *  stock     a target of a kind the add-on does not widen stays.
 * Argument: <source folder>. Run by test/tw_expeditions_unit (after the expeditionsrome target); exit code 0 when every check holds.
 */

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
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

#include "./reshade_mocks.hpp"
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

namespace late_test {

using namespace reshade::api;  // NOLINT(google-build-using-namespace)
namespace late = talesofarise::late_targets;
namespace res = renodx::utils::resource;

constexpr uint64_t CLONE = 0x1000u;  // a clone's handle: the original's + CLONE
constexpr uint64_t VIEW = 0x100u;    // a target's view: its handle + VIEW

struct Device : mock::Device {
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { *data = 0u; }
  resource get_resource_from_view(resource_view view) const override { return {view.handle - VIEW}; }
};

// Records the targets utils binds in place of the game's; any other call throws.
struct CommandList : mock::CommandList {
  std::vector<uint64_t> bound;
  void bind_render_targets_and_depth_stencil(uint32_t count, const resource_view* rtvs, resource_view) override {
    bound.clear();
    for (uint32_t i = 0; i < count; ++i) bound.push_back(rtvs[i].handle);
  }
};

}  // namespace late_test

int main(int argc, char** argv) try {
  using namespace late_test;  // NOLINT(google-build-using-namespace)
  res::upgrade::Use(DLL_PROCESS_ATTACH);
  res::ResourceUpgradeInfo frame_kind = {.old_format = format::b8g8r8a8_typeless, .new_format = format::r16g16b16a16_float,
                                         .use_resource_view_cloning = true, .use_resource_view_hot_swap = true};
  // AttachAddon itself starts the helper and the hooks: its line is read instead.
  std::ifstream file(std::string(argc > 1 ? argv[1] : ".") + "/addon.cpp", std::ios::binary);
  const std::string addon{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  const bool installs_single = addon.find("\n  talesofarise::late_targets::Install(true);") != std::string::npos;
  const bool installs_all = addon.find("\n  talesofarise::late_targets::Install(false);") != std::string::npos;
  if (installs_single == installs_all) throw std::runtime_error("addon.cpp: no single line late_targets::Install(true / false)");
  late::Install(installs_single);

  int failures = 0;
  const auto check = [&failures](bool condition, const char* label) {
    std::printf("%s %s\n", condition ? "PASS" : "FAIL", label);
    failures += condition ? 0 : 1;
  };

  Device device;
  uint64_t next = 0x10000u;
  // A new 8-bit target with its clone and view made, as at its creation: its view.
  const auto target = [&next](res::ResourceUpgradeInfo* clone_target) {
    const uint64_t handle = next;
    next += 0x10000u;
    res::UpsertResourceInfo({handle}, [handle, clone_target](res::ResourceInfo* info, bool) {
      *info = {
          .desc = resource_desc(3840u, 2160u, 1u, 1u, format::b8g8r8a8_typeless, 1u, memory_heap::gpu_only,
                                resource_usage::render_target | resource_usage::shader_resource),
          .clone_desc = resource_desc(3840u, 2160u, 1u, 1u, format::r16g16b16a16_float, 1u, memory_heap::gpu_only,
                                      resource_usage::render_target | resource_usage::shader_resource),
          .resource = {handle},
          .clone = {handle + CLONE},
          .clone_target = clone_target,
      };
      info->resource_view_handles.insert(handle + VIEW);
    });
    res::UpsertResourceViewInfo({handle + VIEW}, [handle, clone_target](res::ResourceViewInfo* info, bool) {
      *info = {
          .view = {handle + VIEW},
          .clone = {handle + VIEW + CLONE},
          .original_resource = {handle},
          .clone_resource = {handle + CLONE},
          .clone_target = clone_target,
          .usage = resource_usage::render_target,
      };
    });
    return resource_view{handle + VIEW};
  };
  // The game binds `targets`: how many of them are the 16-bit clones then.
  const auto widened = [&device](const std::vector<resource_view>& targets, bool with_addon = true) {
    CommandList commands;
    commands.owner = &device;
    if (with_addon) {
      late::OnBindRenderTargetsAndDepthStencil(&commands, static_cast<uint32_t>(targets.size()), targets.data(), {0u});
    }
    res::upgrade::OnBindRenderTargetsAndDepthStencil(&commands, static_cast<uint32_t>(targets.size()), targets.data(), {0u});
    int count = 0;
    for (size_t i = 0; i < commands.bound.size(); ++i) count += (commands.bound[i] == targets[i].handle + CLONE) ? 1 : 0;
    return count;
  };
  const auto new_frame = [] { late::OnPresent(nullptr, nullptr, nullptr, nullptr, 0u, nullptr); };

  BuildRuntimeData();
  bool every_tone_mapper = true;
  for (const uint32_t hash : expeditionsrome::dlss_graphics::TONEMAPPER_SHADERS) {
    new_frame();
    const auto& drawn = custom_shaders.at(hash).on_drawn;
    if (drawn != nullptr) drawn(nullptr);
    every_tone_mapper = every_tone_mapper && late::frame_tonemapped.load();
  }
  check(every_tone_mapper, "list: each of the ten tone mappers switches the flag on");
  bool every_fxaa = true;
  for (const uint32_t hash : {0x8533AF0Cu, 0xEB9439E9u, 0x93D6EB9Cu, 0xB8015D48u}) {
    const auto entry = custom_shaders.find(hash);
    every_fxaa = every_fxaa && entry != custom_shaders.end() && entry->second.on_draw != nullptr && entry->second.code.empty();
  }
  check(every_fxaa, "list: FXAA's four builds switch their target, the game's code");

  new_frame();
  check(widened({target(&frame_kind)}) == 0, "early: before the tone mapper nothing switches");

  late::frame_tonemapped.store(true);
  check(widened({target(&frame_kind)}) == 1, "late: a pass in no list draws into the 16-bit clone");
  check(widened({target(&frame_kind), {0u}, {0u}, {0u}, {0u}, {0u}, {0u}, {0u}}) == 1, "late: seven empty places beside the target");
  check(widened({target(&frame_kind)}, false) == 0, "CONTROL late: without the add-on's handler the target stays 8-bit");
  check(widened({target(nullptr)}) == 0, "stock: a target of another kind stays");

  const std::vector<resource_view> gbuffer = {target(&frame_kind), target(&frame_kind), target(&frame_kind), target(&frame_kind)};
  check(widened(gbuffer) == 0, "gbuffer: four targets stay 8-bit");
  late::single_targets_only = false;
  check(widened(gbuffer) == 4, "CONTROL gbuffer: with single targets only off all four switch");
  late::single_targets_only = true;

  check(late::frame_tonemapped.load() && widened({target(&frame_kind)}) == 1, "CONTROL present: without a present the flag stays on");
  new_frame();
  check(widened({target(&frame_kind)}) == 0, "present: the next frame starts with nothing switched");

  std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAILED: %s\n", error.what());
  return 1;
}
