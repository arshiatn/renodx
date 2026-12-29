/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The place table (R-802 step W) on the graphics card: its maker (rt_light_table.hpp, rt_light_table.cs_5_0.hlsl) against the
// processor's (table_reference.hpp), and Attila's 40 light shaders with its rule (rt_local_lights.hlsli, RT_LIGHT_LIST).
// tests.exe compile <twattila folder> <the same folder before the rule> <cache folder>
// tests.exe table <cache folder> [<a renodx_light_records file>]
// tests.exe card <cache folder>
// tests.exe helper <repository> <dxc's folder> <work folder> [<a repository before step W>]    who writes the marker: the
//   helper's rt_lights (LIGHTS_DI) on the card, each fault in a copy of its folder
#include <d3d11.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <rt_light_table.hpp>

#include "../tw_device.hpp"
#include "../tw_ryse_torch_shadows/helper_rays.hpp"
#include "./table_reference.hpp"

namespace {

using Microsoft::WRL::ComPtr;
using table_reference::Light;
namespace dlaa_bridge = twattila::dlaa_bridge;

int failures = 0;
bool Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s  %s\n", passed ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
  return passed;
}

bool Matches(const Light& listed, const Light& light) {
  const float x = listed[0] - light[0];
  const float y = listed[1] - light[1];
  const float z = listed[2] - light[2];
  return (x * x) + (y * y) + (z * z) < 0.0625f;
}

// What the shaders do with the words.
bool Listed(const std::vector<uint32_t>& words, const Light& light) {
  const auto cell = [](float metres) { return static_cast<uint32_t>(static_cast<int32_t>(std::floor(metres))); };
  const uint32_t bucket = words[4 + RtLightTableBucket(cell(light[0]), cell(light[1]), cell(light[2]))];
  for (uint32_t entry = 0; entry < (bucket >> 18); ++entry) {
    const uint32_t torch = words[4 + 65536 + (bucket & 262143u) + entry];
    Light listed;
    std::memcpy(listed.data(), &words[(words[0] / 4) + (torch * 4)], sizeof(listed));
    if (Matches(listed, light)) return true;
  }
  return false;
}

// Torches of a night: a third on a cell's border on one, two or three axes, 1 cm to either side; most of them pairs.
std::vector<Light> Town(size_t count, float middle = 0.f) {
  std::mt19937 random(11);
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  std::vector<Light> lights;
  while (lights.size() < count) {
    Light light = {middle + (unit(random) * 600.f), unit(random) * 30.f, middle + (unit(random) * 600.f), 4.1f};
    const uint32_t borders = (lights.size() % 3 == 0) ? random() % 8 : 0;
    for (uint32_t axis = 0; axis < 3; ++axis) {
      if (((borders >> axis) & 1) != 0) light[axis] = std::round(light[axis]) + ((random() & 1) != 0 ? 0.01f : -0.01f);
    }
    lights.push_back(light);
    if (lights.size() < count && random() % 4 != 0) {
      light[3] = 10.8f;
      lights.push_back(light);
    }
  }
  return lights;
}

std::vector<dlaa_bridge::RtLight> AsSent(const std::vector<Light>& lights) {
  std::vector<dlaa_bridge::RtLight> sent;
  for (const Light& light : lights) sent.push_back({.place = {light[0], light[1], light[2]}, .reach = light[3], .colour = {3.f, 2.f, 1.f}, .kind = 1});
  return sent;
}

