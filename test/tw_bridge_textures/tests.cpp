/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Every texture that the add-on shares with the helper, made by the add-on's own dlaa_bridge::Prepare with everything on at once. A format that
// D3D11 does not share (two 32-bit channels) or a list that forgot one costs an effect its texture, and all the game says is one line in its
// log: Far Water had none for weeks, its test had made a texture of its own. What can be asked for and what a set holds are read from the
// add-on (lists.py); a new option that is a switch is on here by itself.
// 1. With everything on, at 4K, then with smaller inputs (what does not depend on them is kept) and back: each handle of the block is there and
//    opens in D3D12 as the texture that the add-on holds.
// 2. Each option, changed alone, changes the set: else nobody looked at its texture. One that another option hides is looked at with that one changed.
// 3. The set's other shapes, the smallest one, and nothing left after it.
// In all of them the log has no warning, and the block names a texture exactly where the add-on holds one.
// 4. A set that can not be made: a format that D3D11 shares on no card, no video memory, another error. The log names the texture and the error,
//    the status line the reason, each its own; a refused one is asked for again only when an option or the device changes, the others after a wait.
// The helper is this program under the helper's name: it opens nothing (the real one: tw_helper_lifetime).
// bridge_textures.exe [small]: without the 4K part.
#include <windows.h>

#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <iterator>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/utils/vtable.hpp"

#include "bridge_lists.h"

extern "C" __declspec(dllexport) const char* const NAME = "tw_bridge_textures";

namespace {

namespace bridge_api = twattila::dlaa_bridge;
using Microsoft::WRL::ComPtr;

// Each name of lists.py's is a member, and a structured binding takes exactly as many names as the structure has members: none is left out.
[[maybe_unused]] void EveryOption(const bridge_api::PrepareOptions& options) {
  [[maybe_unused]] const auto& [BRIDGE_OPTION_NAMES] = options;
}
[[maybe_unused]] void EveryHandle(const bridge_api::internal::SharedSet& set) {
  [[maybe_unused]] const auto& [BRIDGE_SET_NAMES] = set;
}
static_assert(std::is_same_v<decltype(&bridge_api::Prepare), bool (*)(ID3D11Device*, UINT, UINT, bool, bool, DXGI_FORMAT, bool, uint32_t, uint32_t, uint32_t, bool,
                                                                      bridge_api::PrepareOptions)>,
              "Prepare has another parameter: tell Everything, Make and the shapes of part 3");

// The add-on's warnings and errors since they were last taken; its watcher thread writes some.
struct Said {
  std::shared_mutex mutex;
  std::vector<std::string> lines;
};
Said said;

int failures = 0;
void Bar(bool passed, const std::string& what) {
  failures += passed ? 0 : 1;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
}

// What an option can be: the first value is the one with everything on, each other gets a set of its own. A switch needs no line here. None: red.
template <typename Value>
std::vector<Value> Values(std::string_view option, UINT width, UINT height) {
  if constexpr (std::is_same_v<Value, bool>) {
    if (option == "ask_only") return {false};  // no texture's: a set with it is only asked about
    return {true, false};
  } else if constexpr (std::is_same_v<Value, DXGI_FORMAT>) {
    if (option == "motion_format") return {DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16_FLOAT};
    if (option == "depth_format") return {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16_FLOAT};
    if (option == "color_format") return {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT};
  } else if constexpr (std::is_same_v<Value, uint32_t>) {
    if (option == "fg_preset") return {0u};  // no texture's: Prepare takes it out before it compares a set
    if (option == "places") return {3, 2, 1};
    // All, the smoke's squares alone, none (rt_core.hpp VertexRows).
    if (option == "vertex_rows") return {bridge_api::RT_TRANSFER_HEIGHT, twattila::rt_pieces::SMOKE_CORNERS / bridge_api::RT_TRANSFER_WIDTH, 0};
  } else if constexpr (std::is_same_v<Value, std::array<UINT, 2>>) {
    if (option == "input_size") return {Value{width, height}, Value{width / 2, height / 2}};
  } else if constexpr (std::is_same_v<Value, std::array<uint32_t, 3>>) {
    if (option == "volume_cells") return {bridge_api::VolumeCells(bridge_api::RT_VOLUME_LOW, width, height), Value{}};
  }
  return {};
}

// `visit(name, member, its values)` for every option of `asked`, which it may change.
template <typename Visit>
void EachOption(bridge_api::SetAsked* asked, const Visit& visit) {
  const auto one = [&]<typename Value>(const char* name, Value* value) { visit(name, value, Values<Value>(name, asked->width, asked->height)); };
#define VISIT(name) one(#name, &asked->options.name);
  BRIDGE_OPTIONS(VISIT)
#undef VISIT
}

// FSR for its masks, DLSS's frame generation for the haze: both ask for the most.
bridge_api::SetAsked Everything(UINT width, UINT height) {
  bridge_api::SetAsked asked = {.width = width,
                                .height = height,
                                .guides = true,
                                .ray_tracing = true,
                                .fg_format = DXGI_FORMAT_R10G10B10A2_UNORM,
                                .reflections = true,
                                .upscaler = bridge_api::UPSCALER_FSR,
                                .fg_backend = bridge_api::FG_BACKEND_DLSS,
                                .rr_extra = (1u << bridge_api::RR_EXTRA_INPUTS) - 1u,
                                .hit_distance_fill = true};
  EachOption(&asked, [](const char*, auto* value, const auto& values) {
    if (!values.empty()) {
      *value = values.front();
    }
  });
  return asked;
}

struct Card {
  ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3D11Device> game;
  ComPtr<ID3D12Device> opens;  // as the helper does
  Card() {
    if (adapter == nullptr || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.GetAddressOf(), nullptr, nullptr))
        || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(opens.GetAddressOf())))) {
      std::printf("FAIL no graphics card\n");
      std::exit(2);
    }
  }
};

