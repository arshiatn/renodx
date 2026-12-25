/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The soldiers' last frame (src/games/twattila/soldier_past.hlsli, soldier_lists.cs, soldier_past.cs) on the GPU:
 *   soldier_past.exe <twattila folder> <scene.bin> <places.bin,places.bin,...> price [rounds]
 *   soldier_past.exe <twattila folder> <scene.bin> <places.bin,...> bars|cold|long
 * scene.bin: the stress battle's 173,725 instances as drawn (night_1221\r2397\write_scene2.py): which mesh and which
 * soldier each one is, where he stands. places.bin: the places of a recorded battle by draw (code2\places_bin.py). Which
 * soldier every record is stays on the CPU, so an answer is right when its record is the same soldier's.
 * By place nobody is named in any frame, the ones before the judged one either: what a player without the soldiers' numbers has.
 */

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <numbers>
#include <numeric>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "src/games/twattila/attila64_plugin/soldier_key.h"
#include "test/tw_device.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

using Microsoft::WRL::ComPtr;
namespace key = twattila::attila64_plugin;

namespace {

using Word4 = std::array<uint32_t, 4>;
using Place = std::array<float, 3>;

constexpr uint32_t BLOCK = 64;
constexpr uint32_t OPEN = 0xFFFFFFFFu;
constexpr uint32_t MOVED = 0x80000000u;
constexpr uint32_t NUMBER_CELLS = 131072 + 65536;  // SOLDIER_NUMBER_CELLS + SOLDIER_KIND_CELLS
constexpr uint32_t STATE_TEXELS = 3;
constexpr uint32_t ENTRIES = 4;  // SOLDIER_ENTRIES
constexpr uint32_t PAGE_WIDTH = 768;
constexpr uint32_t PAGE_HEIGHT = 512;
constexpr uint32_t BONE_ROW = 4 * 3;  // the bones a soldier has in these pages: the pose's (SOLDIER_POSE_BONES)
constexpr uint32_t PAGE_ROWS = PAGE_WIDTH * PAGE_HEIGHT / BONE_ROW;

enum Count : uint32_t {
  COUNT_NUMBER, COUNT_NUMBER_BONES, COUNT_NUMBER_POSE, COUNT_SPRITE, COUNT_NEW, COUNT_LATE, COUNT_SAME, COUNT_AHEAD,
  COUNT_STOOD, COUNT_SIBLING, COUNT_ANY, COUNT_NONE, COUNT_CUT, COUNT_UNNAMED, COUNT_PENDING, COUNT_MOVED, COUNT_GUESSED, COUNTS
};
constexpr std::array<const char*, COUNTS> COUNT_NAMES = {"number", "number/bones", "number/pose", "sprite", "new", "late", "same",
                                                         "ahead", "stood", "sibling", "any mesh", "none", "cut", "unnamed", "pending", "moved", "guessed"};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext1> context;

void Check(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAILED %08lx: %s (device %08lx)\n", static_cast<unsigned long>(result), what,
              static_cast<unsigned long>(device != nullptr ? device->GetDeviceRemovedReason() : S_OK));
  std::exit(2);
}

std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
  if (bytes.empty()) {
    std::printf("missing %s\n", path.c_str());
    std::exit(2);
  }
  return bytes;
}

// One line of a shader file changed: a planted fault.
struct Change {
  std::string from;
  std::string to;
};

struct Includes : ID3DInclude {
  std::string folder;
  const std::vector<Change>* changes = nullptr;
  std::vector<size_t>* used = nullptr;
  std::vector<std::unique_ptr<std::string>> texts;

  std::string* Load(const std::string& name) {
    const std::vector<uint8_t> bytes = ReadFile(folder + "\\" + name);
    std::string text(bytes.begin(), bytes.end());
    std::erase(text, '\r');
    for (size_t i = 0; i < changes->size(); ++i) {
      if (const size_t at = text.find((*changes)[i].from); at != std::string::npos) {
        text.replace(at, (*changes)[i].from.size(), (*changes)[i].to);
        ++(*used)[i];
      }
    }
    texts.push_back(std::make_unique<std::string>(std::move(text)));
    return texts.back().get();
  }
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) noexcept override {
    const std::string* text = Load(name);
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) noexcept override { return S_OK; }
};

struct Shaders {
  ComPtr<ID3D11ComputeShader> lists;
  ComPtr<ID3D11ComputeShader> past;
};

std::string shader_folder;

Shaders Compile(const std::vector<Change>& changes) {
  std::vector<size_t> used(changes.size(), 0);
  Shaders shaders;
  for (const bool lists : {true, false}) {
    Includes includes;
    includes.folder = shader_folder;
    includes.changes = &changes;
    includes.used = &used;
    const std::string name = lists ? "soldier_lists.cs_5_0.hlsl" : "soldier_past.cs_5_0.hlsl";
    const std::string* text = includes.Load(name);
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT result = D3DCompile(text->data(), text->size(), name.c_str(), nullptr, &includes, "main", "cs_5_0",
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(result)) {
      std::printf("%s\n", errors != nullptr ? static_cast<const char*>(errors->GetBufferPointer()) : name.c_str());
    }
    Check(result, "compile");
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, lists ? &shaders.lists : &shaders.past),
          "create shader");
  }
  if (std::ranges::count(used, 0u) != 0) {
    for (size_t i = 0; i < used.size(); ++i) {
      if (used[i] == 0) std::printf("a planted fault's text was not found: %s\n", changes[i].from.c_str());
    }
    std::fflush(stdout);
    std::_Exit(2);  // the other shaders are still being compiled beside this one
  }
  return shaders;
}

struct Buffer {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  uint32_t count = 0;

  // `stride` 0: typed; else structured.
  void Reserve(uint32_t needed, DXGI_FORMAT format, uint32_t bytes, uint32_t stride = 0, UINT misc = 0) {
    if (needed <= count) return;
    count = std::bit_ceil(needed);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = count * bytes, .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_SHADER_RESOURCE | (stride != 0 ? 0u : UINT{D3D11_BIND_UNORDERED_ACCESS}),
                                    .MiscFlags = misc | (stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u),
                                    .StructureByteStride = stride};
    Check(device->CreateBuffer(&desc, nullptr, buffer.ReleaseAndGetAddressOf()), "buffer");
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = stride != 0 ? DXGI_FORMAT_UNKNOWN : format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    view.Buffer.NumElements = count;
    Check(device->CreateShaderResourceView(buffer.Get(), &view, srv.ReleaseAndGetAddressOf()), "srv");
    if (stride != 0) return;
    D3D11_UNORDERED_ACCESS_VIEW_DESC access = {.Format = format, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
    access.Buffer.NumElements = count;
    Check(device->CreateUnorderedAccessView(buffer.Get(), &access, uav.ReleaseAndGetAddressOf()), "uav");
  }
  void Upload(const void* data, size_t bytes) const {
    if (bytes == 0) return;
    const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(bytes), .bottom = 1, .back = 1};
    context->UpdateSubresource(buffer.Get(), 0, &box, data, 0, 0);
  }
  template <typename T>
  std::vector<T> Read(size_t elements) const {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.StructureByteStride = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    Check(device->CreateBuffer(&desc, nullptr, &staging), "staging");
    context->CopyResource(staging.Get(), buffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read back");
    std::vector<T> data(elements);
    std::memcpy(data.data(), mapped.pData, elements * sizeof(T));
    context->Unmap(staging.Get(), 0);
    return data;
  }
};

// An instance to draw: which mesh and material, which soldier (and part of him: the horse), at which rows, in which pose.
struct Instance {
  uint32_t draw = 0;
  uint32_t mesh = 0;
  uint32_t material = 0;
  uint32_t soldier = 0;
  uint32_t part = 0;
  uint32_t bone_row = 0;  // of this frame's pages
  std::array<float, 12> rows = {};
};

// A frame as the add-on hands it over, and who every record is.
struct Frame {
  std::vector<Word4> records;
  std::vector<Word4> blocks;
  std::vector<const Instance*> who;  // null: a hole behind a draw's last record
  std::vector<key::SoldierKeySlot> keys;
  std::vector<std::array<float, 4>> moves;
  uint32_t number = 0;
  float step = 0.f;
  float campaign = 0.f;  // the campaign map's units in a metre, 0: a battle
  bool cut = false;
  std::vector<Instance> instances;
};

struct Constants {
  uint32_t phase, block_count, past_block_count, last_cell;
  float time_step;
  uint32_t campaign, key_slots, key_frame, move_count, last_sibling_cell, first_block, unused;
};
static_assert(sizeof(Constants) == 48);

// The chain, in order. `arguments`: which set of the indirect sizes, -1: every block.
struct Step {
  const char* name;
  bool lists;
  uint32_t phase;
  int arguments;
  bool past_blocks;
};
constexpr std::array<Step, 20> CHAIN = {{{"lists NUMBER", true, 0, -1, true},
                                         {"NAME", false, 0, -1, false},
                                         {"ARGUMENTS", true, 3, -1, false},
                                         {"lists PLACE", true, 1, 3, true},
                                         {"SAME", false, 1, 0, false},
                                         {"AHEAD", false, 2, 0, false},
                                         {"CLAIM", false, 3, 0, false},
                                         {"STOOD", false, 4, 0, false},
                                         {"CLAIM 2", false, 3, 0, false},
                                         {"PLACED", false, 5, 0, false},
                                         {"ARGUMENTS 2", true, 3, -1, false},
                                         {"lists WIDE", true, 4, 9, true},
                                         {"GUESS", false, 10, 6, false},
                                         {"CLAIM G", false, 3, 6, false},
                                         {"GUESSED", false, 11, 6, false},
                                         {"JOIN", false, 6, 12, false},
                                         {"lists FREE", true, 2, 9, true},
                                         {"ANY", false, 7, 6, false},
                                         {"CLAIM 3", false, 3, 6, false},
                                         {"JOIN ANY", false, 8, 6, false}}};