std::vector<uint8_t> Read(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// The table's maker with one fault each, as table_<name>.cso; the wiring's faults are in run.ps1 (`table_fault`).
struct TableFault {
  const char* name;
  std::string_view text;  // there exactly once
  std::string_view edit;
};
constexpr std::array TABLE_FAULTS = std::to_array<TableFault>({
    {"no_block_start", "work.Load(id.x * 4u) + work.Load(block_word);", "work.Load(id.x * 4u);"},
    {"place_off_by_one", "const int slot = int(before) - 1;", "const int slot = int(before);"},
    {"unsigned_slot", "if (slot >= first) {", "if (uint(slot) >= uint(first)) {"},
    {"one_cell_only", "corner < 8u;", "corner < 1u;"},
    {"cells_cut_toward_zero",
     "int3(floor(asfloat(torch.xyz) - RT_LIGHT_MATCH_DISTANCE));\n      const int3 high = int3(floor(asfloat(torch.xyz) + RT_LIGHT_MATCH_DISTANCE));",
     "int3(asfloat(torch.xyz) - RT_LIGHT_MATCH_DISTANCE);\n      const int3 high = int3(asfloat(torch.xyz) + RT_LIGHT_MATCH_DISTANCE);"},
    {"not_a_number", "if (all((torch & 0x7FFFFFFFu) < asuint(1.e5f))) {", "{"},
});

// How many of the table's 65,536 buckets don't hold what the processor's hold: as many entries, the same torches by the bits of their place
// and reach. A full bucket (RT_LIGHT_TABLE_COUNT_MAX): which torches it holds is open, each stands there and none too often.
size_t WrongBuckets(const std::vector<uint32_t>& words, const std::vector<Light>& lights) {
  const std::vector<uint32_t> right = table_reference::Words(lights);
  size_t wrong = 0;
  for (uint32_t bucket = 0; bucket < RT_LIGHT_TABLE_BUCKETS; ++bucket) {
    const uint32_t word = words[(RT_LIGHT_TABLE_HEADER_BYTES / 4) + bucket];
    const uint32_t right_word = right[(RT_LIGHT_TABLE_HEADER_BYTES / 4) + bucket];
    const uint32_t count = word >> RT_LIGHT_TABLE_COUNT_SHIFT;
    if (count != right_word >> RT_LIGHT_TABLE_COUNT_SHIFT || (count == 0 && word != 0)) {
      ++wrong;
      continue;
    }
    std::vector<uint32_t> torches(count);
    for (uint32_t entry = 0; entry < count; ++entry) torches[entry] = words[(RT_LIGHT_TABLE_ENTRIES_BYTE / 4) + (word & RT_LIGHT_TABLE_FIRST_MASK) + entry];
    if (std::ranges::any_of(torches, [&](uint32_t torch) { return torch >= lights.size(); })) {
      ++wrong;
      continue;
    }
    if (count == RT_LIGHT_TABLE_COUNT_MAX) {
      std::ranges::sort(torches);
      for (size_t first = 0; first < torches.size();) {
        const auto same = static_cast<size_t>(std::ranges::upper_bound(torches, torches[first]) - torches.begin()) - first;
        size_t touches = 0;
        table_reference::ForBuckets(lights[torches[first]], [&](uint32_t touched) { touches += (touched == bucket) ? 1 : 0; });
        if (same > touches) {
          ++wrong;
          break;
        }
        first += same;
      }
      continue;
    }
    const auto places = [](const std::vector<uint32_t>& table, uint32_t first_light, const auto& numbers) {
      std::vector<std::array<uint32_t, 4>> found;
      for (const uint32_t number : numbers) {
        std::array<uint32_t, 4> place;
        std::memcpy(place.data(), &table[first_light + (size_t{number} * 4)], sizeof(place));
        found.push_back(place);
      }
      std::ranges::sort(found);
      return found;
    };
    const std::span right_torches(right.data() + (RT_LIGHT_TABLE_ENTRIES_BYTE / 4) + (right_word & RT_LIGHT_TABLE_FIRST_MASK), count);
    wrong += (places(words, RT_LIGHT_TABLE_TORCHES_BYTE / 4, torches) != places(right, right[0] / 4, right_torches)) ? 1 : 0;
  }
  return wrong;
}

// CardTable against the processor's table, list after list through one of them, the debug layer on.
void OnTable(const std::filesystem::path& cache, const std::string& log) {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11InfoQueue> messages;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))
      || FAILED(device.As(&messages))) {
    Report(false, "no device with the debug layer");
    return;
  }
  const D3D11_BUFFER_DESC read_desc = {.ByteWidth = RT_LIGHT_TABLE_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> read;
  device->CreateBuffer(&read_desc, nullptr, &read);
  const auto filled = [&](twattila::light_table::CardTable* table, const std::vector<Light>& lights) {
    std::vector<uint32_t> words(RT_LIGHT_TABLE_BYTES / 4);
    table->Fill(context.Get(), AsSent(lights));
    context->CopyResource(read.Get(), table->table.Get());
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      Report(false, std::format("the card gave no table back ({:08X})", static_cast<uint32_t>(device->GetDeviceRemovedReason())));
      std::exit(1);
    }
    std::memcpy(words.data(), mapped.pData, RT_LIGHT_TABLE_BYTES);
    context->Unmap(read.Get(), 0);
    return words;
  };
  // NVIDIA's cell number, by a port of its own.
  const auto bucket_of = [](int x, int y, int z) { return RtLightTableBucket(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)); };
  Report(bucket_of(0, 0, 0) == 46457 && bucket_of(1, 2, 3) == 59262 && bucket_of(-1, -1, -1) == 41477 && bucket_of(17, 3, -5) == 57210 && bucket_of(203, 3, -152) == 29145,
         "the cells' buckets are NVIDIA's");
  const std::vector<Light> town = Town(9576);
  std::vector<Light> heap(32768, {17.f, 3.f, -5.f, 4.f});  // on a corner of 8 cells
  heap[0] = {-40.5f, 3.5f, 2.5f, 4.f};
  std::vector<Light> odd = town;
  odd[3] = {NAN, 0.f, 0.f, 4.f};
  odd[40] = {5.f, -INFINITY, 0.f, 4.f};
  odd[500] = {5.f, 0.f, 2.e5f, 4.f};
  odd.push_back({5.f, 0.f, 0.f, NAN});
  const std::vector<Light> five(town.begin(), town.begin() + 5);
  std::vector<std::pair<std::string, std::vector<Light>>> lists = {
      {"a town of 9,576", town}, {"5 torches after it", five}, {"the town again", town}, {"32,767 torches on one corner of 8 cells", heap},
      {"one torch", {town[0]}}, {"32,768 torches", Town(32768)}, {"three without a place and one without a reach", odd}, {"places below 0", Town(9576, -700.f)}};
  twattila::light_table::CardTable table;
  const std::vector<uint8_t> code = Read(cache / "table.cso");
  if (!Report(table.Make(device.Get(), code) && table.Make(device.Get(), code), "the table's buffers and shader")) return;
  size_t debug_messages = 0;
  const auto take_messages = [&](const std::string& where) {
    const UINT64 count = messages->GetNumStoredMessages();
    for (UINT64 index = 0; index < count; ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> storage(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      messages->GetMessage(index, message, &bytes);
      if (message->Severity == D3D11_MESSAGE_SEVERITY_INFO || message->Severity == D3D11_MESSAGE_SEVERITY_MESSAGE) continue;
      if (++debug_messages <= 5) std::printf("      debug layer at %s: %s\n", where.c_str(), message->pDescription);
    }
    messages->ClearStoredMessages();
  };
  // The head, and the torches as they were sent.
  const auto framed = [](const std::vector<uint32_t>& words, const std::vector<Light>& lights) {
    return words[0] == RT_LIGHT_TABLE_TORCHES_BYTE && words[1] == lights.size() && words[2] == 0 && words[3] == 0
           && std::memcmp(&words[RT_LIGHT_TABLE_TORCHES_BYTE / 4], lights.data(), lights.size() * sizeof(Light)) == 0;
  };
  for (const auto& [name, lights] : lists) {
    const std::vector<uint32_t> words = filled(&table, lights);
    const size_t wrong = WrongBuckets(words, lights);
    Report(wrong == 0 && framed(words, lights), std::format("{}: {} of 65,536 buckets wrong{}", name, wrong, framed(words, lights) ? "" : ", its head or its torches too"));
    take_messages(name);
  }

  // What the light shaders do with it, against every torch.
  std::mt19937 random(12);
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  const std::vector<uint32_t> words = filled(&table, town);
  size_t wrong = 0;
  size_t found = 0;
  constexpr size_t LOOKUPS = 200000;
  std::vector<Light> by_x = town;  // to compare with all of them in reasonable time
  std::ranges::sort(by_x);
  for (size_t lookup = 0; lookup < LOOKUPS; ++lookup) {
    Light light = town[random() % town.size()];
    for (size_t axis = 0; axis < 3; ++axis) light[axis] += unit(random) * 0.25f;
    light[3] *= 1.f + (unit(random) * 0.45f);
    bool in_list = false;
    for (auto at = std::ranges::lower_bound(by_x, light[0] - 0.3f, {}, [](const Light& other) { return other[0]; }); at != by_x.end() && (*at)[0] < light[0] + 0.3f; ++at) {
      in_list = in_list || Matches(*at, light);
    }
    wrong += (in_list != Listed(words, light)) ? 1 : 0;
    found += in_list ? 1 : 0;
  }
  Report(wrong == 0 && found > LOOKUPS / 4 && found < LOOKUPS * 3 / 4,
         std::format("{} lookups up to 0.43 m and 45 % of the reach off a torch, against every torch: {} wrong ({} in the list)", LOOKUPS, wrong, found));

  if (!log.empty()) {
    const std::vector<uint8_t> bytes = Read(log);
    size_t at = 24;
    size_t frames = 0;
    size_t wrong_frames = 0;
    size_t torches = 0;
    while (at + 32 <= bytes.size()) {
      std::array<uint32_t, 8> frame;
      std::memcpy(frame.data(), bytes.data() + at, sizeof(frame));
      at += sizeof(frame);
      std::vector<Light> drawn;
      for (uint32_t copy = 0; copy < frame[6]; ++copy) {
        std::array<uint32_t, 4> header;
        std::memcpy(header.data(), bytes.data() + at, sizeof(header));
        at += sizeof(header);
        const size_t first = drawn.size();
        drawn.resize(first + header[0]);
        std::memcpy(drawn.data() + first, bytes.data() + at, header[0] * sizeof(Light));
        at += header[0] * sizeof(Light);
      }
      drawn.resize(std::min<size_t>(drawn.size(), RT_LIGHT_TABLE_TORCHES));
      const std::vector<uint32_t> night = filled(&table, drawn);
      wrong_frames += (WrongBuckets(night, drawn) != 0 || !framed(night, drawn)) ? 1 : 0;
      torches = std::max(torches, drawn.size());
      ++frames;
    }
    take_messages("the log's readbacks");
    Report(frames > 0 && torches > 0 && wrong_frames == 0, std::format("the log's {} readbacks of up to {} torches: {} wrong", frames, torches, wrong_frames));
  }
  Report(debug_messages == 0, std::format("the debug layer: {} messages", debug_messages));

  // Each fault through a table of its own.
  const auto caught = [&](const std::string& name, const std::vector<uint8_t>& fault_code) {
    twattila::light_table::CardTable faulty;
    if (!faulty.Make(device.Get(), fault_code)) return Report(false, "fault " + name + ": no shader");
    std::string first;
    size_t wrong_lists = 0;
    for (const auto& [list, lights] : lists) {
      const size_t wrong_buckets = WrongBuckets(filled(&faulty, lights), lights);
      if (wrong_buckets != 0 && wrong_lists++ == 0) first = std::format("{}, {} buckets", list, wrong_buckets);
    }
    return Report(wrong_lists != 0, std::format("fault {}: {}", name, wrong_lists == 0 ? "NOT CAUGHT" : std::format("{} of {} lists, first: {}", wrong_lists, lists.size(), first)));
  };
  for (const TableFault& fault : TABLE_FAULTS) caught(fault.name, Read(cache / std::format("table_{}.cso", fault.name)));
  for (const auto& [number, name] : {std::pair{1, "last_frames_count"}, {2, "not_cleared"}}) {
    twattila::light_table::table_fault = number;
    caught(name, code);
    twattila::light_table::table_fault = 0;
  }
}