struct Seen {
  std::string name;
  bool named = false;                  // by the block
  std::array<uint64_t, 4> shape = {};  // the add-on's texture: format, width, height, slices
  bool operator==(const Seen&) const = default;
};

struct Set {
  bool made = false;
  std::vector<Seen> seen;
  std::vector<std::string> wrong;
};

// A handle of the helper's, as the helper opens it.
template <typename Object>
ComPtr<Object> Open(const Card& card, uint64_t handle) {
  ComPtr<Object> object;
  if (HANDLE here = nullptr; DuplicateHandle(bridge_api::bridge.process, reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), GetCurrentProcess(), &here, 0, FALSE,
                                             DUPLICATE_SAME_ACCESS)) {
    card.opens->OpenSharedHandle(here, IID_PPV_ARGS(object.GetAddressOf()));
    CloseHandle(here);
  }
  return object;
}

// Every handle of the block against what the add-on holds.
void LookAtAll(const Card& card, Set* set) {
  const auto look = [&](const std::string& name, uint64_t handle, const auto& held) {
    using Held = std::remove_cvref_t<decltype(held)>;
    Seen seen = {.name = name, .named = handle != 0};
    bool holds = false;
    bool opens = true;
    if constexpr (std::is_same_v<Held, ComPtr<ID3D11Fence>>) {
      holds = held != nullptr;
      opens = handle == 0 || Open<ID3D12Fence>(card, handle) != nullptr;
    } else {
      ID3D11Texture2D* texture = nullptr;
      if constexpr (std::is_base_of_v<bridge_api::Texture, Held>) {
        texture = held.texture.Get();
        const auto textures = bridge_api::SetTextures();
        if (std::ranges::find(textures, static_cast<const bridge_api::Texture*>(&held)) == textures.end()) {
          set->wrong.push_back(name + ": not in SetTextures: an exchange leaves its view in the game's slots");
        }
      } else {
        texture = held.Get();
      }
      holds = texture != nullptr;
      if (holds) {
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        seen.shape = {static_cast<uint64_t>(desc.Format), desc.Width, desc.Height, desc.ArraySize};
      }
      if (handle != 0) {
        const auto opened = Open<ID3D12Resource>(card, handle);
        const D3D12_RESOURCE_DESC desc = (opened ? opened->GetDesc() : D3D12_RESOURCE_DESC{});
        opens = opened != nullptr && (!holds || std::array<uint64_t, 4>{static_cast<uint64_t>(desc.Format), desc.Width, desc.Height, desc.DepthOrArraySize} == seen.shape);
      }
    }
    if (holds != seen.named) {
      set->wrong.push_back(name + (holds ? ": the add-on holds it, the block does not name it" : ": the block names it, the add-on holds none"));
    }
    if (!opens) {
      set->wrong.push_back(name + ": D3D12 does not open what the add-on holds");
    }
    set->seen.push_back(seen);
  };
  const auto field = [&]<typename Field>(const char* name, const Field& handles, const auto& held) {
    if constexpr (std::is_same_v<Field, uint64_t>) {
      look(name, handles, held);
    } else if constexpr (std::is_array_v<Field>) {
      // Where the add-on holds one more, its first is a texture of its own name (rt_places: rt_positions).
      const size_t first = std::size(held) - std::size(handles);
      for (size_t index = 0; index < std::size(handles); ++index) look(std::format("{}[{}]", name, index), handles[index], held[first + index]);
    } else {
      static_assert(std::is_same_v<Field, uint32_t>, "a field of a set that is no handle, no list of them and no number: tell it here");
    }
  };
#define VISIT(name, held) field(#name, bridge_api::bridge.shared->name, bridge_api::bridge.held);
  BRIDGE_SET(VISIT)
#undef VISIT
}