constexpr Step LAST = {"LAST", false, 9, 6, false};
constexpr size_t STEPS = CHAIN.size() + 1;
constexpr const Step& StepAt(size_t index) { return (index < CHAIN.size()) ? CHAIN[index] : LAST; }

struct Result {
  std::vector<std::array<uint32_t, 2>> pasts;
  std::vector<Word4> states;
  std::array<uint32_t, COUNTS> counts = {};
  std::array<double, STEPS + 1> ms = {};  // the clears, then the steps
};

struct Machine {
  std::array<Buffer, 2> records, blocks, states, counts;
  Buffer keys, moves, cells, entries, number_cells, numbers, taken_by, least, asks, pasts, sibling_cells, sibling_next, arguments;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Texture2D> pages;
  ComPtr<ID3D11ShaderResourceView> pages_view;
  uint32_t page_slots = 0;  // a frame's
  uint32_t now = 0;
  uint32_t past_blocks = 0;
  uint32_t listed_cap = OPEN;  // a planted fault: last frame's records beyond this have no room
  bool least_once = false;     // a planted fault: the least distances cleared in the frame's first part alone

  void Bind(const Shaders& shaders, bool lists, bool writes_arguments) {
    const std::array<ID3D11UnorderedAccessView*, 8> none = {};
    context->CSSetUnorderedAccessViews(0, 8, none.data(), nullptr);
    const uint32_t past = now ^ 1u;
    std::array<ID3D11ShaderResourceView*, 13> views = {records[now].srv.Get(), blocks[now].srv.Get(), records[past].srv.Get(),
                                                       blocks[past].srv.Get(), states[past].srv.Get()};
    std::array<ID3D11UnorderedAccessView*, 8> access = {};
    if (lists) {
      views[5] = taken_by.srv.Get();
      views[6] = writes_arguments ? counts[now].srv.Get() : nullptr;
      access = {cells.uav.Get(), entries.uav.Get(), number_cells.uav.Get(), numbers.uav.Get(), writes_arguments ? arguments.uav.Get() : nullptr};
    } else {
      views[5] = keys.srv.Get();
      views[6] = moves.srv.Get();
      views[7] = cells.srv.Get();
      views[8] = entries.srv.Get();
      views[9] = number_cells.srv.Get();
      views[10] = numbers.srv.Get();
      views[11] = pages_view.Get();
      access = {taken_by.uav.Get(), least.uav.Get(), asks.uav.Get(), pasts.uav.Get(), states[now].uav.Get(), counts[now].uav.Get(),
                sibling_cells.uav.Get(), sibling_next.uav.Get()};
    }
    views[12] = counts[past].srv.Get();
    context->CSSetShaderResources(0, 13, views.data());
    context->CSSetUnorderedAccessViews(0, 8, access.data(), nullptr);
    context->CSSetShader(lists ? shaders.lists.Get() : shaders.past.Get(), nullptr, 0);
  }

  // Hands a frame over; the one before becomes the last. Its answers are the shaders' own, velocities included.
  void Hand(const Frame& frame) {
    now ^= 1u;
    const auto record_count = static_cast<uint32_t>(frame.records.size() / 4);
    records[now].Reserve(record_count * 4, DXGI_FORMAT_R32G32B32A32_UINT, 16);
    blocks[now].Reserve(static_cast<uint32_t>(frame.blocks.size()), DXGI_FORMAT_R32G32B32A32_UINT, 16);
    states[now].Reserve(record_count * STATE_TEXELS, DXGI_FORMAT_R32G32B32A32_UINT, 16);
    records[now].Upload(frame.records.data(), frame.records.size() * 16);
    blocks[now].Upload(frame.blocks.data(), frame.blocks.size() * 16);
    const uint32_t most = (std::max)(record_count, records[now ^ 1u].count / 4);
    for (Buffer* buffer : {&taken_by, &least, &sibling_next}) buffer->Reserve(most, DXGI_FORMAT_R32_UINT, 4);
    asks.Reserve(most * 2, DXGI_FORMAT_R32_UINT, 4);
    pasts.Reserve(most * 2, DXGI_FORMAT_R32_UINT, 4);
    cells.Reserve(most * 4, DXGI_FORMAT_R32_UINT, 4);
    sibling_cells.Reserve(most, DXGI_FORMAT_R32_UINT, 4);
    entries.Reserve(most * ENTRIES, DXGI_FORMAT_R32G32B32A32_UINT, 16);
    numbers.Reserve(most, DXGI_FORMAT_R32G32B32A32_UINT, 16);
    number_cells.Reserve(NUMBER_CELLS, DXGI_FORMAT_R32_UINT, 4);
    for (Buffer& buffer : counts) buffer.Reserve(COUNTS, DXGI_FORMAT_R32_UINT, 4);
    arguments.Reserve(15, DXGI_FORMAT_R32_UINT, 4, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS);
    keys.Reserve((std::max)(1u, static_cast<uint32_t>(frame.keys.size())), DXGI_FORMAT_UNKNOWN, 16, 16);
    moves.Reserve((std::max)(1u, static_cast<uint32_t>(frame.moves.size())), DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
    keys.Upload(frame.keys.data(), frame.keys.size() * 16);
    moves.Upload(frame.moves.data(), frame.moves.size() * 16);
  }

  // Looks up the frame's blocks from `first` on, `block_count` of them (0: all): a part of a frame, or a whole one.
  Result Run(const Shaders& shaders, const Frame& frame, bool timed, uint32_t first_block = 0, uint32_t block_count = 0) {
    if (constants == nullptr) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = 256 * STEPS, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
      Check(device->CreateBuffer(&desc, nullptr, &constants), "constants");
    }
    const auto frame_blocks = static_cast<uint32_t>(frame.blocks.size());
    if (block_count == 0) block_count = frame_blocks;
    const uint32_t last_blocks = frame.cut ? 0u : (std::min)(past_blocks, listed_cap / BLOCK);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "constants");
    for (size_t i = 0; i < STEPS; ++i) {
      const Constants values = {.phase = StepAt(i).phase, .block_count = block_count, .past_block_count = last_blocks, .last_cell = cells.count - 1,
                                .time_step = frame.step, .campaign = std::bit_cast<uint32_t>(frame.campaign), .key_slots = static_cast<uint32_t>(frame.keys.size()),
                                .key_frame = frame.number, .move_count = static_cast<uint32_t>(frame.moves.size()), .last_sibling_cell = sibling_cells.count - 1,
                                .first_block = StepAt(i).arguments == 12 ? 0u : first_block};
      std::memcpy(static_cast<uint8_t*>(mapped.pData) + (i * 256), &values, sizeof(values));
    }
    context->Unmap(constants.Get(), 0);

    std::array<ComPtr<ID3D11Query>, STEPS + 2> stamps;
    ComPtr<ID3D11Query> disjoint;
    if (timed) {
      const D3D11_QUERY_DESC stamp = {.Query = D3D11_QUERY_TIMESTAMP};
      const D3D11_QUERY_DESC span = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
      for (auto& query : stamps) Check(device->CreateQuery(&stamp, &query), "query");
      Check(device->CreateQuery(&span, &disjoint), "query");
      context->Begin(disjoint.Get());
      context->End(stamps[0].Get());
    }
    const std::array<UINT, 4> zero = {};
    const std::array<UINT, 4> nobody = {OPEN, OPEN, OPEN, OPEN};
    if (first_block == 0) {
      context->ClearUnorderedAccessViewUint(taken_by.uav.Get(), nobody.data());
      context->ClearUnorderedAccessViewUint(number_cells.uav.Get(), zero.data());
      context->ClearUnorderedAccessViewUint(counts[now].uav.Get(), zero.data());
    }
    // In every part: an ask of an earlier one that got nothing would stand before the record's own man.
    if (first_block == 0 || !least_once) context->ClearUnorderedAccessViewUint(least.uav.Get(), nobody.data());
    context->ClearUnorderedAccessViewUint(cells.uav.Get(), zero.data());
    context->ClearUnorderedAccessViewUint(sibling_cells.uav.Get(), zero.data());
    if (timed) context->End(stamps[1].Get());
    for (size_t i = 0; i < STEPS; ++i) {
      const Step& step = StepAt(i);
      const bool sizes = step.lists && step.phase == 3;
      if (step.lists && (step.phase == 2 || step.phase == 4)) {
        const std::array<ID3D11UnorderedAccessView*, 8> none = {};
        context->CSSetUnorderedAccessViews(0, 8, none.data(), nullptr);
        context->ClearUnorderedAccessViewUint(cells.uav.Get(), zero.data());
      }
      Bind(shaders, step.lists, sizes);
      const UINT first = static_cast<UINT>(i) * 16;
      const UINT size = 16;
      context->CSSetConstantBuffers1(0, 1, constants.GetAddressOf(), &first, &size);
      if (step.arguments >= 0) {
        context->DispatchIndirect(arguments.buffer.Get(), static_cast<UINT>(step.arguments) * 4);
      } else {
        const uint32_t groups = step.past_blocks ? (first_block == 0 ? last_blocks : 0u) : block_count;
        context->Dispatch(sizes ? 1u : groups, 1, 1);
      }
      if (timed) context->End(stamps[i + 2].Get());
    }
    past_blocks = (timed || first_block + block_count < frame_blocks) ? past_blocks : frame_blocks;
    Result result;
    if (timed) {
      context->End(disjoint.Get());
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT span = {};
      while (context->GetData(disjoint.Get(), &span, sizeof(span), 0) == S_FALSE) Sleep(0);
      std::array<uint64_t, STEPS + 2> times = {};
      for (size_t i = 0; i < times.size(); ++i) {
        while (context->GetData(stamps[i].Get(), &times[i], 8, 0) == S_FALSE) Sleep(0);
      }
      for (size_t i = 0; i + 1 < times.size(); ++i) {
        result.ms[i] = double(times[i + 1] - times[i]) * 1000. / double(span.Frequency);
      }
      return result;
    }
    const std::array<ID3D11UnorderedAccessView*, 8> none = {};
    context->CSSetUnorderedAccessViews(0, 8, none.data(), nullptr);
    result.pasts = pasts.Read<std::array<uint32_t, 2>>(size_t{frame_blocks} * BLOCK);
    result.states = states[now].Read<Word4>(size_t{frame_blocks} * BLOCK * STATE_TEXELS);
    const auto counted = counts[now].Read<uint32_t>(COUNTS);
    std::ranges::copy(counted, result.counts.begin());
    return result;
  }
};