// The shader builds: one a shader and rule ("new", "old", or a fault of the rule), as pointlight<nn>_<rule>.cso.
struct Fault {
  const char* name;
  const char* text;  // there exactly once
  const char* edit;
};
constexpr std::array FAULTS = std::to_array<Fault>({
    {"marker_not_looked_at", " && t_rt_light_mask.Load(int3(0, tile_row, 0)) == RT_LIGHT_LIST_MARKER) {", ") {"},
    {"asked_not_looked_at", "(rt_light_count.w & RT_LIGHT_WORDS_ALL) != 0u && tile_row", "tile_row"},
    {"equal_left_in", "const uint words = rt_light_count.w & (RT_LIGHT_WORDS_RATIO | RT_LIGHT_WORDS_DI);", "const uint words = rt_light_count.w;"},
    {"half_the_distance", "dot(offset, offset) < RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE) {\n        visibility", "dot(offset, offset) < 0.25f * RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE) {\n        visibility"},
    {"always_found", "    return false;\n  }\n  const uint words", "    visibility = 0.f;\n    return true;\n  }\n  const uint words"},
    {"never_found", "        visibility = 0.f;\n        return true;", "        return true;"},
    {"first_entry_only", "entry < (bucket >> RT_LIGHT_TABLE_COUNT_SHIFT); ++entry", "entry < min(bucket >> RT_LIGHT_TABLE_COUNT_SHIFT, 1u); ++entry"},
    {"cut_toward_zero", "int3(floor(light.xyz))", "int3(light.xyz)"},
    {"word_not_looked_at", "    if (t_rt_light_mask.Load(int3(render_pixel, 0)) != 0u) return false;\n", ""},
});
// The faults are built into two: an SM 4.0 one and an SM 5.0 one with the game's shadow map.
bool TakesFaults(int number) { return number == 0 || number == 38; }

struct Shader {
  int number;
  std::filesystem::path path;
};
std::vector<Shader> LightShaders(const std::filesystem::path& folder) {
  std::vector<Shader> shaders;
  for (const auto& entry : std::filesystem::directory_iterator(folder / "shaders")) {
    const std::string name = entry.path().filename().string();
    if (!name.starts_with("pointlight")) continue;
    std::ifstream file(entry.path());
    std::string head;
    std::string line;
    for (int count = 0; count < 5 && std::getline(file, line); ++count) head += line;
    if (head.find(" highdef") != std::string::npos || head.find(" lowdef") != std::string::npos) shaders.push_back({std::stoi(name.substr(10, 2)), entry.path()});
  }
  std::ranges::sort(shaders, {}, &Shader::number);
  return shaders;
}