Set Make(const Card& card, const bridge_api::SetAsked& asked) {
  Set set = {.made = bridge_api::Prepare(card.game.Get(), asked.width, asked.height, asked.guides, asked.ray_tracing, asked.fg_format, asked.reflections, asked.upscaler,
                                         asked.fg_backend, asked.rr_extra, asked.hit_distance_fill, asked.options)};
  {
    const std::unique_lock lock(said.mutex);
    for (std::string& line : std::exchange(said.lines, {})) set.wrong.push_back("the log: " + line);
  }
  if (set.made) {
    LookAtAll(card, &set);
  } else {
    set.wrong.push_back("not made: " + bridge_api::bridge.status);
  }
  return set;
}

// The set is made and right; what is wrong in many sets is written once. True: nothing is wrong.
bool Right(const std::string& where, const Set& set) {
  static std::set<std::string> written;
  for (const std::string& wrong : set.wrong) {
    if (written.insert(wrong).second) {
      Bar(false, std::format("{}: {}", where, wrong));
    }
  }
  return set.wrong.empty();
}

Set MakeEverything(const Card& card, const bridge_api::SetAsked& asked, const char* what) {
  const Set set = Make(card, asked);
  const std::string where = std::format("1 everything on, {} x {}, inputs {} x {}{}", asked.width, asked.height, asked.options.input_size[0], asked.options.input_size[1], what);
  std::string missing;
  for (const Seen& seen : set.seen) {
    if (!seen.named) missing += " " + seen.name;
  }
  const bool right = Right(where, set);
  Bar(right && missing.empty(), std::format("{}: {} of {} handles (a set has room for {}){}{}", where, std::ranges::count(set.seen, true, &Seen::named), set.seen.size(),
                                            bridge_api::bridge.published_handles.size(), missing.empty() ? "" : "; missing:", missing));
  return set;
}