// The scenes ----------------------------------------------------------------------------------------------------------

// A battle's soldiers and what is drawn of them, standing.
struct Battle {
  std::string name;
  std::vector<Place> places;       // by soldier
  std::vector<uint32_t> units;     // by soldier: who marches the same way
  std::vector<Instance> drawn;     // draw, mesh, soldier
};

Battle ReadScene(const std::string& path) {
  const std::vector<uint8_t> bytes = ReadFile(path);
  size_t at = 0;
  const auto take = [&](void* to, size_t size) {
    std::memcpy(to, bytes.data() + at, size);
    at += size;
  };
  std::array<uint32_t, 5> head = {};
  take(head.data(), 20);
  at += 80;
  for (uint32_t mesh = 0; mesh < head[1]; ++mesh) {
    std::array<uint32_t, 2> sizes = {};
    take(sizes.data(), 8);
    at += (size_t{sizes[0]} * 28) + (size_t{sizes[1]} * 2);
  }
  std::vector<std::array<uint32_t, 6>> draws(head[2]);
  take(draws.data(), draws.size() * 24);
  std::vector<uint32_t> who(head[3]);
  take(who.data(), who.size() * 4);
  Battle battle = {.name = "scene"};
  for (uint32_t soldier = 0; soldier < head[4]; ++soldier) {
    std::array<float, 5> values = {};
    take(values.data(), 20);
    battle.places.push_back({values[0], values[1], values[2]});
    battle.units.push_back(soldier / 120);
  }
  for (uint32_t draw = 0; draw < draws.size(); ++draw) {
    for (uint32_t i = 0; i < draws[draw][2]; ++i) {
      battle.drawn.push_back({.draw = draw, .mesh = draws[draw][0] + 1, .material = 7, .soldier = who[draws[draw][1] + i]});
    }
  }
  return battle;
}

// A recorded battle: every draw one mesh and one unit, its soldiers where the recording has them.
Battle ReadPlaces(const std::string& path) {
  const std::vector<uint8_t> bytes = ReadFile(path);
  Battle battle = {.name = path.substr(path.find_last_of('\\') + 1)};
  uint32_t draws = 0;
  std::memcpy(&draws, bytes.data(), 4);
  size_t at = 4 + (size_t{draws} * 4);
  for (uint32_t draw = 0; draw < draws; ++draw) {
    uint32_t count = 0;
    std::memcpy(&count, bytes.data() + 4 + (size_t{draw} * 4), 4);
    for (uint32_t i = 0; i < count; ++i) {
      Place place = {};
      std::memcpy(place.data(), bytes.data() + at, 12);
      at += 12;
      battle.drawn.push_back({.draw = draw, .mesh = draw + 1, .material = 7, .soldier = static_cast<uint32_t>(battle.places.size())});
      battle.places.push_back(place);
      battle.units.push_back(draw);
    }
  }
  return battle;
}

uint32_t SoldierWho(uint32_t soldier, uint32_t part) {
  return (soldier + 1u) | (part << key::SOLDIER_INDEX_BITS);
}

key::SoldierKey RowsKey(const std::array<float, 12>& rows) {
  std::array<uint32_t, 12> bits = std::bit_cast<std::array<uint32_t, 12>>(rows);
  uint32_t words[12];
  for (size_t i = 0; i < 12; ++i) words[i] = key::SoldierKeyWord(bits[i]);
  return key::SoldierKeyOf(words);
}

// The frame's buffers from its instances (`frame->instances`, by draw), with the plugin's table for those `named` says.
void Pack(Frame* frame, const std::function<bool(const Instance&)>& named, const std::unordered_map<uint64_t, Place>* last, uint32_t soldiers,
          uint32_t first_slot) {
  uint32_t draw = OPEN;
  uint32_t page = OPEN;
  for (const Instance& instance : frame->instances) {
    // A draw's instances lie in one page of the game's: where these would not, another draw begins.
    if (instance.draw != draw || instance.bone_row / PAGE_ROWS != page) {
      while (frame->who.size() % BLOCK != 0) frame->who.push_back(nullptr);
      draw = instance.draw;
      page = instance.bone_row / PAGE_ROWS;
    }
    if (frame->who.size() % BLOCK == 0) {
      frame->blocks.push_back({instance.mesh, instance.material, first_slot + (instance.bone_row / PAGE_ROWS), PAGE_WIDTH << 8});
    }
    ++frame->blocks.back()[3];
    frame->who.push_back(&instance);
  }
  while (frame->who.size() % BLOCK != 0) frame->who.push_back(nullptr);
  frame->records.assign(frame->who.size() * 4, Word4{});
  std::unordered_map<uint64_t, uint32_t> table;
  for (size_t i = 0; i < frame->who.size(); ++i) {
    if (frame->who[i] == nullptr) continue;
    const Instance& instance = *frame->who[i];
    std::memcpy(&frame->records[i * 4], instance.rows.data(), 48);
    frame->records[(i * 4) + 3][0] = std::bit_cast<uint32_t>(static_cast<float>((instance.bone_row % PAGE_ROWS) * BONE_ROW));
  }
  if (!named) return;
  frame->moves.assign(soldiers, {});
  uint32_t slots = 65536;
  while (slots < 3 * soldiers) slots *= 2;
  frame->keys.assign(slots, {});
  std::unordered_set<uint32_t> done;
  for (const Instance& instance : frame->instances) {
    const uint32_t who = SoldierWho(instance.soldier, instance.part);
    if (!named(instance) || !done.insert(who).second) continue;
    const key::SoldierKey row_key = RowsKey(instance.rows);
    uint32_t place = row_key.low;
    for (uint32_t probe = 0;; ++probe) {
      if (probe == key::SOLDIER_KEY_PROBES) {
        std::printf("the test's key table is full\n");
        std::exit(2);
      }
      place = (place + probe) & (slots - 1);
      if (frame->keys[place].frame == 0) break;
    }
    frame->keys[place] = {.key_low = row_key.low, .key_high_frame = key::SoldierKeyHighFrame(row_key, frame->number), .who = who, .frame = frame->number};
    if (last == nullptr) continue;
    if (const auto before = last->find(instance.soldier); before != last->end()) {
      frame->moves[instance.soldier] = {before->second[0] - instance.rows[3], before->second[1] - instance.rows[7], before->second[2] - instance.rows[11], 1.f};
    }
  }
}

std::array<float, 12> RowsAt(const Place& place, float yaw) {
  const float cosine = std::cos(yaw);
  const float sine = std::sin(yaw);
  return {cosine, 0.f, sine, place[0], 0.f, 1.f, 0.f, place[1], -sine, 0.f, cosine, place[2]};
}

double Median(std::vector<double> values) {
  std::ranges::sort(values);
  return values[values.size() / 2];
}


// One test frame after those in which the soldiers were seen: what they do, what changes, who the table names (in every frame).
struct Case {
  std::string name;
  float speed = 0.f;
  float step_before = 1.f / 60.f;
  float step = 1.f / 60.f;
  float speed_before = -1.f;           // -1: as now
  float turn = 0.f;                    // of the test frame's way against the one before (radians)
  bool mixed = false;                  // match_sim2.py's: a third stand, 5 % start gently, 5 % jump to full speed, 5 % stop
  float newcomers = 0.f;               // the share that was not drawn last frame, and as many are gone
  bool sprites = false;                // the newcomers were sprites last frame: the table knows them
  enum { NOBODY, EVERYBODY, HALF } named = NOBODY;
  enum { NONE, ONE_PART, ALL_PARTS } change = NONE;
  int seen_frames = 3;                 // before the test frame, those they stand in left out
  int standing_frames = 0;             // between those and the test frame
  bool clock_runs = false;             // while they stand
  bool one_unit_moves = false;         // while the others stand: a halt, not a pause
  float late = 0.f;                    // the share whose movement the plugin has not written yet
  bool two_parts = false;              // the test frame is looked up in two parts
  bool least_once = false;             // Machine's
  uint32_t seed = 2397;
  bool horses = false;                 // a second part at the soldier's place, a little turned, in another pose
  bool twice = false;                  // every instance drawn twice
  float campaign = 0.f;                // Frame's
  bool cut = false;
  bool first = false;                  // no last frame at all
  bool gap = false;                    // the frame before the test frame had no table
  int cut_frame = -1;                  // a camera cut in an earlier frame
  float gain = 0.f;                    // from the fourth frame on, metres a second each second, from speed_before up to speed
};

constexpr uint32_t CROSSING = 1000000;

struct Score {
  // steady, gentle, jump, stop, new
  std::array<uint32_t, 5> drawn = {}, known = {}, wrong = {};
  uint32_t bones_wrong = 0;     // the right soldier, another one's bone row
  uint32_t shared = 0;          // records with takers whose rows differ
  uint32_t velocity_wrong = 0;  // the right record, but its velocity kept is not the soldier's
  std::array<uint32_t, COUNTS> counts = {};
  double Known(int group) const { return 100. * known[group] / (std::max)(1u, drawn[group]); }
  double Wrong(int group) const { return 100. * wrong[group] / (std::max)(1u, drawn[group]); }
  double Right(int group) const { return 100. * (known[group] - wrong[group]) / (std::max)(1u, drawn[group]); }
};

struct Play {
  Machine machine;
  std::array<Frame, 2> frames;
  uint32_t soldiers = 0;
  std::vector<uint32_t> group;   // by soldier: Score's
  std::vector<Place> velocities; // by soldier, the test frame's (metres a second)
  std::array<std::unordered_map<uint64_t, Place>, 2> stood;
};