struct Includes : ID3DInclude {
  std::filesystem::path folder;
  const Fault* fault = nullptr;
  std::vector<std::string> texts;
  bool edited = false;
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* size) override {
    const std::filesystem::path path = folder / std::filesystem::path(name).filename();
    std::ifstream file(path, std::ios::binary);
    if (!file) return E_FAIL;
    std::string text((std::istreambuf_iterator<char>(file)), {});
    std::erase(text, '\r');
    if (fault != nullptr && path.filename() == "rt_local_lights.hlsli") {
      const size_t place = text.find(fault->text);
      if (place == std::string::npos || text.find(fault->text, place + 1) != std::string::npos) return E_FAIL;
      text.replace(place, std::strlen(fault->text), fault->edit);
      edited = true;
    }
    auto* copy = new char[text.size()];
    std::memcpy(copy, text.data(), text.size());
    *data = copy;
    *size = static_cast<UINT>(text.size());
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID data) override {
    delete[] static_cast<const char*>(data);
    return S_OK;
  }
};

int Compile(const std::filesystem::path& now, const std::filesystem::path& before, const std::filesystem::path& cache) {
  std::filesystem::create_directories(cache);
  const auto build = [&](const std::filesystem::path& folder, const Shader& shader, const std::string& rule, const Fault* fault) {
    std::ifstream file(shader.path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    const std::string name = shader.path.filename().string();
    const std::string target = name.substr(name.find(".ps_") + 1, 6);
    const std::string major = target.substr(3, 1);
    const std::string minor = target.substr(5, 1);
    const std::array<D3D_SHADER_MACRO, 4> macros = {{{"__SHADER_TARGET_MAJOR", major.c_str()}, {"__SHADER_TARGET_MINOR", minor.c_str()}, {(rule == "old") ? "UNUSED" : "RT_LIGHT_LIST", "1"}, {}}};
    Includes includes;
    includes.folder = folder;
    includes.fault = fault;
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(text.data(), text.size(), name.c_str(), macros.data(), &includes, "main", target.c_str(), D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))
        || (fault != nullptr && !includes.edited)) {
      Report(false, std::format("{} {}: {}", name, rule, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "the fault's text is not there once"));
      return;
    }
    std::ofstream(cache / std::format("pointlight{:02}_{}.cso", shader.number, rule), std::ios::binary).write(static_cast<const char*>(code->GetBufferPointer()), static_cast<std::streamsize>(code->GetBufferSize()));
  };
  const auto build_table = [&](const std::string& name, const TableFault* fault) {
    const std::vector<uint8_t> file = Read(now / "rt_light_table.cs_5_0.hlsl");
    std::string text(file.begin(), file.end());
    std::erase(text, '\r');
    if (fault != nullptr) {
      const size_t place = text.find(fault->text);
      if (place == std::string::npos || text.find(fault->text, place + 1) != std::string::npos) {
        Report(false, std::format("fault {}: its text is not there exactly once", fault->name));
        return;
      }
      text.replace(place, fault->text.size(), fault->edit);
    }
    Includes includes;
    includes.folder = now;
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(text.data(), text.size(), name.c_str(), nullptr, &includes, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
      Report(false, std::format("{}: {}", name, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no shader"));
      return;
    }
    std::ofstream(cache / (name + ".cso"), std::ios::binary).write(static_cast<const char*>(code->GetBufferPointer()), static_cast<std::streamsize>(code->GetBufferSize()));
  };
  build_table("table", nullptr);
  for (const TableFault& fault : TABLE_FAULTS) build_table(std::format("table_{}", fault.name), &fault);
  const std::vector<Shader> shaders = LightShaders(now);
  const std::vector<Shader> old_shaders = LightShaders(before);
  Report(shaders.size() == 40 && old_shaders.size() == 40, std::format("light shaders: {} now, {} before", shaders.size(), old_shaders.size()));
  for (const Shader& shader : shaders) build(now, shader, "new", nullptr);
  for (const Shader& shader : old_shaders) build(before, shader, "old", nullptr);
  for (const Fault& fault : FAULTS) {
    for (const Shader& shader : shaders) {
      if (TakesFaults(shader.number)) build(now, shader, fault.name, &fault);
    }
  }
  return failures;
}

constexpr uint32_t SIZE = 32;
constexpr uint32_t TILE_ROW = SIZE;
constexpr std::array<uint32_t, 5> WORDS = {0u, 1u, 0xFFFFFFFFu, 0x3F000000u, 0x80000001u};
uint32_t WordOf(uint32_t x, uint32_t y) { return WORDS[(x + (y * 2)) % WORDS.size()]; }

// t42's content. `tiles`: every tile's list, torch numbers; empty with `marker`: 0xFE everywhere, the helper's answer.
struct MaskPlan {
  bool marker = false;
  std::vector<uint8_t> tiles = {};
  uint32_t row = TILE_ROW;
};
struct Case {
  std::string name;
  Light light;                  // the game's draw
  std::vector<Light> listed;    // b9's (at most 128) and, where the marker is, the table's
  uint32_t words = 0;           // b9's w
  MaskPlan mask;
  bool compare_old = false;     // against the shader before the rule, with b9's w & 3; else against `share_at_0`
  float share_at_0 = 1.f;       // of the draw with nothing bound, where the pixel's word is 0 (elsewhere 1)
  bool no_table = false;
};

class Card {
 public:
  explicit Card(const std::filesystem::path& cache) {
    if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_))) {
      std::printf("FAIL  no device\n");
      std::exit(1);
    }
    if (!table_.Make(device_.Get(), Read(cache / "table.cso"))) {
      std::printf("FAIL  no table\n");
      std::exit(1);
    }
    static constexpr char VERTEX[] = R"(
      cbuffer lights : register(b0) { float4 g_light; };
      void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 texcoord : TEXCOORD0, out float4 colour : POSITION1, out float4 light : POSITION2) {
        position = float4(float2((id << 1) & 2, id & 2) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);
        texcoord = 0.f; colour = float4(3.f, 2.f, 1.f, 1.f); light = g_light; })";
    ComPtr<ID3DBlob> code;
    D3DCompile(VERTEX, sizeof(VERTEX) - 1, "vertex", nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr);
    device_->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_);
    const auto one = [&](std::array<float, 4> value) { return Texture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, value.data(), 16); };
    channels_ = {one({0.5f, 0.5f, 1.f, 0.4f}), one({0.6f, 0.5f, 0.4f, 0.5f}), one({0.5f, 0.5f, 0.5f, 0.5f}), one({0.5f, 0.f, 0.f, 0.f})};
    white_ = one({1.f, 1.f, 1.f, 1.f});
    const D3D11_TEXTURE2D_DESC cube = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    for (size_t kind = 0; kind < shadow_maps_.size(); ++kind) {
      const std::vector<float> depth(16, static_cast<float>(kind));
      std::array<D3D11_SUBRESOURCE_DATA, 6> faces;
      faces.fill({.pSysMem = depth.data(), .SysMemPitch = 16});
      ComPtr<ID3D11Texture2D> texture;
      device_->CreateTexture2D(&cube, faces.data(), &texture);
      device_->CreateShaderResourceView(texture.Get(), nullptr, &shadow_maps_[kind]);
    }
    D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    device_->CreateSamplerState(&sampler, &samplers_[0]);
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    device_->CreateSamplerState(&sampler, &samplers_[1]);
    D3D11_TEXTURE2D_DESC target = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
    device_->CreateTexture2D(&target, nullptr, &target_);
    device_->CreateRenderTargetView(target_.Get(), nullptr, &target_view_);
    target.Usage = D3D11_USAGE_STAGING;
    target.BindFlags = 0;
    target.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device_->CreateTexture2D(&target, nullptr, &staging_);
    const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
    device_->CreateRasterizerState(&rasterizer, &rasterizer_);
  }

  struct Pixel {
    ComPtr<ID3D11PixelShader> shader;
    ComPtr<ID3D11ShaderReflection> reflection;
    int shadow_map = 1;
  };
  Pixel Load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), {});
    Pixel pixel;
    if (code.empty() || FAILED(device_->CreatePixelShader(code.data(), code.size(), nullptr, &pixel.shader)) || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&pixel.reflection)))) {
      Report(false, "no shader " + path.string());
      std::exit(1);
    }
    return pixel;
  }

  // The draw's picture; `plan` null: the game's own light, nothing of ours bound.
  std::vector<std::array<uint32_t, 4>> Draw(const Pixel& pixel, const Light& light, const Case* plan, uint32_t words) {
    context_->ClearState();
    std::array<std::array<float, 4>, 36> camera = {};
    camera[0] = {light[0] + 0.5f, light[1] + 0.2f, light[2] + 4.f, 0.f};
    // A wall 1 m behind the light, 2 m wide in the picture, facing it.
    camera[21] = {1.f, 0.f, 0.f, light[0]};
    camera[22] = {0.f, 1.f, 0.f, light[1]};
    camera[23] = {0.f, 0.f, 0.f, light[2] - 1.f};
    camera[24] = {0.f, 0.f, 0.f, 1.f};
    camera[27] = {SIZE, SIZE, 1.f / SIZE, 1.f / SIZE};
    camera[29] = camera[27];
    camera[30] = camera[27];
    std::array<std::array<float, 4>, 12> lighting = {};
    lighting[11] = {1.f, 0.f, 0.f, 0.f};
    const std::array<float, 4> viewport_share = {0.f, 0.f, 1.f, 1.f};
    const std::array<std::array<float, 4>, 3> shadow = {{{4.f, 4.f, 0.25f, 0.25f}, {0.f, 0.f, 0.5f, 0.f}, {0.05f, 1.f, 0.f, 0.f}}};
    std::vector<ComPtr<ID3D11Buffer>> constants = {Constants(camera), Constants(lighting), Constants(viewport_share), Constants(shadow)};
    for (UINT slot = 0; slot < constants.size(); ++slot) context_->PSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
    const ComPtr<ID3D11Buffer> vertex_light = Constants(light);
    context_->VSSetConstantBuffers(0, 1, vertex_light.GetAddressOf());

    D3D11_SHADER_DESC description;
    pixel.reflection->GetDesc(&description);
    for (UINT index = 0; index < description.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind;
      pixel.reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        context_->PSSetSamplers(bind.BindPoint, 1, samplers_[(bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0 ? 1 : 0].GetAddressOf());
      } else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint < channels_.size()) {
        context_->PSSetShaderResources(bind.BindPoint, 1, channels_[bind.BindPoint].GetAddressOf());
      } else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint < 8) {
        context_->PSSetShaderResources(bind.BindPoint, 1, (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY ? shadow_maps_[pixel.shadow_map] : white_).GetAddressOf());
      }
    }
    ComPtr<ID3D11ShaderResourceView> mask;
    ComPtr<ID3D11Buffer> list;
    if (plan != nullptr) {
      std::array<std::array<float, 4>, 257> b9 = {};
      for (size_t index = 0; index < std::min<size_t>(plan->listed.size(), 128); ++index) b9[index] = plan->listed[index];
      b9[128] = {std::bit_cast<float>(static_cast<uint32_t>(std::min<size_t>(plan->listed.size(), 128))), 0.f, std::bit_cast<float>(plan->mask.row), std::bit_cast<float>(words)};
      list = Constants(b9);
      context_->PSSetConstantBuffers(9, 1, list.GetAddressOf());
      std::vector<uint32_t> texels(size_t{SIZE} * (SIZE + (SIZE / 4)), 0xFFFFFFFFu);
      for (uint32_t y = 0; y < SIZE; ++y) {
        for (uint32_t x = 0; x < SIZE; ++x) texels[(y * SIZE) + x] = WordOf(x, y);
      }
      for (uint32_t tile = 0; tile < (SIZE / 8) * (SIZE / 8); ++tile) {
        for (uint32_t word = 0; word < 8; ++word) {
          uint32_t value = 0xFFFFFFFFu;
          for (uint32_t slot = 0; slot < 4; ++slot) {
            if (const size_t place = (word * 4) + slot; place < plan->mask.tiles.size()) value = (value & ~(0xFFu << (slot * 8))) | (uint32_t{plan->mask.tiles[place]} << (slot * 8));
          }
          const uint32_t x = ((tile % (SIZE / 8)) * 4) + (word & 3);
          const uint32_t y = SIZE + ((tile / (SIZE / 8)) * 2) + (word >> 2);
          texels[(y * SIZE) + x] = value;
        }
      }
      if (plan->mask.marker) texels[size_t{SIZE} * TILE_ROW] = 0xFEFEFEFEu;
      mask = Texture(SIZE, SIZE + (SIZE / 4), DXGI_FORMAT_R32_UINT, texels.data(), SIZE * 4);
      context_->PSSetShaderResources(42, 1, mask.GetAddressOf());
      if (!plan->no_table) {
        table_.Fill(context_.Get(), AsSent(plan->listed));
        context_->PSSetShaderResources(60, 1, table_.table_view.GetAddressOf());
      }
    }
    const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
    context_->RSSetViewports(1, &viewport);
    context_->RSSetState(rasterizer_.Get());
    const std::array<float, 4> clear = {-1.f, -1.f, -1.f, -1.f};
    context_->ClearRenderTargetView(target_view_.Get(), clear.data());
    context_->OMSetRenderTargets(1, target_view_.GetAddressOf(), nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_.Get(), nullptr, 0);
    context_->PSSetShader(pixel.shader.Get(), nullptr, 0);
    context_->Draw(3, 0);
    context_->CopyResource(staging_.Get(), target_.Get());
    std::vector<std::array<uint32_t, 4>> picture(size_t{SIZE} * SIZE);
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      Report(false, std::format("the card gave no picture back ({:08X})", static_cast<uint32_t>(device_->GetDeviceRemovedReason())));
      std::exit(1);
    }
    for (uint32_t y = 0; y < SIZE; ++y) std::memcpy(&picture[size_t{y} * SIZE], static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), SIZE * 16);
    context_->Unmap(staging_.Get(), 0);
    return picture;
  }

 private:
  template <typename T>
  ComPtr<ID3D11Buffer> Constants(const T& value) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(T), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &value};
    ComPtr<ID3D11Buffer> buffer;
    device_->CreateBuffer(&desc, &data, &buffer);
    return buffer;
  }
  ComPtr<ID3D11ShaderResourceView> Texture(uint32_t width, uint32_t height, DXGI_FORMAT format, const void* texels, uint32_t pitch) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = pitch};
    ComPtr<ID3D11Texture2D> texture;
    device_->CreateTexture2D(&desc, &data, &texture);
    ComPtr<ID3D11ShaderResourceView> view;
    device_->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  }

  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  twattila::light_table::CardTable table_;
  ComPtr<ID3D11VertexShader> vertex_;
  ComPtr<ID3D11Texture2D> target_;
  ComPtr<ID3D11RenderTargetView> target_view_;
  ComPtr<ID3D11Texture2D> staging_;
  ComPtr<ID3D11RasterizerState> rasterizer_;
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> channels_;
  ComPtr<ID3D11ShaderResourceView> white_;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> shadow_maps_;
  std::array<ComPtr<ID3D11SamplerState>, 2> samplers_;
};