void Run(const Card& card, UINT width, UINT height, bool options_and_shapes) {
  auto& bridge = bridge_api::bridge;
  bridge_api::SetAsked everything = Everything(width, height);
  MakeEverything(card, everything, "");
  const ComPtr<ID3D11Texture2D> kept = bridge.output.texture;
  bridge_api::SetAsked smaller = everything;
  smaller.options.input_size = {width / 2, height / 2};
  MakeEverything(card, smaller, ", the rest kept");
  Bar(kept != nullptr && bridge.output.texture == kept, std::format("1 {} x {}: the output stays when the inputs' size alone changes", width, height));
  const Set whole = MakeEverything(card, everything, ", again");
  if (!options_and_shapes) return;

  // 2.
  std::string without;  // what the whole set can be made without
  size_t changes = 0;
  EachOption(&everything, [&](const char* name, auto* value, const auto& values) {
    if (values.empty()) {
      Bar(false, std::format("2 {}: no switch: its values are to be told in Values", name));
    }
    for (size_t index = 1; index < values.size(); ++index) {
      const auto on = std::exchange(*value, values[index]);
      const std::string where = std::format("2 {}, its value {}", name, index);
      const Set set = Make(card, everything);
      Right(where, set);
      bool changed = set.seen != whole.seen;
      if (!whole.made) {
        without += (set.made ? std::format(" {}", name) : "");
      } else if (!changed) {
        // Hidden by another option?
        EachOption(&everything, [&](const char* other_name, auto* other, const auto& other_values) {
          for (size_t other_index = 1; other_index < other_values.size() && !changed && static_cast<void*>(other) != value; ++other_index) {
            const auto other_on = std::exchange(*other, other_values[other_index]);
            const Set both = Make(card, everything);
            const auto off = std::exchange(*value, on);
            const Set other_alone = Make(card, everything);
            *value = off;
            *other = other_on;
            Right(std::format("{} with {}, its value {}", where, other_name, other_index), both);
            Right(std::format("2 {}, its value {}", other_name, other_index), other_alone);
            changed = both.made && other_alone.made && both.seen != other_alone.seen;
            if (changed) {
              std::printf("  %s hides %s\n", other_name, name);
            }
          }
        });
      }
      *value = on;
      changes += changed ? 1 : 0;
      if (whole.made && !changed) {
        Bar(false, std::format("{}: no texture of any set changes with it: nobody looked at its own", where));
      }
    }
  });
  if (whole.made) {
    Bar(changes != 0, std::format("2 {} values of the options change the set", changes));
  } else {
    Bar(false, std::format("2 the whole set is not made; it is made when one of these changes:{}", without.empty() ? " none" : without));
  }

  // 3.
  using Asked = bridge_api::SetAsked;
  size_t right = 0;
  const auto shapes = std::to_array<std::pair<const char*, void (*)(Asked*)>>({
      {"DLSS", [](Asked* asked) { asked->upscaler = bridge_api::UPSCALER_DLSS; }},
      {"XeSS", [](Asked* asked) { asked->upscaler = bridge_api::UPSCALER_XESS; }},
      {"FSR's frame generation", [](Asked* asked) { asked->fg_backend = bridge_api::FG_BACKEND_FSR; }},
      {"XeSS's frame generation", [](Asked* asked) { asked->fg_backend = bridge_api::FG_BACKEND_XESS; }},
      {"frames of an scRGB swap chain", [](Asked* asked) { asked->fg_format = DXGI_FORMAT_R16G16B16A16_FLOAT; }},
      {"frames of an SDR swap chain", [](Asked* asked) { asked->fg_format = DXGI_FORMAT_R8G8B8A8_UNORM; }},
      {"without frame generation", [](Asked* asked) { asked->fg_format = DXGI_FORMAT_UNKNOWN; }},
      {"without the guides", [](Asked* asked) { asked->guides = false; }},
      {"without the filled hit distance", [](Asked* asked) { asked->hit_distance_fill = false; }},
      {"without Ray Reconstruction's own inputs", [](Asked* asked) { asked->rr_extra = 0; }},
      {"without the reflections", [](Asked* asked) { asked->reflections = false; }},
      {"without the rays", [](Asked* asked) { asked->ray_tracing = false; }},
  });
  for (const auto& [name, change] : shapes) {
    Asked asked = everything;
    change(&asked);
    right += Right(std::format("3 {}", name), Make(card, asked)) ? 1 : 0;
  }
  Bar(right == shapes.size(), std::format("3 {} of {} other shapes", right, shapes.size()));
  const Set smallest = Make(card, {.width = width, .height = height});
  const bool fine = Right("3 the smallest set", smallest);
  std::string named;
  for (const Seen& seen : smallest.seen) {
    if (seen.named) named += " " + seen.name;
  }
  Bar(fine && named == " color depth motion output fence", "3 the smallest set:" + named);
}

// Every shared texture's making: counted, and with a `stand_in` answered by it.
using CreateTexture2DFunction = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
CreateTexture2DFunction create_texture_2d = nullptr;
HRESULT stand_in = S_OK;
uint32_t shared_asked = 0;

HRESULT STDMETHODCALLTYPE CreateTexture2DOrStandIn(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if ((desc->MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE) != 0) {
    ++shared_asked;
    if (FAILED(stand_in)) return stand_in;
  }
  return create_texture_2d(self, desc, data, texture);
}

bool Has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