void FillPages(Machine* machine, uint32_t parity, uint32_t rows, float time) {
  const uint32_t slots = ((rows + PAGE_ROWS - 1) / PAGE_ROWS);
  if (machine->pages == nullptr || machine->page_slots != slots) {
    machine->page_slots = slots;
    const D3D11_TEXTURE2D_DESC desc = {.Width = PAGE_WIDTH, .Height = PAGE_HEIGHT, .MipLevels = 1, .ArraySize = slots * 2, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    Check(device->CreateTexture2D(&desc, nullptr, machine->pages.ReleaseAndGetAddressOf()), "pages");
    const CD3D11_SHADER_RESOURCE_VIEW_DESC view(D3D11_SRV_DIMENSION_TEXTURE2DARRAY, desc.Format, 0, 1, 0, slots * 2);
    Check(device->CreateShaderResourceView(machine->pages.Get(), &view, machine->pages_view.ReleaseAndGetAddressOf()), "pages view");
  }
  std::vector<float> texels(size_t{PAGE_WIDTH} * PAGE_HEIGHT * 4);
  for (uint32_t slot = 0; slot < slots; ++slot) {
    for (uint32_t row = 0; row < PAGE_ROWS; ++row) {
      // Every bone row its own pose, unlike any other's: a rider's is not his horse's.
      std::minstd_rand phases((slot * PAGE_ROWS) + row + 1);
      std::array<float, 12> phase = {};
      for (float& value : phase) value = static_cast<float>(phases() % 6283u) * 0.001f;
      for (uint32_t texel = 0; texel < BONE_ROW; ++texel) {
        float* to = &texels[((size_t{row} * BONE_ROW) + texel) * 4];
        for (uint32_t c = 0; c < 4; ++c) {
          to[c] = (c == texel % 3 ? 1.f : 0.f) + (0.2f * std::sin(phase[(texel % 3 * 4) + c] + (0.5f * time)));
        }
      }
    }
    context->UpdateSubresource(machine->pages.Get(), (parity * slots) + slot, nullptr, texels.data(), PAGE_WIDTH * 16, 0);
  }
}

// Plays the case up to its test frame's hand-over. The random numbers are the case's own, so its planted faults see the
// same soldiers.
// `each`: called with every earlier frame's answers.
void Prepare(const Shaders& shaders, const Battle& battle, const Case& test, Play* play, const std::function<void(int, const Result&)>& each = {}) {
  std::mt19937 random(test.seed);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  std::normal_distribution<float> spread(0.f, 0.05f);
  const auto soldiers = static_cast<uint32_t>(battle.places.size());
  play->soldiers = soldiers;
  play->group.assign(soldiers, 0);
  play->velocities.assign(soldiers, Place{});
  std::vector<Place> before(soldiers, Place{});
  std::vector<uint8_t> gone(soldiers, 0);
  std::vector<uint8_t> late(soldiers, 0);
  std::unordered_map<uint32_t, float> unit_way;
  std::vector<float> ways(soldiers);
  for (uint32_t i = 0; i < soldiers; ++i) {
    const auto [unit, added] = unit_way.try_emplace(battle.units[i], 0.f);
    if (added) {
      unit->second = uniform(random) * 2.f * std::numbers::pi_v<float>;
      if (const auto against = unit_way.find(battle.units[i] - CROSSING); battle.units[i] >= CROSSING && against != unit_way.end()) {
        unit->second = against->second + std::numbers::pi_v<float>;
      }
    }
    // A crossing unit (Crossing) goes against the one it was made from.
    const float way = unit->second + spread(random);
    ways[i] = way;
    const float own = 1.f + spread(random);
    const float roll = uniform(random);
    const auto toward = [&](float speed, float turn = 0.f) { return Place{std::cos(way + turn) * speed * own, 0.f, std::sin(way + turn) * speed * own}; };
    play->velocities[i] = toward(test.speed, test.turn);
    before[i] = toward(test.speed_before < 0.f ? test.speed : test.speed_before);
    if (test.mixed) {
      if (roll < 0.33f) {
        play->velocities[i] = before[i] = Place{};
      } else if (roll < 0.38f) {
        play->velocities[i] = toward((std::min)(test.speed, 12.f * test.step));
        before[i] = Place{};
        play->group[i] = 1;
      } else if (roll < 0.43f) {
        before[i] = Place{};
        play->group[i] = 2;
      } else if (roll < 0.48f) {
        play->velocities[i] = Place{};
        play->group[i] = 3;
      }
    }
    if (uniform(random) < test.newcomers) play->group[i] = 4;
    gone[i] = uniform(random) < test.newcomers ? 1 : 0;
    if (uniform(random) < test.late) {
      play->group[i] = 4;
      late[i] = 1;
    }
  }
  const float scale = test.campaign != 0.f ? test.campaign : 1.f;
  std::vector<Place> places = battle.places;
  for (Place& place : places) {
    for (float& value : place) value *= scale;
  }
  const int frames = test.seen_frames + 1 + test.standing_frames;
  const uint32_t bone_rows = soldiers * (test.horses ? 2u : 1u);
  float gained = 0.f;
  for (int number = test.first ? frames - 1 : 0; number < frames; ++number) {
    const bool last = number == frames - 1;
    const bool stands = number >= test.seen_frames && !last;
    const float step = last ? test.step : ((stands && !test.clock_runs) ? 0.f : test.step_before);
    if (number > 0 && (!stands || test.one_unit_moves)) {
      for (uint32_t i = 0; i < soldiers; ++i) {
        if (stands && battle.units[i] != battle.units.back()) continue;
        const Place& velocity = (last || test.gain != 0.f) ? play->velocities[i] : before[i];
        const float share = (test.gain != 0.f) ? (std::min)((test.speed_before + gained) / test.speed, 1.f) : 1.f;
        for (size_t axis = 0; axis < 3; ++axis) places[i][axis] += velocity[axis] * share * step * scale;
      }
    }
    if (number >= 4) gained += test.gain * step;
    const uint32_t parity = play->machine.now ^ 1u;
    Frame& frame = play->frames[parity];
    frame = {.number = static_cast<uint32_t>(number + 1), .step = step, .campaign = test.campaign, .cut = (last && test.cut) || number == test.cut_frame};
    play->stood[parity].clear();
    const auto drawn = [&](uint32_t soldier) { return last ? gone[soldier] == 0 : (play->group[soldier] != 4 || late[soldier] != 0); };
    frame.instances.reserve(battle.drawn.size());
    std::unordered_map<uint32_t, uint32_t> parts_seen;
    for (int turn = 0; turn < ((test.horses || test.twice) ? 2 : 1); ++turn) {
      for (const Instance& source : battle.drawn) {
        if (!drawn(source.soldier)) continue;
        Instance instance = source;
        const bool horse = test.horses && turn == 1;
        instance.draw += static_cast<uint32_t>(turn) * 1000000u;
        instance.part = horse ? 1u : 0u;
        instance.mesh += horse ? 500000u : 0u;
        instance.bone_row = instance.soldier + (instance.part * soldiers);
        instance.rows = RowsAt(places[instance.soldier], ways[instance.soldier] + (horse ? 0.01f : 0.f) + (0.02f * static_cast<float>(last ? 1 : 0) * (std::hypot(play->velocities[instance.soldier][0], play->velocities[instance.soldier][2]) > 0.f ? 1.f : 0.f)));
        if (last && test.change != Case::NONE) {
          const uint32_t seen = parts_seen[instance.soldier]++;
          if (test.change == Case::ALL_PARTS || seen == 0) {
            instance.mesh += 1000000u;
            instance.draw += 10000000u;
          }
        }
        frame.instances.push_back(instance);
      }
    }
    std::ranges::stable_sort(frame.instances, {}, &Instance::draw);
    for (uint32_t i = 0; i < soldiers; ++i) {
      // A sprite is drawn too, but not by a record.
      if (drawn(i) || test.sprites) play->stood[parity][i] = places[i];
    }
    std::function<bool(const Instance&)> named;
    if (test.named != Case::NOBODY && !(test.gap && number == frames - 2)) {
      named = [&](const Instance& instance) { return test.named == Case::EVERYBODY || instance.soldier % 2 == 0; };
    }
    Pack(&frame, named, number > 0 ? &play->stood[parity ^ 1u] : nullptr, soldiers, parity * ((bone_rows + PAGE_ROWS - 1) / PAGE_ROWS));
    for (uint32_t i = 0; i < soldiers && last && !frame.moves.empty(); ++i) {
      if (late[i] != 0) frame.moves[i] = {};
    }
    FillPages(&play->machine, parity, bone_rows, static_cast<float>(number) * 0.1f);
    if (test.first) play->machine.past_blocks = 0;
    play->machine.Hand(frame);
    if (!last) {
      const Result result = play->machine.Run(shaders, frame, false);
      if (each) each(number, result);
    }
  }
}

Score Judge(const Case& test, const Play& play, const Result& result) {
  const Frame& now = play.frames[play.machine.now];
  const Frame& past = play.frames[play.machine.now ^ 1u];
  const float scale = test.campaign != 0.f ? test.campaign : 1.f;
  Score score = {.counts = result.counts};
  std::unordered_map<uint32_t, const Instance*> takers;
  std::unordered_set<uint32_t> shared;
  for (size_t i = 0; i < now.who.size(); ++i) {
    if (now.who[i] == nullptr) continue;
    const Instance& instance = *now.who[i];
    const uint32_t group = play.group[instance.soldier];
    ++score.drawn[group];
    const auto [rows, bones] = result.pasts[i];
    if (rows == 0) continue;
    ++score.known[group];
    bool right = rows != OPEN && bones != OPEN;
    if (right && (rows & MOVED) != 0) {
      right = (rows & ~MOVED) == instance.soldier && play.stood[play.machine.now ^ 1u].contains(instance.soldier) && bones == 0;
    } else if (right) {
      const Instance* before = (rows - 1 < past.who.size()) ? past.who[rows - 1] : nullptr;
      right = before != nullptr && before->soldier == instance.soldier && before->part == instance.part;
      const auto [taker, added] = takers.try_emplace(rows, &instance);
      if (!added && std::memcmp(taker->second->rows.data(), instance.rows.data(), 48) != 0) shared.insert(rows);
      const Instance* pose = (bones != 0 && bones - 1 < past.who.size()) ? past.who[bones - 1] : nullptr;
      if (right && (pose == nullptr || pose->bone_row != instance.bone_row)) ++score.bones_wrong;
    }
    if (!right) {
      ++score.wrong[group];
      continue;
    }
    if (now.step > 0.f && test.standing_frames == 0) {
      const auto velocity = std::bit_cast<std::array<float, 4>>(result.states[i * STATE_TEXELS]);
      const Place& truth = play.velocities[instance.soldier];
      const bool moves = truth[0] != 0.f || truth[2] != 0.f;  // one that stands keeps the velocity it had
      if (moves && std::hypot(velocity[0] - (truth[0] * scale), velocity[2] - (truth[2] * scale)) > 0.02f * scale / now.step) ++score.velocity_wrong;
    }
  }
  score.shared = static_cast<uint32_t>(shared.size());
  return score;
}

Score PlayCase(const Shaders& shaders, const Battle& battle, const Case& test, uint32_t listed_cap = OPEN) {
  Play play;
  play.machine.listed_cap = listed_cap;
  play.machine.least_once = test.least_once;
  Prepare(shaders, battle, test, &play);
  const Frame& frame = play.frames[play.machine.now];
  const auto half = static_cast<uint32_t>(frame.blocks.size() / 2);
  if (test.two_parts) {
    play.machine.Run(shaders, frame, false, 0, half);
  }
  const Result result = test.two_parts ? play.machine.Run(shaders, frame, false, half, static_cast<uint32_t>(frame.blocks.size()) - half)
                                       : play.machine.Run(shaders, frame, false);
  return Judge(test, play, result);
}

double WrongShare(const Score& score) {
  double wrong = 0.;
  double drawn = 0.;
  for (int group = 0; group < 5; ++group) {
    wrong += score.wrong[group];
    drawn += score.drawn[group];
  }
  return 100. * wrong / (std::max)(1., drawn);
}

void PrintScore(const Score& score) {
  constexpr std::array<const char*, 5> GROUPS = {"steady", "gentle", "jump", "stop", "new"};
  std::printf("   ");
  for (int group = 0; group < 5; ++group) {
    if (score.drawn[group] != 0) {
      std::printf(" %s %u known and right %.3f wrong %.3f %% |", GROUPS[group], score.drawn[group], score.Right(group), score.Wrong(group));
    }
  }
  std::printf(" bones wrong %u, shared %u, velocity wrong %u\n    counts:", score.bones_wrong, score.shared, score.velocity_wrong);
  for (uint32_t i = 0; i < COUNTS; ++i) {
    if (score.counts[i] != 0) std::printf(" %s %u", COUNT_NAMES[i], score.counts[i]);
  }
  std::printf("\n");
}

// The stop lines of the whole look-up at the stress battle's 173,725 instances, median milliseconds.
constexpr double LISTS_STOP = 0.6;
constexpr double ALL_STOP = 0.8;

int Price(const Battle& scene, int rounds) {
  int failed = 0;
  const Shaders shaders = Compile({});
  const std::array<Case, 10> cases = {{{.name = "by number", .speed = 4.f, .named = Case::EVERYBODY},
                                      {.name = "by place, 4 m/s at 60", .speed = 4.f, .mixed = true, .newcomers = 0.01f},
                                      {.name = "by place, 12 m/s at 20", .speed = 12.f, .step_before = .05f, .step = .05f, .mixed = true, .newcomers = 0.01f},
                                      {.name = "half by number", .speed = 4.f, .mixed = true, .newcomers = 0.01f, .named = Case::HALF},
                                      {.name = "by place, every mesh new", .speed = 12.f, .step_before = .05f, .step = .05f, .change = Case::ALL_PARTS},
                                      {.name = "by number, every mesh new", .speed = 4.f, .named = Case::EVERYBODY, .change = Case::ALL_PARTS},
                                      {.name = "by place, the first frame after a camera cut", .speed = 12.f, .step_before = .05f, .step = .05f, .seen_frames = 1},
                                      {.name = "by place, the second frame after it", .speed = 12.f, .step_before = .05f, .step = .05f, .seen_frames = 2},
                                      {.name = "by place, 12 m/s at 20, game speed 3", .speed = 12.f, .step_before = .15f, .step = .15f, .mixed = true, .newcomers = 0.01f, .seen_frames = 8},
                                      {.name = "by place, game speed 3 at 20, brakes to 6 m/s and every mesh new", .speed = 6.f, .step_before = .15f, .step = .15f, .speed_before = 12.f, .change = Case::ALL_PARTS, .seen_frames = 8}}};
  for (const Case& test : cases) {
    Play play;
    Prepare(shaders, scene, test, &play);
    const Frame& frame = play.frames[play.machine.now];
    const Result result = play.machine.Run(shaders, frame, false);
    std::array<std::vector<double>, STEPS + 1> ms;
    std::vector<double> lists;
    std::vector<double> all;
    play.machine.past_blocks = static_cast<uint32_t>(play.frames[play.machine.now ^ 1u].blocks.size());
    for (int round = 0; round < rounds + 3; ++round) {
      const Result timed = play.machine.Run(shaders, frame, true);
      if (round < 3) continue;
      double list_ms = timed.ms[0];
      double all_ms = 0.;
      for (size_t i = 0; i <= STEPS; ++i) {
        ms[i].push_back(timed.ms[i]);
        all_ms += timed.ms[i];
        if (i > 0 && StepAt(i - 1).lists) list_ms += timed.ms[i];
      }
      lists.push_back(list_ms);
      all.push_back(all_ms);
    }
    const bool good = Median(lists) <= LISTS_STOP && Median(all) <= ALL_STOP;
    failed += good ? 0 : 1;
    std::printf("\n%s PRICE %s: %zu instances\n  lists + clears %.3f ms (%.3f to %.3f), all %.3f ms (%.3f to %.3f)\n  clears %.3f", good ? "PASS" : "FAIL", test.name.c_str(), frame.instances.size(),
                Median(lists), std::ranges::min(lists), std::ranges::max(lists), Median(all), std::ranges::min(all), std::ranges::max(all), Median(ms[0]));
    for (size_t i = 0; i < STEPS; ++i) std::printf(", %s %.3f", StepAt(i).name, Median(ms[i + 1]));
    std::printf("\n");
    PrintScore(Judge(test, play, result));
  }
  return failed == 0 ? 0 : 1;
}

// Every unit once more, a step aside and the other way: two units of one kind through each other.
Battle Crossing(const Battle& battle) {
  Battle crossing = battle;
  crossing.name += ", crossing";
  const auto soldiers = static_cast<uint32_t>(battle.places.size());
  for (uint32_t i = 0; i < soldiers; ++i) {
    const Place& place = battle.places[i];
    crossing.places.push_back({place[0] + 0.4f, place[1], place[2] + 0.7f});
    crossing.units.push_back(battle.units[i] + CROSSING);
  }
  for (Instance instance : battle.drawn) {
    instance.soldier += soldiers;
    instance.draw += 100000;
    crossing.drawn.push_back(instance);
  }
  return crossing;
}

// Units of 16 x 10 in ranks, 60 m from each other: every step of a soldier fits his neighbours too. `loose`: how far each man
// may stand off his place.
Battle Ranks(float apart = 0.8f, float loose = 0.f) {
  Battle battle = {.name = std::format("ranks {} m apart{}", apart, loose != 0.f ? std::format(", loose by {} m", loose) : "")};
  std::mt19937 random(7);
  std::uniform_real_distribution<float> off(-1.f, 1.f);
  for (uint32_t unit = 0; unit < 225; ++unit) {
    for (uint32_t i = 0; i < 160; ++i) {
      battle.drawn.push_back({.draw = unit, .mesh = unit + 1, .material = 7, .soldier = static_cast<uint32_t>(battle.places.size())});
      battle.places.push_back({(static_cast<float>(unit % 15) * 60.f) + (static_cast<float>(i % 16) * apart) + (loose * off(random)), 0.f,
                               (static_cast<float>(unit / 15) * 60.f) + (static_cast<float>(i / 16) * apart) + (loose * off(random))});
      battle.units.push_back(unit);
    }
  }
  return battle;
}

// The scene's instances once more far away, cut to `count`: more instances than any recorded frame has.
Battle Larger(const Battle& battle, size_t count) {
  Battle larger = battle;
  larger.name += ", larger";
  const auto soldiers = static_cast<uint32_t>(battle.places.size());
  for (uint32_t i = 0; i < soldiers; ++i) {
    larger.places.push_back({battle.places[i][0] + 3000.f, battle.places[i][1], battle.places[i][2]});
    larger.units.push_back(battle.units[i] + CROSSING);
  }
  for (Instance instance : battle.drawn) {
    if (larger.drawn.size() == count) break;
    instance.soldier += soldiers;
    instance.draw += 100000;
    larger.drawn.push_back(instance);
  }
  return larger;
}

enum Fault {
  NO_FAULT, NO_PREDICTION, FURTHEST, SAME_MESH_ONLY, NEW_GOES_ON, NO_CLAIMS, PAUSE_FORGETS, HALT_KEEPS, OLD_STEP, STEADY_ONLY, SECOND_PART_CLEARS, NOT_CLEAR, SEEN_AS_STANDING, LEAST_MOVE, NO_GUESSES, ENDS_ALONE, REMIX, REMIX_WIDE, NOBODY_FASTER, YES_OR_NO, FAULTS
};
constexpr const char* DOUBTED = "const bool ahead_doubt = OtherWay(ahead_fit, way_fit, tie) < max(clear * ahead_fit.from, own) || !SeenWhole(ahead_fit, scale);";
const std::vector<Change> NEAREST_ALONE = {{"fit.from < limit && fit.next >= max(times * fit.from, tie);", "fit.from < PLACEMENT_REACH * PlacementScale(soldier_campaign);"},
                                           {DOUBTED, "const bool ahead_doubt = false;"}};
std::vector<Change> And(std::vector<Change> changes, const std::vector<Change>& more) {
  changes.insert(changes.end(), more.begin(), more.end());
  return changes;
}
// RTX Remix's rule as it stands (rtx_draw_call_tracker.cpp:264-330): the same mesh, buffer and material, the nearest within one distance of where it
// stood, however near the next one is; none: new.
const std::vector<Change> REMIX_ALONE = And(NEAREST_ALONE, {{"const float3 way = SoldierVelocity(state) * soldier_time_step;", "const float3 way = 0.f;"},
                                                            {"const bool seen = (state.w & (SOLDIER_PLACED | SOLDIER_STOOD)) == 0u;", "const bool seen = false;"},
                                                            {"if (from_ahead >= own && !SoldierPlaced(state)) continue;", ""},
                                                            {"const bool leads = fit < MOTION_OWN * scale;", "const bool leads = false;"},
                                                            {"Ask(PAST_ANY, id, rows, block);", "soldier_asks[id * 2u] = 0u;"}});
const std::array<std::pair<const char*, std::vector<Change>>, FAULTS> PLANTED = {{
    {"", {}},
    {"no prediction", {{"const float3 way = SoldierVelocity(state) * soldier_time_step;", "const float3 way = 0.f;"}}},
    {"the furthest within 0.5 m", And(NEAREST_ALONE, {{"if (fit.record == 0u || from < fit.from ||", "if (fit.record == 0u || from > fit.from ||"}})},
    {"the same mesh only", {{"Ask(PAST_ANY, id, rows, block);", "soldier_asks[id * 2u] = 0u;"}}},
    {"new goes on by place", {{"    Count(COUNT_NEW);\n", "    Count(COUNT_UNNAMED); soldier_pasts[id * 2u] = SOLDIER_OPEN; soldier_pasts[id * 2u + 1u] = SOLDIER_OPEN; return;\n"}}},
    {"no claims", {{"bool wins = taker == id;", "bool wins = true;"}}},
    {"a pause takes the velocity", {{"velocity = SoldierVelocity(state);", "velocity = moved ? SoldierVelocity(state) : 0.f;"}}},
    {"a halt keeps the velocity", {{"&& soldier_past_counts[COUNT_MOVED] != 0u;", "&& false;"}}},
    {"last frame's step", {{"SoldierVelocity(state) * soldier_time_step;", "SoldierVelocity(state) * 0.05f;"}}},
    {"steady steps only", {{"} else if (Clear(way_fit, own, clear, tie) && SeenWhole(way_fit, scale)) {", "} else if (false) {"}, {"} else if (step == PAST_STOOD &&", "} else if (false &&"}}},
    {"earlier claims forgotten", {{"if (walk == 0u && !same && soldier_taken_by[record] != SOLDIER_NOBODY) continue;", ""}, {"const uint taker = soldier_taken_by[asked - 1u];", "const uint taker = id;"}}},
    {"the nearest within 0.5 m, clear or not", NEAREST_ALONE},
    {"one only seen counts as standing (the rule before)", And(NEAREST_ALONE, {{"const bool seen = (state.w & (SOLDIER_PLACED | SOLDIER_STOOD)) == 0u;", "const bool seen = false;"}, {"if (from_ahead >= own && !SoldierPlaced(state)) continue;", ""}})},
    {"the guess that came the least way (the rigid path's)", {{"if (leads) Offer(record, past_place, PastBones(record), fit,", "if (leads) Offer(record, past_place, PastBones(record), move,"}, {"((led != 0u && lead.next == MOTION_FAR) ? (lead.record | SOLDIER_DOUBT) : 0u)", "lead.record"}}},
    {"no guesses", {{"const bool leads = fit < MOTION_OWN * scale;", "const bool leads = false;"}}},
    {"a long way seen at its ends alone, nothing doubted (the search before)", {
        {DOUBTED, "const bool ahead_doubt = false;"},
        {"const bool trusted = (ask & SOLDIER_DOUBT) == 0u ||", "const bool trusted = true ||"},
        {"const uint spans = SoldierSpans(length(way), SOLDIER_ANY_SPAN * scale, SOLDIER_ENTRIES);", "const uint spans = 1u;"},
        {"way * (((float)span + 0.5f) / (float)spans)", "way"},
        {"static const float SOLDIER_ANY_REACH = 0.4f;", "static const float SOLDIER_ANY_REACH = 0.5f;"},
        {"const uint spans = SoldierSpans(length(way), SOLDIER_SPAN * scale, SOLDIER_SPANS);", "const uint spans = 1u;"},
        {" && SeenWhole(way_fit, scale)", ""},
        {"&& OtherWay(near_fit, way_fit, tie) >= max(SOLDIER_CLEAR_NEAR * near_fit.from, own) && SeenWhole(near_fit, scale)", ""}}},
    {"NVIDIA (Remix): the nearest to where it stood, within 0.5 m", REMIX_ALONE},
    {"NVIDIA (Remix): the nearest to where it stood, within 2.5 m", And(REMIX_ALONE, {{"static const float PLACEMENT_REACH = 0.5f;", "static const float PLACEMENT_REACH = 2.5f;"}})},
    {"no guess faster than 18 m/s", {{"static const float SOLDIER_FASTEST = 45.f;", "static const float SOLDIER_FASTEST = 18.f;"}}},
    {"the map's scale sent as a yes", {{"asfloat(campaign)", "asfloat(1u)"}}},
}};

// The bars: how many of those that were drawn before must be known and right, how many of all may be wrong. A record has one
// taker or twins, its bone row is the soldier's own, and no walk was cut.
std::function<bool(const Score&)> Within(double known, double wrong) {
  return [=](const Score& score) {
    return score.Right(0) >= known && WrongShare(score) <= wrong && score.shared == 0 && score.counts[COUNT_CUT] == 0
           && score.bones_wrong <= score.drawn[0] * 0.005;
  };
}
bool AllOwn(const Score& score) {
  return Within(100., 0.)(score) && score.bones_wrong == 0 && score.known[4] == 0 && score.velocity_wrong == 0
         && score.Known(1) + score.Known(2) + score.Known(3) >= ((score.drawn[1] != 0) ? 300. : 0.);
}

struct Bars {
  std::array<Shaders, FAULTS> shaders;
  int failed = 0;
  int rows = 0;

  // One row: the case's score passes `pass`; with a planted fault it must not.
  void Row(const char* bar, const Battle& battle, const Case& test, const std::function<bool(const Score&)>& pass, Fault fault = NO_FAULT, uint32_t listed_cap = OPEN) {
    const Score score = PlayCase(shaders[fault], battle, test, listed_cap);
    const bool planted = fault != NO_FAULT || listed_cap != OPEN;
    const bool good = pass(score) != planted;
    failed += good ? 0 : 1;
    ++rows;
    std::printf("%s %-8s %s | %s%s%s\n", good ? "PASS" : "FAIL", bar, battle.name.c_str(), test.name.c_str(), planted ? " | CONTROL: " : "",
                fault != NO_FAULT ? PLANTED[fault].first : (listed_cap != OPEN ? "room for 65,536 records" : ""));
    PrintScore(score);
  }
  // A row whose every frame counts, the soldiers first seen in frame 0: at most `wrong` % wrong in each, `known` of them right in the last.
  void Frames(const char* bar, const Battle& battle, const Case& test, double known, Fault fault = NO_FAULT, bool judged = true, double wrong = 0.5) {
    Play play;
    std::vector<Score> scores;
    Prepare(shaders[fault], battle, test, &play, [&](int, const Result& result) { scores.push_back(Judge(test, play, result)); });
    scores.push_back(Judge(test, play, play.machine.Run(shaders[fault], play.frames[play.machine.now], false)));
    const bool pass = scores.back().Right(0) >= known && std::ranges::all_of(scores, Within(0., wrong));
    const bool good = pass != (fault != NO_FAULT);
    if (judged) {
      failed += good ? 0 : 1;
      ++rows;
    }
    std::printf("%s %-8s %s | %s%s%s\n    known and right / wrong %% by frame:", judged ? (good ? "PASS" : "FAIL") : "ONLY", bar, battle.name.c_str(), test.name.c_str(),
                fault != NO_FAULT ? " | CONTROL: " : "", PLANTED[fault].first);
    for (size_t frame = (std::max)(test.cut_frame, 0); frame < scores.size(); ++frame) {
      const size_t seen = frame - (std::max)(test.cut_frame, 0);
      if (seen <= 5 || seen == 10 || frame + 1 == scores.size()) std::printf(" %zu: %.2f / %.2f", seen, scores[frame].Right(0), WrongShare(scores[frame]));
    }
    std::printf("\n");
    if (judged && !good) {
      const auto worst = std::ranges::max_element(scores, {}, WrongShare);
      std::printf("    the worst frame, %zu: ", static_cast<size_t>(worst - scores.begin()));
      PrintScore(*worst);
    }
  }
  void Print(const Battle& battle, const Case& test, Fault fault = NO_FAULT) {
    std::printf("ONLY %s | %s %s\n", battle.name.c_str(), test.name.c_str(), PLANTED[fault].first);
    PrintScore(PlayCase(shaders[fault], battle, test));
  }
};

void Compile(Bars* bars) {
  std::array<std::future<Shaders>, FAULTS> compiled;
  for (size_t i = 0; i < FAULTS; ++i) compiled[i] = std::async(std::launch::async, [i] { return Compile(PLANTED[i].second); });
  for (size_t i = 0; i < FAULTS; ++i) bars->shaders[i] = compiled[i].get();
}

constexpr float FAST = 1.f / 20.f;

Case With(Case test, const std::string& more, const std::function<void(Case*)>& change) {
  test.name += more;
  change(&test);
  return test;
}

Case FirstSeen(const char* name, float speed, float step) {
  return {.name = name, .speed = speed, .step_before = step, .step = step, .seen_frames = 20};
}

// Ways longer than the men stand apart (game speed 3 below 60 fps), where a man may stand on his neighbour's way.
int PlayLong(const std::vector<Battle>& recorded) {
  constexpr double WRONG = 0.3;
  Bars bars;
  Compile(&bars);
  const Battle ranks = Ranks();
  const Battle& tight = recorded.front();
  const Case charge = FirstSeen("12 m/s, speed 3, 20 fps", 12.f, 0.15f);
  const auto brakes = [&](float speed) {
    return With(charge, std::format(", brakes to {} m/s in one frame", speed), [=](Case* to) {
      to->speed_before = 12.f;
      to->speed = speed;
    });
  };
  const auto new_meshes = [](const Case& test) { return With(test, ", every mesh new", [](Case* to) { to->change = Case::ALL_PARTS; }); };
  for (const Battle* battle : {&tight, &recorded.back(), &ranks}) {
    for (const float speed : {10.f, 6.f, 3.f, 0.f}) {
      bars.Row("B-LONG", *battle, brakes(speed), Within(0., WRONG));
      bars.Row("B-LONG", *battle, new_meshes(brakes(speed)), Within(0., WRONG));
    }
    for (const float turn : {0.1f, 0.3f, 0.6f}) {
      bars.Row("B-LONG", *battle, With(brakes(6.f), std::format(", turning by {}", turn), [=](Case* to) { to->turn = turn; }), Within(0., WRONG));
    }
    bars.Row("B-LONG", *battle, With(FirstSeen("men at 4.5 m/s, speed 3, 20 fps", 4.5f, 0.15f), ", brake to 1.5 m/s", [](Case* to) {
      to->speed_before = 4.5f;
      to->speed = 1.5f;
    }), Within(0., WRONG));
    bars.Row("B-LONG", *battle, brakes(6.f), Within(0., WRONG), ENDS_ALONE);
    bars.Frames("B-LONG", *battle, charge, 0., NO_FAULT, true, WRONG);
    bars.Frames("B-LONG", *battle, FirstSeen("12 m/s, speed 3, 30 fps", 12.f, 0.1f), 0., NO_FAULT, true, WRONG);
    bars.Frames("B-LONG", *battle, FirstSeen("12 m/s, speed 3, 60 fps", 12.f, 0.05f), 0., NO_FAULT, true, WRONG);
    for (const float gain : {4.f, 8.f}) {
      for (const float step : {0.05f, 0.15f}) {
        bars.Frames("B-LONG", *battle, With(FirstSeen("from 1.5 to 12 m/s", 12.f, step), std::format(" by {} m/s2, {} s a frame", gain, step), [=](Case* to) {
          to->speed_before = 1.5f;
          to->gain = gain;
        }), 0., NO_FAULT, true, WRONG);
      }
    }
  }
  bars.Frames("B-LONG", ranks, charge, 0., ENDS_ALONE, true, WRONG);
  bars.Frames("B-LONG", ranks, FirstSeen("men at 4.5 m/s, speed 3, 20 fps", 4.5f, 0.15f), 0., NO_FAULT, true, WRONG);
  for (const float apart : {1.8f, 2.f}) {
    bars.Frames("B-LONG", Ranks(apart), charge, 0., NO_FAULT, true, WRONG);
    bars.Row("B-LONG", Ranks(apart), brakes(6.f), Within(0., WRONG));
  }
  std::printf("%d rows, %d failed\n", bars.rows, bars.failed);
  return bars.failed == 0 ? 0 : 1;
}

// How the way without numbers begins: soldiers it has never seen.
int PlayCold(const std::vector<Battle>& recorded) {
  Bars bars;
  Compile(&bars);
  const Battle lattice = Ranks();
  const Case charge = {.name = "first seen at 12 m/s, 20 fps (0.6 m a frame)", .speed = 12.f, .step_before = FAST, .step = FAST, .seen_frames = 20};
  const Case smooth = {.name = "first seen at 12 m/s, 60 fps", .speed = 12.f, .seen_frames = 20};
  const Case walk = {.name = "first seen at 1.5 m/s, 60 fps", .speed = 1.5f, .seen_frames = 20};
  const Case cut = With(charge, ", a camera cut in the charge", [](Case* to) {
    to->cut_frame = 5;
    to->seen_frames = 25;
  });
  for (const Battle& battle : recorded) {
    for (const Case& test : {charge, smooth, walk, cut}) bars.Frames("B-COLD", battle, test, 99.);
  }
  const Battle& tight = recorded.front();
  bars.Frames("B-COLD", lattice, charge, 90.);
  bars.Frames("B-COLD", lattice, walk, 0.);
  bars.Frames("B-COLD", tight, charge, 99., SEEN_AS_STANDING);
  bars.Frames("B-COLD", tight, charge, 99., NO_GUESSES);
  bars.Frames("B-COLD", lattice, charge, 90., LEAST_MOVE);
  const Case men = FirstSeen("men first seen at 4.5 m/s, game speed 3, 20 fps", 4.5f, 0.15f);
  for (const Fault rule : {REMIX, REMIX_WIDE}) {
    bars.Frames("B-COLD", lattice, men, 90., rule);
    bars.Frames("remix", tight, charge, 0., rule, false);
    bars.Frames("remix", tight, smooth, 0., rule, false);
  }
  // Perfectly straight ranks: how long nobody can tell a man's step from one onto his neighbour's place. Told, not judged; `NOBODY_FASTER`: what the
  // game's clock could give, should it follow the speed button.
  for (const float loose : {0.f, 0.05f, 0.1f}) {
    const Battle ranks = Ranks(0.8f, loose);
    for (const Case& test : {FirstSeen("walk 1.5 m/s, 30 fps", 1.5f, 1.f / 30.f), FirstSeen("run 4.5 m/s, 30 fps", 4.5f, 1.f / 30.f), FirstSeen("run 4.5 m/s, 60 fps", 4.5f, 1.f / 60.f)}) {
      bars.Frames("ranks", ranks, test, 0., NO_FAULT, false);
      if (loose == 0.f) bars.Frames("ranks", ranks, test, 0., NOBODY_FASTER, false);
    }
  }
  std::printf("%d rows, %d failed\n", bars.rows, bars.failed);
  return bars.failed == 0 ? 0 : 1;
}

int PlayBars(const Battle& scene, const std::vector<Battle>& recorded) {
  Bars bars;
  Compile(&bars);
  const Case walk = {.name = "by place, walk 1.5 m/s at 60", .speed = 1.5f, .mixed = true};
  const Case run = {.name = "by place, run 4 m/s at 20", .speed = 4.f, .step_before = FAST, .step = FAST, .mixed = true};
  const Case charge = {.name = "by place, charge 12 m/s at 20", .speed = 12.f, .step_before = FAST, .step = FAST};
  const auto numbered = [&](const Case& test) { return With(test, ", numbers", [](Case* to) { to->named = Case::EVERYBODY; }); };
  const auto new_meshes = [&](const Case& test) { return With(test, ", every mesh new", [](Case* to) { to->change = Case::ALL_PARTS; }); };

  std::vector<const Battle*> battles = {&scene};
  for (const Battle& battle : recorded) battles.push_back(&battle);
  for (const Battle* battle : battles) {
    bars.Row("B-OWN", *battle, walk, Within(99., 0.32));
    bars.Row("B-OWN", *battle, run, Within(99., 0.32));
    bars.Row("B-OWN", *battle, numbered(run), AllOwn);
    bars.Row("B-OWN", *battle, charge, Within(99., 0.32));
    // A soldier still unknown (first seen three frames ago) can not be found under another mesh: judged for wrong ones, how many are known is told.
    bars.Row("B-CHANGE", *battle, new_meshes(charge), Within(0., 0.5));
    bars.Row("B-CHANGE", *battle, With(new_meshes(charge), ", seen for 8 frames", [](Case* to) { to->seen_frames = 8; }), Within(99.9, 0.5));
  }
  const Battle& tight = recorded.front();
  bars.Row("B-OWN", tight, charge, Within(99., 0.32), NO_PREDICTION);
  bars.Row("B-OWN", recorded.back(), run, Within(99., 0.32), FURTHEST);
  bars.Row("B-CHANGE", scene, numbered(new_meshes(charge)), AllOwn);
  bars.Row("B-CHANGE", tight, new_meshes(charge), Within(99., 0.5), SAME_MESH_ONLY);

  const auto few_new = [](const Score& score) { return Within(99., 0.5)(score) && score.Known(4) <= 2.; };
  const Case fresh = With(charge, ", 1 % new, 1 % gone", [](Case* to) { to->newcomers = 0.01f; });
  const Case late = With(numbered(fresh), ", movement late for 5 %", [](Case* to) { to->late = 0.05f; });
  for (const Battle* battle : battles) {
    bars.Row("B-NEW", *battle, fresh, few_new);
    bars.Row("B-NEW", *battle, numbered(fresh), AllOwn);
  }
  bars.Row("B-NEW", tight, late, [](const Score& score) { return AllOwn(score) && score.counts[COUNT_LATE] > 0; });
  bars.Row("B-NEW", tight, late, AllOwn, NEW_GOES_ON);

  for (const Battle& battle : recorded) {
    for (const bool clock : {false, true}) {
      const Case pause = With(charge, clock ? ", after a pause whose clock runs" : ", after a pause", [=](Case* to) {
        to->standing_frames = 3;
        to->clock_runs = clock;
      });
      bars.Row("B-PAUSE", battle, pause, Within(99., 0.5));
      if (&battle == &tight) bars.Row("B-PAUSE", battle, pause, Within(99., 0.5), PAUSE_FORGETS);
    }
    for (const auto& [way, turn] : {std::pair{"on", 0.f}, std::pair{"sideways", 0.5f * std::numbers::pi_v<float>}, std::pair{"back", std::numbers::pi_v<float>}}) {
      for (const bool all : {false, true}) {
        const Case halt = With(charge, all ? ", EVERYBODY stands, then walk " : ", stand while a unit moves, then walk ", [=](Case* to) {
          to->name += way;
          to->standing_frames = 3;
          to->clock_runs = true;
          to->one_unit_moves = !all;
          to->speed_before = 12.f;
          to->speed = 1.5f;
          to->turn = turn;
        });
        bars.Row("B-HALT", battle, halt, Within(all ? 0. : 99., 0.5));
        // On and sideways the way without numbers finds him near where he stood, whatever velocity he kept.
        if (&battle == &tight && !all && turn == std::numbers::pi_v<float>) bars.Row("B-HALT", battle, halt, Within(99., 0.5), HALT_KEEPS);
      }
    }
    const Case faster = With(charge, ", speed 1 to 3", [](Case* to) { to->step = 0.15f; });
    bars.Row("B-FAST", battle, faster, Within(99., 0.5));
    bars.Row("B-FAST", battle, With(charge, ", speed 3 to 1 at 60 fps", [](Case* to) { to->step = 1.f / 60.f; }), Within(99., 0.5));
    bars.Row("B-FAST", battle, With(charge, ", one frame of 100 ms", [](Case* to) {
      to->step_before = 1.f / 60.f;
      to->step = 0.1f;
    }), Within(99., 0.5));
    if (&battle == &tight) bars.Row("B-FAST", battle, faster, Within(99., 0.5), OLD_STEP);
    // Known since 8 frames: the design's floor.
    const Case seen = With(charge, ", seen for 8 frames", [](Case* to) { to->seen_frames = 8; });
    bars.Row("B-OWN", battle, seen, Within(99.9, 0.32));
    for (const bool clock : {false, true}) {
      bars.Row("B-PAUSE", battle, With(seen, clock ? ", a pause whose clock runs" : ", a pause", [=](Case* to) {
        to->standing_frames = 3;
        to->clock_runs = clock;
      }), Within(99.9, 0.5));
    }
    bars.Row("B-FAST", battle, With(seen, ", speed 1 to 3", [](Case* to) { to->step = 0.15f; }), Within(99.9, 0.5));
    bars.Row("B-FAST", battle, With(seen, ", speed 3 to 1 at 60 fps", [](Case* to) { to->step = 1.f / 60.f; }), Within(99.9, 0.5));

    // A whole unit slows down within one frame.
    for (const float speed : {10.f, 6.f, 3.f}) {
      const Case brake = With(charge, std::format(", brakes to {} m/s in one frame", speed), [=](Case* to) {
        to->speed_before = 12.f;
        to->speed = speed;
      });
      bars.Row("B-BRAKE", battle, brake, Within(90., 0.5));
      bars.Row("B-BRAKE", battle, new_meshes(brake), Within(90., 0.5));
      if (&battle == &tight && speed == 6.f) {
        bars.Row("B-BRAKE", battle, brake, Within(90., 0.5), STEADY_ONLY);
        bars.Row("B-BRAKE", battle, new_meshes(brake), Within(90., 0.5), NOT_CLEAR);
      }
    }
  }

  const Case two_parts = With(fresh, ", looked up in two parts", [](Case* to) { to->two_parts = true; });
  // One taker a record, whatever part he is in. Who is found by place is only printed: the first part can not know that a
  // record's own soldier is still to come.
  const auto one_taker = [](const Score& score) { return score.shared == 0 && score.counts[COUNT_CUT] == 0; };
  bars.Row("B-ONE", tight, two_parts, one_taker);
  bars.Row("B-ONE", scene, two_parts, one_taker);
  bars.Row("B-ONE", scene, With(numbered(fresh), ", one mesh new, two parts", [](Case* to) {
    to->change = Case::ONE_PART;
    to->two_parts = true;
  }), AllOwn);
  const Battle crowded = Crossing(tight);
  const Case brake_two_parts = With(charge, ", brakes to a quarter, looked up in two parts", [](Case* to) {
    to->speed_before = 12.f;
    to->speed = 3.f;
    to->two_parts = true;
  });
  bars.Row("B-ONE", crowded, brake_two_parts, one_taker);
  bars.Row("B-ONE", crowded, brake_two_parts, one_taker, SECOND_PART_CLEARS);
  bars.Row("B-ONE", crowded, brake_two_parts, one_taker, NO_CLAIMS);
  // The least distances of a first part that got nothing keep nobody of the second from his record: more are known than with
  // them left standing. Men who brake and turn round: many ask in vain (straight on, nobody does).
  const auto known = [](const Score& score) { return std::accumulate(score.known.begin(), score.known.end(), 0u); };
  const Case turn_two_parts = With(brake_two_parts, ", turned round", [](Case* to) { to->turn = std::numbers::pi_v<float>; });
  const uint32_t least_left = known(PlayCase(bars.shaders[NO_FAULT], crowded, With(turn_two_parts, "", [](Case* to) { to->least_once = true; })));
  std::printf("     known in two parts with the first one's least distances left standing: %u\n", least_left);
  bars.Row("B-ONE", crowded, turn_two_parts, [&](const Score& score) { return one_taker(score) && known(score) > least_left; });

  const Battle larger = Larger(scene, 300000);
  bars.Row("B-ALL", scene, run, [&](const Score& score) { return Within(99., 0.32)(score) && std::accumulate(score.drawn.begin(), score.drawn.end(), 0u) == 173725; });
  bars.Row("B-ALL", larger, run, Within(99., 0.32));
  bars.Row("B-ALL", scene, run, Within(99., 0.32), NO_FAULT, 65536);

  bars.Row("rows", scene, With(fresh, ", half in the table", [](Case* to) { to->named = Case::HALF; }), few_new);
  bars.Row("rows", scene, With(charge, ", one mesh new", [](Case* to) { to->change = Case::ONE_PART; }), Within(99., 0.5));
  bars.Row("rows", scene, With(numbered(charge), ", one mesh new", [](Case* to) { to->change = Case::ONE_PART; }), AllOwn);
  bars.Row("rows", tight, With(numbered(fresh), ", the new ones were sprites", [](Case* to) { to->sprites = true; }),
           [](const Score& score) { return Within(100., 0.)(score) && score.Known(4) == 100. && score.counts[COUNT_SPRITE] == score.drawn[4]; });
  const Case horses = With(charge, ", on horses", [](Case* to) { to->horses = true; });
  bars.Row("rows", tight, horses, Within(99., 0.5));
  bars.Row("rows", tight, numbered(horses), AllOwn);
  bars.Row("rows", tight, new_meshes(numbered(horses)), AllOwn);
  bars.Row("rows", tight, new_meshes(horses), Within(99., 0.5));
  bars.Row("rows", tight, With(charge, ", everything drawn twice", [](Case* to) { to->twice = true; }), Within(99., 0.5));
  const Case small_world = With(charge, ", campaign, 0.1 units a metre", [](Case* to) { to->campaign = 0.1f; });
  bars.Row("rows", tight, small_world, Within(99., 0.5));
  bars.Row("rows", tight, small_world, Within(99., 0.5), YES_OR_NO);
  bars.Row("rows", tight, With(charge, ", campaign, 0.04 units a metre", [](Case* to) { to->campaign = 0.04f; }), Within(99., 0.5));
  bars.Row("rows", tight, With(charge, ", campaign, figures at life size", [](Case* to) { to->campaign = 1.f; }), Within(99., 0.5));
  bars.Row("rows", tight, With(charge, ", a camera cut", [](Case* to) { to->cut = true; }), [](const Score& score) { return score.known[0] == 0; });
  bars.Row("rows", tight, With(charge, ", the first frame", [](Case* to) { to->first = true; }), [](const Score& score) { return score.known[0] == 0; });
  bars.Row("rows", tight, With(numbered(charge), ", no table the frame before", [](Case* to) { to->gap = true; }),
           [](const Score& score) { return Within(100., 0.)(score) && score.counts[COUNT_SPRITE] == score.drawn[0]; });

  // B-NEW's by place again with other soldiers new: its 2 % are 5 or 6 of them on the smallest battle.
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    bars.Print(tight, With(fresh, ", other new ones", [=](Case* to) { to->seed = seed; }));
  }
  // What the search by place can not do, told and not judged (the check's S2).
  for (const Battle& battle : recorded) {
    const Battle crossing = Crossing(battle);
    bars.Print(crossing, charge);
    bars.Print(crossing, With(charge, ", brakes to a quarter", [](Case* to) {
      to->speed_before = 12.f;
      to->speed = 3.f;
    }));
    bars.Print(battle, With(charge, ", speeds up from 6 m/s in one frame", [](Case* to) { to->speed_before = 6.f; }));
    bars.Print(battle, charge, NO_PREDICTION);
  }
  std::printf("%d rows, %d failed\n", bars.rows, bars.failed);
  return bars.failed == 0 ? 0 : 1;
}