std::vector<Case> Cases() {
  std::vector<Case> cases;
  std::mt19937 random(5);
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  std::vector<Light> town;
  for (int index = 0; index < 3000; ++index) town.push_back({unit(random) * 80.f, unit(random) * 5.f, unit(random) * 80.f, (index % 2 == 0) ? 4.1f : 10.8f});
  constexpr uint32_t ASKED = 6u;  // RT_LIGHT_WORDS_DI | RT_LIGHT_WORDS_ALL
  const auto listed = [&](const std::string& name, const Light& light, const Light& record, float share) {
    std::vector<Light> lights = town;
    lights.push_back(record);
    cases.push_back({.name = name, .light = light, .listed = lights, .words = ASKED, .mask = {.marker = true}, .share_at_0 = share});
  };
  // Far from the town, so that only the record named can be found.
  const Light torch = {203.4f, 3.3f, -151.6f, 4.1f};
  listed("listed", torch, torch, 0.f);
  listed("listed, moved by 0.2 m", {torch[0] + 0.12f, torch[1] - 0.12f, torch[2] + 0.1f, torch[3]}, torch, 0.f);
  listed("0.26 m off: not that torch", {torch[0] + 0.26f, torch[1], torch[2], torch[3]}, torch, 1.f);
  listed("not listed: the game's own light", torch, {torch[0] + 9.f, torch[1], torch[2], torch[3]}, 1.f);
  listed("a flame's reach 22 % longer", {torch[0], torch[1], torch[2], torch[3] * 1.22f}, torch, 0.f);
  listed("a flame's reach 2.4 times as long (the campaign's fires): the picker's alone", {torch[0], torch[1], torch[2], torch[3] * 2.4f}, torch, 0.f);
  listed("a new near one at a listed far one's place: dark for the records' three frames", torch, {torch[0], torch[1], torch[2], 10.8f}, 0.f);
  for (uint32_t axes = 1; axes < 8; ++axes) {
    for (const float side : {0.01f, -0.01f}) {
      Light record = {203.5f, 3.5f, -151.5f, 4.1f};
      Light light = record;
      for (uint32_t axis = 0; axis < 3; ++axis) {
        if (((axes >> axis) & 1) == 0) continue;
        const float border = std::round(record[axis]);
        record[axis] = border + side;
        light[axis] = border - side;
      }
      listed(std::format("1 cm on either side of a cell's border, axes {:03b}, side {:+}", axes, side), light, record, 0.f);
    }
  }
  {
    std::vector<Light> stack;
    for (int index = 0; index < 6; ++index) stack.push_back({torch[0], torch[1], torch[2], 1.f + (1.9f * static_cast<float>(index))});
    cases.push_back({.name = "the last of six torches at one place", .light = stack.back(), .listed = stack, .words = ASKED, .mask = {.marker = true}, .share_at_0 = 0.f});
    // In one cell of 1 m, the others 0.9 m and more from the last: only its own entry is it.
    std::vector<Light> cell;
    for (int index = 0; index < 5; ++index) cell.push_back({203.1f + (0.05f * static_cast<float>(index)), 3.1f, -151.9f, torch[3]});
    cell.push_back({203.7f, 3.7f, -151.3f, torch[3]});
    cases.push_back({.name = "the last of six torches in one cell", .light = cell.back(), .listed = cell, .words = ASKED, .mask = {.marker = true}, .share_at_0 = 0.f});
    // The card may put a bucket's entries in any order: with the first too, a reader of one entry fails whichever stands first.
    cases.push_back({.name = "the first of six torches in one cell", .light = cell.front(), .listed = cell, .words = ASKED, .mask = {.marker = true}, .share_at_0 = 0.f});
    cases.push_back({.name = "all three bits asked, the picker's answer there", .light = torch, .listed = {torch}, .words = 7u, .mask = {.marker = true}, .share_at_0 = 0.f});
    cases.push_back({.name = "an empty list", .light = torch, .listed = {}, .words = ASKED, .mask = {.marker = true}, .share_at_0 = 1.f});
    cases.push_back({.name = "no table bound: the game's own light", .light = torch, .listed = {torch}, .words = ASKED, .mask = {.marker = true}, .share_at_0 = 1.f, .no_table = true});
  }
  // Without the helper's answer, or not asked: the picture of today's shader, whatever the table holds.
  const Light near_one = {20.5f, 2.f, 30.5f, 4.1f};
  const Light far_one = {20.5f, 2.f, 30.5f, 10.8f};
  const Light other = {40.f, 2.f, 30.f, 4.1f};
  for (uint32_t words = 0; words < 8; ++words) {
    const auto today = [&](const std::string& name, const Light& light, std::vector<Light> lights, MaskPlan mask) {
      cases.push_back({.name = std::format("b9's w {}: {}", words, name), .light = light, .listed = std::move(lights), .words = words, .mask = std::move(mask), .compare_old = true});
    };
    today("tile lists, the torch in them", near_one, {other, near_one}, {.tiles = {0, 1}});
    today("tile lists, only its pair's far one in them", near_one, {other, far_one}, {.tiles = {0, 1}});
    today("tile lists without it", near_one, {other, near_one}, {.tiles = {0}});
    today("tile lists with torch 127 four times", near_one, std::vector<Light>(128, near_one), {.tiles = {127, 127, 127, 127}});
    today("no tile lists (the first 32 lights' bits)", near_one, {other, near_one}, {.row = 0});
    if ((words & 4) == 0) today("not asked, the marker's texel by chance", near_one, {near_one}, {.marker = true});
  }
  return cases;
}