// 4, with the smallest set.
void Refusals(const Card& card, UINT width, UINT height) {
  auto& bridge = bridge_api::bridge;
  renodx::utils::vtable::Slot<CreateTexture2DFunction> counted = {
      .object = card.game.Get(), .index = 5, .original = &create_texture_2d, .replacement = &CreateTexture2DOrStandIn};
  renodx::utils::vtable::Install(&counted);
  struct Asked {
    bool made = false;
    bool asked = false;  // a texture was, not only the wait looked at
    size_t lines = 0;
    std::string log;
  };
  const auto ask = [&](ID3D11Device* device, const bridge_api::PrepareOptions& options) {
    const uint32_t before = shared_asked;
    Asked asked = {.made = bridge_api::Prepare(device, width, height, false, false, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false, options)};
    asked.asked = shared_asked != before;
    const std::unique_lock lock(said.mutex);
    asked.lines = said.lines.size();
    for (const std::string& line : std::exchange(said.lines, {})) asked.log += line;
    return asked;
  };
  struct Reason {
    const char* name = nullptr;
    HRESULT answer = S_OK;  // a stand-in's; S_OK: D3D11's own to `color_format`
    DXGI_FORMAT color_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    std::string error;   // in the log
    std::string status;  // on the page and in the log, no other reason's
    bool again = true;   // asked for again by the presents
  };
  const std::array<Reason, 3> reasons = {{
      {.name = "a refused format",
       .color_format = DXGI_FORMAT_R32G32_FLOAT,
       .error = std::format("R32G32_FLOAT, {} x {} x 1: error 0x80070057", width, height),
       .status = "the graphics driver refuses",
       .again = false},
      {.name = "no video memory",
       .answer = E_OUTOFMEMORY,
       .error = std::format("R16G16_FLOAT, {} x {} x 1: error 0x8007000E", width, height),
       .status = std::format("not enough video memory at {} x {}: pick a lower Upscaling Mode", width, height)},
      {.name = "another error",
       .answer = E_FAIL,
       .error = std::format("R16G16_FLOAT, {} x {} x 1: error 0x80004005", width, height),
       .status = "could not be made. It is tried again by itself"},
  }};
  for (const Reason& reason : reasons) {
    bridge_api::Release(true);
    stand_in = reason.answer;
    bridge_api::PrepareOptions options = {.input_size = {width, height}, .color_format = reason.color_format};
    const Asked first = ask(card.game.Get(), options);
    const std::string status = bridge_api::StatusText();
    const bool alone = std::ranges::none_of(reasons, [&](const Reason& other) { return &other != &reason && Has(first.log, other.status); });
    Bar(!first.made && first.asked && first.lines == 1 && Has(first.log, reason.error) && Has(first.log, reason.status) && alone,
        std::format("4 {}: the log: {}", reason.name, first.log));
    Bar(bridge_api::SaysWhyOff() && Has(status, reason.status) && !Has(status, "error 0x"), std::format("4 {}: the page: {}", reason.name, status));

    bridge.presents += 59;
    const Asked waits = ask(card.game.Get(), options);
    ++bridge.presents;
    const Asked after = ask(card.game.Get(), options);
    if (reason.again) {
      Bar(!waits.asked && after.asked && !after.made && after.lines == 0, std::format("4 {}: asked for again after 60 presents, not before, told once", reason.name));
    } else {
      bridge.presents += 10000;
      Bar(!waits.asked && !after.asked && !ask(card.game.Get(), options).asked, std::format("4 {}: not asked for again in 10,000 presents", reason.name));
    }

    // The helper's long warm-up ends meanwhile.
    const uint32_t ready = std::exchange(bridge.shared->ready, 1u);
    bridge.warming_said_ms = 1;
    bridge_api::WarmAhead(card.game.Get(), bridge_api::WARM_DLSS, bridge_api::UPSCALER_DLSS, width, height);
    bridge.shared->ready = ready;
    Bar(bridge.warming_said_ms == 0 && Has(bridge.status, reason.status), std::format("4 {}: the reason stays when the helper gets ready", reason.name));

    options.depth_format = DXGI_FORMAT_R16_FLOAT;
    const Asked option = ask(card.game.Get(), options);
    Bar(option.asked && !option.made && option.lines == 1, std::format("4 {}: another option asks at once", reason.name));
    if (!reason.again) {
      ComPtr<ID3D11Device> device;
      D3D11CreateDevice(card.adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, nullptr);
      const Asked other = ask(device.Get(), options);
      Bar(!other.made && other.lines == 1 && !ask(device.Get(), options).asked, std::format("4 {}: another device asks at once, and once", reason.name));
    }
    stand_in = S_OK;
    options = {.input_size = {width, height}};
    const Asked right = ask(card.game.Get(), options);
    Bar(right.made && right.lines == 0 && bridge_api::StatusText() == bridge.shared->status && bridge.status == bridge.shared->status,
        std::format("4 {}: then a set that can be made: the helper's status again", reason.name));
  }
  renodx::utils::vtable::Uninstall(&counted);
}

}  // namespace

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  if (level <= 2) {
    const std::unique_lock lock(said.mutex);
    said.lines.emplace_back(message);
  }
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
}