int RunTest(const std::string& scene_path, const std::string& places_paths, const std::string& part, int rounds) {
  const Battle scene = ReadScene(scene_path);
  std::printf("%zu instances, %zu soldiers\n", scene.drawn.size(), scene.places.size());
  if (part == "price") return Price(scene, rounds);
  std::vector<Battle> recorded;
  for (size_t at = 0; at < places_paths.size();) {
    const size_t end = (std::min)(places_paths.find(',', at), places_paths.size());
    recorded.push_back(ReadPlaces(places_paths.substr(at, end - at)));
    at = end + 1;
  }
  if (part == "long") return PlayLong(recorded);
  return (part == "cold") ? PlayCold(recorded) : PlayBars(scene, recorded);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("soldier_past.exe <twattila folder> <scene.bin> <places.bin,...> price|bars|cold|long [rounds]\n");
    return 2;
  }
  shader_folder = argv[1];
  // The whole run's limit: it takes 2 to 3 minutes.
  std::thread([] {
    std::this_thread::sleep_for(std::chrono::minutes(8));
    std::printf("the run's limit of 8 minutes is reached\n");
    std::_Exit(3);
  }).detach();
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3D11DeviceContext> base;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  const bool debug = GetEnvironmentVariableA("RENODX_TW_TEST_DEBUG", nullptr, 0) != 0;
  Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, debug ? UINT{D3D11_CREATE_DEVICE_DEBUG} : 0u, &level, 1, D3D11_SDK_VERSION, &device,
                          nullptr, &base),
        "device");
  Check(base.As(&context), "context 1");
  return RunTest(argv[2], argv[3], argv[4], argc > 5 ? std::atoi(argv[5]) : 20);
}