// How many cases a shader gets wrong; the first by name.
std::pair<size_t, std::string> Wrong(Card* card, const Card::Pixel& pixel, const Card::Pixel& old, const std::vector<Case>& cases) {
  size_t wrong = 0;
  std::string first;
  for (const Case& plan : cases) {
    const auto got = card->Draw(pixel, plan.light, &plan, plan.words);
    std::vector<std::array<uint32_t, 4>> want;
    if (plan.compare_old) {
      want = card->Draw(old, plan.light, &plan, plan.words & 3u);
    } else {
      // The occlusion is left out where torch light from the picker is asked: the reference has it white (1).
      want = card->Draw(old, plan.light, nullptr, 0);
      for (uint32_t index = 0; index < want.size(); ++index) {
        if (WordOf(index % SIZE, index / SIZE) != 0u) continue;
        for (size_t channel = 0; channel < 3; ++channel) want[index][channel] = std::bit_cast<uint32_t>(std::bit_cast<float>(want[index][channel]) * plan.share_at_0);
      }
    }
    if (got != want) {
      if (wrong++ == 0) first = plan.name;
    }
  }
  return {wrong, first};
}

void OnCard(const std::filesystem::path& cache) {
  Card card(cache);
  const std::vector<Case> cases = Cases();
  size_t shaders = 0;
  std::vector<std::pair<int, std::pair<Card::Pixel, Card::Pixel>>> loaded;
  for (int number = 0; number < 40; ++number) {
    if (!std::filesystem::exists(cache / std::format("pointlight{:02}_new.cso", number))) continue;
    ++shaders;
    Card::Pixel now = card.Load(cache / std::format("pointlight{:02}_new.cso", number));
    Card::Pixel old = card.Load(cache / std::format("pointlight{:02}_old.cso", number));
    size_t lit = 0;
    for (int kind = 1; kind >= 0 && lit == 0; --kind) {
      now.shadow_map = kind;
      old.shadow_map = kind;
      lit = static_cast<size_t>(std::ranges::count_if(card.Draw(old, {203.4f, 3.3f, -151.6f, 4.1f}, nullptr, 0), [](const std::array<uint32_t, 4>& texel) {
        return std::bit_cast<float>(texel[0]) > 0.f && std::isfinite(std::bit_cast<float>(texel[0]));
      }));
    }
    const auto [wrong, first] = Wrong(&card, now, old, cases);
    Report(lit * 10 >= size_t{SIZE} * SIZE * 9 && wrong == 0, std::format("pointlight{:02}: {} of {} pixels lit, {} of {} cases wrong{}", number, lit, SIZE * SIZE, wrong, cases.size(), wrong != 0 ? ", first: " + first : ""));
    if (TakesFaults(number)) loaded.push_back({number, {now, old}});
  }
  Report(shaders == 40 && loaded.size() == 2, std::format("{} shaders", shaders));
  for (const Fault& fault : FAULTS) {
    std::string caught;
    bool all = true;
    for (const auto& [number, pair] : loaded) {
      Card::Pixel faulty = card.Load(cache / std::format("pointlight{:02}_{}.cso", number, fault.name));
      faulty.shadow_map = pair.first.shadow_map;
      const auto [wrong, first] = Wrong(&card, faulty, pair.second, cases);
      all = all && wrong != 0;
      caught += std::format(" pointlight{:02} {} cases ({})", number, wrong, first);
    }
    Report(all, std::format("fault {}:{}", fault.name, caught));
  }
}