int main(int argc, char** argv) {
  const bool whole = argc == 1;
  if (!whole && std::strcmp(argv[1], "small") != 0) {
    // The helper: ended by the session's end or with the game.
    const auto game_process = static_cast<DWORD>(std::strtoul(argv[1], nullptr, 10));
    const std::wstring name = std::format(L"Local\\RenoDX_TW_DLAA_{}", game_process);
    const std::array<HANDLE, 2> request_or_end = {OpenEventW(SYNCHRONIZE, FALSE, (name + L"_request").c_str()), OpenProcess(SYNCHRONIZE, FALSE, game_process)};
    const HANDLE done = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L"_done").c_str());
    const HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
    if (request_or_end[0] == nullptr || request_or_end[1] == nullptr || done == nullptr || mapping == nullptr) return 1;
    auto* const shared = static_cast<bridge_api::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(bridge_api::Shared)));
    if (shared == nullptr) return 1;
    std::strcpy(shared->status, "here");  // all its handles are open
    while (WaitForMultipleObjects(2, request_or_end.data(), FALSE, INFINITE) == WAIT_OBJECT_0) {
      shared->evaluated = 0;
      shared->done_value = shared->value;
      SetEvent(done);
    }
    return 0;
  }
  // The add-on's own test switches change what a set has.
  SetEnvironmentVariableW(L"RENODX_TW_RECORD", nullptr);
  SetEnvironmentVariableW(L"RENODX_TW_DI_NO_SURFACE", nullptr);
  const Card card;
  const auto& bridge = bridge_api::bridge;
  constexpr UINT WIDTH = 640;
  constexpr UINT HEIGHT = 360;
  const bool made = Make(card, {.width = WIDTH, .height = HEIGHT}).made;
  for (int polls = 0; made && polls < 1000 && bridge.shared->status[0] == '\0'; ++polls) Sleep(10);
  Bar(made && bridge.shared->status[0] != '\0', "0 the helper's session");
  if (!made) return 1;
  // The helper's handles without a set: the session's own.
  bridge_api::Release(true);
  DWORD handles_before = 0;
  GetProcessHandleCount(bridge.process, &handles_before);
  if (whole) {
    Run(card, 3840, 2160, false);
    ComPtr<IDXGIAdapter3> adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO video = {};
    if (SUCCEEDED(card.adapter.As(&adapter)) && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video))) {
      std::printf("  %llu MB of video memory at 4K\n", video.CurrentUsage >> 20);
    }
  }
  Run(card, WIDTH, HEIGHT, true);
  Refusals(card, WIDTH, HEIGHT);
  bridge_api::Release(true);
  Set left;
  LookAtAll(card, &left);
  DWORD handles_after = 0;
  GetProcessHandleCount(bridge.process, &handles_after);
  Right("3 let go", left);
  Bar(left.wrong.empty() && std::ranges::none_of(left.seen, &Seen::named) && std::ranges::all_of(left.seen, [](const Seen& seen) { return seen.shape == Seen{}.shape; })
          && handles_after == handles_before,
      std::format("3 let go: nothing left, {} handles in the helper as before ({})", handles_after, handles_before));
  bridge_api::Shutdown();
  std::printf("tw_bridge_textures: %d failures: %s\n", failures, (failures == 0) ? "PASS" : "FAIL");
  return (failures == 0) ? 0 : 1;
}