// The helper's rt_lights (LIGHTS_DI) over a floor whose left half more than four torches reach, the right half one or two.
void OnHelper(const std::filesystem::path& repository, const std::string& dxc, const std::filesystem::path& work, const std::string& before) {
  constexpr uint32_t WIDTH = 64;
  constexpr uint32_t HEIGHT = 32;
  constexpr uint32_t SKY_ROWS = 4;
  constexpr uint32_t TILE_ROW = HEIGHT + 32;
  constexpr uint32_t LISTS = (WIDTH / 8) * 4;
  constexpr uint32_t WHOLE_LIST = 32768;  // rt_camera.hlsli LIGHTS_ALL
  helper_rays::Request request = {.triangles = {{-50.f, 0.f, -50.f}, {-50.f, 0.f, 50.f}, {50.f, 0.f, -50.f}, {50.f, 0.f, -50.f}, {-50.f, 0.f, 50.f}, {50.f, 0.f, 50.f}},
                                  .width = WIDTH, .height = HEIGHT, .camera = {3.2f, 6.f, 1.6f}, .mask_width = WIDTH + 32, .mask_height = TILE_ROW + ((HEIGHT / 8) * 2),
                                  .tile_row = TILE_ROW, .defines = {L"LIGHTS_DI"},
                                  .view_projection = {1.f, 0.f, 0.f, -3.2f, 0.f, 0.f, -1.f, 1.6f, 0.f, 0.f, 0.f, 0.f, 0.f, -1.f, 0.f, 6.f}};
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) request.positions.push_back({(static_cast<float>(x) + 0.5f) * 0.1f, 0.f, (static_cast<float>(y) + 0.5f) * 0.1f, (y < SKY_ROWS) ? 0.f : 1.f});
  }
  for (uint32_t light = 0; light < 6; ++light) request.lights.push_back({0.5f + (0.3f * static_cast<float>(light)), 1.f, 1.6f, 2.5f});
  request.lights.push_back({5.5f, 1.f, 1.f, 2.f});
  request.lights.push_back({6.f, 1.f, 2.2f, 1.5f});

  struct Words {
    std::vector<uint32_t> mask;
    std::vector<uint32_t> history;
  };
  const auto run = [&](const std::filesystem::path& root, bool whole_list, float hdr_state) {
    helper_rays::Request asked = request;
    asked.hdr_state = hdr_state;
    asked.lights_in_bounce = whole_list ? WHOLE_LIST : 0u;
    Words words;
    words.mask = helper_rays::Trace(root.string(), dxc, asked, &words.history);
    return words;
  };
  // What is wrong with `root`'s shader ("" none).
  const auto judge = [&](const std::filesystem::path& root) -> std::string {
    const Words tiles = run(root, false, 0.004f);
    const Words whole = run(root, true, 0.004f);
    const Words dark = run(root, false, 0.f);
    const Words whole_dark = run(root, true, 0.f);
    if (whole_dark.mask != dark.mask || whole_dark.history != dark.history) return "without the game's HDR state the bit changes the frame";
    const auto at = [&](uint32_t x, uint32_t y) { return (size_t{y} * request.mask_width) + x; };
    if (tiles.mask[at(0, TILE_ROW)] == RT_LIGHT_LIST_MARKER || dark.mask[at(0, TILE_ROW)] == RT_LIGHT_LIST_MARKER) return "the marker without the bit";
    if (whole.mask[at(0, TILE_ROW)] != RT_LIGHT_LIST_MARKER) return "no marker with the bit";
    size_t picked = 0;
    size_t exact = 0;
    for (uint32_t y = 0; y < request.mask_height; ++y) {
      for (uint32_t x = 0; x < request.mask_width; ++x) {
        const bool list = y >= TILE_ROW && x < LISTS;
        const bool surface = y >= SKY_ROWS && y < HEIGHT && x < WIDTH;
        if (surface) {
          picked += (tiles.mask[at(x, y)] == 0) ? 1 : 0;
          exact += (tiles.mask[at(x, y)] != 0) ? 1 : 0;
          if (whole.mask[at(x, y)] != 0 || whole.history[at(x, y)] != 0) return std::format("pixel {} {} is not the picks'", x, y);
        } else if (whole.history[at(x, y)] != tiles.history[at(x, y)] || (whole.mask[at(x, y)] != tiles.mask[at(x, y)] && !(list && x == 0 && y == TILE_ROW))) {
          return std::format("texel {} {} is not as without the bit", x, y);
        }
      }
    }
    return (picked > 200 && exact > 200) ? "" : std::format("the scene says nothing: {} pixels of the picks, {} exact", picked, exact);
  };
  const std::string wrong = judge(repository);
  Report(wrong.empty(), "the helper's marker" + (wrong.empty() ? std::string() : ": " + wrong));
  if (!before.empty()) {
    bool same = true;
    for (const float hdr_state : {0.004f, 0.f}) {
      const Words now = run(repository, false, hdr_state);
      const Words then = run(before, false, hdr_state);
      same = same && now.mask == then.mask && now.history == then.history;
    }
    Report(same, "without the bit the words are as before step W");
  }
  struct HelperFault {
    const char* name;
    std::string_view text;
    std::string_view with;
  };
  const std::array<HelperFault, 4> faults = {{
      {"hdr_state_not_looked_at", "(lights_in_bounce & LIGHTS_ALL) != 0u && DiShadedFrame();", "(lights_in_bounce & LIGHTS_ALL) != 0u;"},
      {"no_marker", "(whole_list && all(id.xy == 0u)) ? RT_LIGHT_LIST_MARKER : ", ""},
      {"few_torches_stay_exact", "if (whole_list || (((path_flags", "if ((((path_flags"},
      {"marker_in_the_history", "light_history[parity_written][TileWord(group.xy, index)] = tile_list[index];",
       "light_history[parity_written][TileWord(group.xy, index)] = (whole_list && all(id.xy == 0u)) ? RT_LIGHT_LIST_MARKER : tile_list[index];"},
  }};
  for (const HelperFault& fault : faults) {
    const std::filesystem::path root = work / fault.name;
    const std::filesystem::path from = repository / "src" / "games" / "twattila";
    const std::filesystem::path to = root / "src" / "games" / "twattila";
    std::filesystem::create_directories(to / "dlaa_helper");
    for (const char* folder : {"", "dlaa_helper"}) {
      for (const auto& file : std::filesystem::directory_iterator(from / folder)) {
        const std::string extension = file.path().extension().string();
        if (extension == ".hlsl" || extension == ".hlsli" || extension == ".h") {
          std::filesystem::copy_file(file.path(), to / folder / file.path().filename(), std::filesystem::copy_options::overwrite_existing);
        }
      }
    }
    const std::filesystem::path changed = to / "dlaa_helper" / "rt_lights_pixel.hlsli";
    std::ifstream input(changed, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();
    const size_t place = text.find(fault.text);
    if (place == std::string::npos || text.find(fault.text, place + 1) != std::string::npos) {
      Report(false, std::format("fault {}: its text is not there exactly once", fault.name));
      continue;
    }
    text.replace(place, fault.text.size(), fault.with);
    std::ofstream(changed, std::ios::binary) << text;
    const std::string caught = judge(root);
    Report(!caught.empty(), std::format("fault {}: {}", fault.name, caught.empty() ? "NOT CAUGHT" : caught));
  }
}

}  // namespace

int main(int argc, char** argv) {
  const std::string part = (argc > 1) ? argv[1] : "";
  if (part == "compile" && argc > 4) {
    Compile(argv[2], argv[3], argv[4]);
  } else if (part == "table" && argc > 2) {
    OnTable(argv[2], argc > 3 ? argv[3] : "");
  } else if (part == "card" && argc > 2) {
    OnCard(argv[2]);
  } else if (part == "helper" && argc > 4) {
    OnHelper(argv[2], argv[3], argv[4], argc > 5 ? argv[5] : "");
  } else {
    std::printf("compile, table, card or helper\n");
    return 2;
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
