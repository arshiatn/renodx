/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldiers' records (soldier_motion.hpp TakeRecords, R-2397) on the card. B-ALL: the stress battle's 173,725 instances in the first frame, in draws
// of every size, streamed out by a point an instance as the add-on does: none lost while the buffer grows inside the frame, every draw's first record
// the one it reads at b10 by offset, every block's start a multiple of 64; last frame's records whole beside this frame's; without D3D11.1's offsets
// one buffer a draw says the same. B-PAGE (TakePage): what a draw's slot holds at the frame's end is what its page held at the draw, this frame's and last
// frame's, with 1, 2 and 3 packs a frame, pages that rest for frames, more pages than there is room, and pages of another size (from the 2nd frame on). B-HOLD (Draw, TakeMeshBuffer, TakeMeshView): the
// game lets go of a draw's buffers: they live, whole, while the draw or a view used lately holds them, then they are gone. B-MESH (HookMeshBuffers): the
// game's meshes readable whatever device came last, nothing else changed; unhooked, the slot as before.
// B-PAIRS (NumberShaders): a version for each set of parts, on a thread pool's thread and on a single-threaded device (at most 8 a frame); until one is made,
// and where one is refused, the untrimmed one; each made once.
// A control's exe (run.ps1) has one line of the header changed and must fail.

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "src/games/twattila/soldier_motion.hpp"
#include "test/part_names.hpp"
#include "test/tw_device.hpp"

using Microsoft::WRL::ComPtr;
namespace sm = twattila::soldier_motion;

static void Require(bool good, const char* what) {
  if (!good) throw std::runtime_error(what);
}

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static ComPtr<ID3D11Device> MakeDevice(ComPtr<ID3D11DeviceContext>* immediate, UINT flags = 0) {
  const auto adapter = tw_test::Adapter();
  Require(adapter != nullptr, "no adapter");
  ComPtr<ID3D11Device> made;
  Require(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &made, nullptr, immediate->ReleaseAndGetAddressOf())), "no device");
  return made;
}

// A buffer's words as they are now.
static std::vector<uint32_t> Words(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)), "staging");
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
  std::vector<uint32_t> words(desc.ByteWidth / 4);
  std::memcpy(words.data(), mapped.pData, words.size() * 4);
  context->Unmap(staging.Get(), 0);
  return words;
}

static bool TestPages() {
  constexpr UINT WIDTH = 768;
  constexpr UINT HEIGHT = 512;
  constexpr uint64_t FRAMES = 60;
  constexpr size_t PAGES = 24;
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::vector<ComPtr<ID3D11Texture2D>> textures(PAGES);
  std::vector<float> holds(PAGES, 0.f);
  for (auto& texture : textures) Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)), "a page");
  const D3D11_TEXTURE2D_DESC staging_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, &staging)), "staging");
  sm::BonePages pages;
  float next = 1.f;
  size_t packs = 0;
  // The game's pack: the first and the last row, enough to tell one from another.
  const auto pack = [&](size_t page) {
    holds[page] = next++;
    ++packs;
    const std::vector<std::array<float, 4>> row(WIDTH, {holds[page], static_cast<float>(page), 0.f, 1.f});
    for (const UINT line : {0u, HEIGHT - 1}) {
      const D3D11_BOX box = {.left = 0, .top = line, .front = 0, .right = WIDTH, .bottom = line + 1, .back = 1};
      context->UpdateSubresource(textures[page].Get(), 0, &box, row.data(), WIDTH * 16, 0);
    }
    sm::NotePageWritten(textures[page].Get(), &pages);
  };
  struct Read {
    UINT slot = 0;
    float holds = 0.f;
  };
  std::vector<Read> now;
  std::vector<Read> before;
  size_t refused = 0;
  size_t wrong = 0;
  size_t checked = 0;
  const auto draw = [&](uint64_t frame, size_t page) {
    UINT slot = 0;
    if (FAILED(sm::TakePage(device.Get(), context.Get(), frame, textures[page].Get(), desc.Format, &pages, &slot))) {
      ++refused;
      return;
    }
    now.push_back({.slot = slot, .holds = holds[page]});
  };
  for (size_t page = 0; page < PAGES; ++page) pack(page);
  for (uint64_t frame = 100; frame < 100 + FRAMES; ++frame) {
    before = std::exchange(now, {});
    // 0 to 3 packs of the pages 0 to 3, each drawn after each pack; the others: one drawn every fifth frame and written two frames before, one never written,
    // and for a while all of them in every frame.
    const uint64_t packs_now = frame % 4;
    for (uint64_t time = 0; time < std::max<uint64_t>(packs_now, 1); ++time) {
      for (size_t page = 0; page < 4; ++page) {
        if (packs_now != 0) pack(page);
      }
      for (size_t page = 0; page < 4; ++page) draw(frame, page);
      draw(frame, 0);
    }
    if (frame % 5 == 3) pack(4);
    if (frame % 5 == 0) draw(frame, 4);
    draw(frame, 5);
    if (frame >= 130 && frame < 140) {
      for (size_t page = 6; page < PAGES; ++page) {
        pack(page);
        draw(frame, page);
      }
    }
    for (const auto* reads : {&now, &before}) {
      for (const auto& read : *reads) {
        const D3D11_BOX box = {.left = WIDTH - 1, .top = HEIGHT - 1, .front = 0, .right = WIDTH, .bottom = HEIGHT, .back = 1};
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, pages.copies.Get(), read.slot, &box);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
        wrong += (*static_cast<const float*>(mapped.pData) != read.holds ? 1u : 0u);
        context->Unmap(staging.Get(), 0);
        ++checked;
      }
    }
  }
  const size_t known = pages.pages.size();
  const UINT copies = pages.copied;
  const size_t slots = pages.free_from.size();
  // Pages of another size: refused while a draw of this or the last frame names the ones there are, then theirs; and back.
  D3D11_TEXTURE2D_DESC small_desc = desc;
  small_desc.Height = 64;
  const std::vector<std::array<float, 4>> small_texels(size_t{WIDTH} * 64, {-1.f, 0.f, 0.f, 1.f});
  const D3D11_SUBRESOURCE_DATA small_data = {.pSysMem = small_texels.data(), .SysMemPitch = WIDTH * 16};
  ComPtr<ID3D11Texture2D> small_page;
  Require(SUCCEEDED(device->CreateTexture2D(&small_desc, &small_data, &small_page)), "a small page");
  const auto taken = [&](uint64_t frame, ID3D11Texture2D* page, float value) {
    UINT slot = 0;
    if (FAILED(sm::TakePage(device.Get(), context.Get(), frame, page, desc.Format, &pages, &slot))) return false;
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, pages.copies.Get(), slot, nullptr);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
    const bool right = *static_cast<const float*>(mapped.pData) == value;
    context->Unmap(staging.Get(), 0);
    return right;
  };
  constexpr uint64_t AFTER = 100 + FRAMES;
  const bool sizes = !taken(AFTER, small_page.Get(), -1.f) && taken(AFTER + 1, small_page.Get(), -1.f) && !taken(AFTER + 2, textures[0].Get(), holds[0])
                     && taken(AFTER + 3, textures[0].Get(), holds[0]) && taken(AFTER + 3, textures[1].Get(), holds[1]);
  const bool good = refused == 0 && wrong == 0 && checked != 0 && known == 6 && copies <= packs + PAGES && sizes;
  std::printf("%s: B-PAGE %zu packs of %zu pages in %llu frames: %u copies, %zu draws refused, %zu of %zu draws' bones wrong; %zu slots (made larger %u times), %zu pages known at the end; pages of another size %s\n",
              (good ? "PASS" : "FAIL"), packs, PAGES, static_cast<unsigned long long>(FRAMES), copies, refused, wrong, checked, slots, pages.grown, known, (sizes ? "yes" : "NO"));
  return good;
}

// A draw's buffer, held or (a control) not.
static ID3D11Buffer* Raw(const ComPtr<ID3D11Buffer>& buffer) { return buffer.Get(); }
[[maybe_unused]] static ID3D11Buffer* Raw(ID3D11Buffer* buffer) { return buffer; }

// Tells when what it is attached to is gone.
struct Witness final : IUnknown {
  explicit Witness(int* alive) : alive(alive) { ++*alive; }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --references;
    if (left == 0) {
      --*alive;
      delete this;
    }
    return left;
  }
  int* alive;
  ULONG references = 0;
};

static void Settle() {
  context->ClearState();
  context->Flush();
  ComPtr<ID3D11Query> done;
  constexpr D3D11_QUERY_DESC DESC = {.Query = D3D11_QUERY_EVENT};
  Require(SUCCEEDED(device->CreateQuery(&DESC, &done)), "a query");
  context->End(done.Get());
  while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) {}
  context->Flush();
}

static bool TestHold() {
  int alive = 0;
  const auto make = [&](UINT bind, D3D11_USAGE usage, const std::vector<uint32_t>& words) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(words.size() * 4), .Usage = usage, .BindFlags = bind,
                                    .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? static_cast<UINT>(D3D11_CPU_ACCESS_WRITE) : 0u)};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = words.data()};
    ComPtr<ID3D11Buffer> buffer;
    Require(SUCCEEDED(device->CreateBuffer(&desc, &data, &buffer)), "a mesh buffer");
    constexpr GUID NAME = {0x5d2c7a10, 0x3b1e, 0x4c57, {0x9a, 0x11, 0x20, 0x26, 0x12, 0x22, 0x23, 0x97}};
    Require(SUCCEEDED(buffer->SetPrivateDataInterface(NAME, new Witness(&alive))), "the witness");
    return buffer;
  };
  std::vector<uint32_t> indices(3000);
  std::vector<uint32_t> vertices(7000);
  for (uint32_t word = 0; word < indices.size(); ++word) indices[word] = word * 7u;
  for (uint32_t word = 0; word < vertices.size(); ++word) vertices[word] = word * 13u + 5u;
  UINT copied = 0;
  sm::MeshCopies copies;
  sm::MeshViews views;
  ID3D11ShaderResourceView* view = nullptr;
  bool held = false;
  bool whole = false;
  {
    std::optional<sm::Draw> draw = sm::Draw{};
    {
      const auto index_buffer = make(D3D11_BIND_INDEX_BUFFER | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE, indices);
      const auto vertex_buffer = make(D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, vertices);
      ComPtr<ID3D11Buffer> readable;
      Require(SUCCEEDED(sm::TakeMeshBuffer(device.Get(), context.Get(), 1, index_buffer.Get(), &copies, &readable, &copied)) && readable == index_buffer, "the index buffer itself");
      draw->index_buffer = readable.Get();
      Require(SUCCEEDED(sm::TakeMeshBuffer(device.Get(), context.Get(), 1, vertex_buffer.Get(), &copies, &readable, &copied)) && readable == vertex_buffer, "the vertex buffer itself");
      draw->vertex_buffer = readable.Get();
    }
    Settle();
    held = alive == 2;
    if (held) {
      Require(SUCCEEDED(sm::TakeMeshView(device.Get(), 10, draw->index_buffer.Get(), DXGI_FORMAT_R16_UINT, &views, &view)), "the indices' view");
      Require(SUCCEEDED(sm::TakeMeshView(device.Get(), 10, Raw(draw->vertex_buffer), DXGI_FORMAT_R32_UINT, &views, &view)), "the vertices' view");
      whole = Words(draw->index_buffer.Get()) == indices && Words(Raw(draw->vertex_buffer)) == vertices;
    }
    draw.reset();
  }
  sm::ReleaseMeshViews(10 + sm::MESH_KEPT_FRAMES, &views);
  Settle();
  const int by_views = alive;
  sm::ReleaseMeshViews(11 + sm::MESH_KEPT_FRAMES, &views);
  Settle();
  const int left = alive;
  // One the passes can not read: copied as it is at the draw.
  // Readable itself (HookMeshBuffers' `raw_vertices`): it is written on before the passes read it.
  const auto dynamic = make(D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DYNAMIC, vertices);
  ComPtr<ID3D11Buffer> copy;
  Require(SUCCEEDED(sm::TakeMeshBuffer(device.Get(), context.Get(), 1, dynamic.Get(), &copies, &copy, &copied)), "the copy");
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(dynamic.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)), "map");
  std::memset(mapped.pData, 0, vertices.size() * 4);
  context->Unmap(dynamic.Get(), 0);
  const bool copy_whole = copied == 1 && copy != dynamic && Words(copy.Get()) == vertices;
  // One made before the hook: one copy a frame for all its draws, a dynamic one's again at every draw.
  const auto early = make(D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT, vertices);
  std::vector<ComPtr<ID3D11Buffer>> taken;
  const auto take = [&](uint64_t frame, ID3D11Buffer* buffer) {
    Require(SUCCEEDED(sm::TakeMeshBuffer(device.Get(), context.Get(), frame, buffer, &copies, &taken.emplace_back(), &copied)), "a frame's copy");
    return copied;
  };
  const bool once = take(1, early.Get()) == 2 && take(1, early.Get()) == 2 && take(1, dynamic.Get()) == 3 && take(1, dynamic.Get()) == 4 && take(2, early.Get()) == 5
                    && taken[0] == taken[1] && taken[2] != taken[3] && taken[4] != taken[0] && Words(taken[0].Get()) == vertices && Words(taken[4].Get()) == vertices;
  const bool good = held && whole && by_views == 2 && left == 0 && copy_whole && once;
  std::printf("%s: B-HOLD let go by the game: held by the draw %s, whole %s; %d of 2 held by their views after %llu frames, %d one later; a dynamic one's copy %s; one copy a frame of one made before %s\n", (good ? "PASS" : "FAIL"),
              (held ? "yes" : "NO"), (whole ? "yes" : "NO"), by_views, static_cast<unsigned long long>(sm::MESH_KEPT_FRAMES), left, (copy_whole ? "whole" : "WRONG"), (once ? "yes" : "NO"));
  return good;
}

static bool TestMesh() {
  ComPtr<ID3D11DeviceContext> other_context;
  const ComPtr<ID3D11Device> other = MakeDevice(&other_context);
  void** const slot = *reinterpret_cast<void***>(device.Get()) + 3;
  void* const before = *slot;
  sm::HookMeshBuffers(device.Get());
  const std::vector<uint32_t> words(1024, 0xA5A5A5A5u);
  const auto flags = [&](ID3D11Device* on, UINT bind, D3D11_USAGE usage) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(words.size() * 4), .Usage = usage, .BindFlags = bind,
                                    .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? static_cast<UINT>(D3D11_CPU_ACCESS_WRITE) : 0u)};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = words.data()};
    ComPtr<ID3D11Buffer> buffer;
    Require(SUCCEEDED(on->CreateBuffer(&desc, &data, &buffer)), "a buffer");
    if (on == device.Get()) Require(Words(buffer.Get()) == words, "its start data");
    D3D11_BUFFER_DESC made = {};
    buffer->GetDesc(&made);
    return made.BindFlags;
  };
  constexpr UINT READABLE = D3D11_BIND_SHADER_RESOURCE;
  const bool meshes = flags(device.Get(), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE) == (D3D11_BIND_INDEX_BUFFER | READABLE)
                      && flags(device.Get(), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT) == (D3D11_BIND_VERTEX_BUFFER | READABLE);
  const bool rest = flags(device.Get(), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC) == D3D11_BIND_VERTEX_BUFFER
                    && flags(device.Get(), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT) == D3D11_BIND_CONSTANT_BUFFER;
  const bool others = flags(other.Get(), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT) == (D3D11_BIND_VERTEX_BUFFER | READABLE);
  D3D11_BUFFER_DESC refused = {.ByteWidth = 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const bool errors = FAILED(device->CreateBuffer(&refused, nullptr, nullptr)) == FAILED(other->CreateBuffer(&refused, nullptr, nullptr));
  sm::UnhookMeshBuffers();
  const bool back = *slot == before && flags(device.Get(), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT) == D3D11_BIND_VERTEX_BUFFER;
  sm::HookMeshBuffers(device.Get());
  const bool again = flags(device.Get(), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT) == (D3D11_BIND_VERTEX_BUFFER | READABLE);
  sm::UnhookMeshBuffers();
  // With the vertex buffers as raw bytes too (Fast Soldier Vertices): the dynamic ones among them, no index buffer, nothing of another size.
  sm::HookMeshBuffers(device.Get(), true);
  const auto made_as = [&](UINT bind, D3D11_USAGE usage, UINT bytes) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? static_cast<UINT>(D3D11_CPU_ACCESS_WRITE) : 0u)};
    ComPtr<ID3D11Buffer> buffer;
    Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &buffer)), "a buffer");
    D3D11_BUFFER_DESC made = {};
    buffer->GetDesc(&made);
    return std::pair(made.BindFlags, made.MiscFlags);
  };
  constexpr UINT RAW = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
  const bool raw = made_as(D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT, 4096) == std::pair<UINT, UINT>(D3D11_BIND_VERTEX_BUFFER | READABLE, RAW)
                   && made_as(D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC, 4096) == std::pair<UINT, UINT>(D3D11_BIND_VERTEX_BUFFER | READABLE, RAW)
                   && made_as(D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT, 4098) == std::pair<UINT, UINT>(D3D11_BIND_VERTEX_BUFFER | READABLE, 0)
                   && made_as(D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DEFAULT, 4096) == std::pair<UINT, UINT>(D3D11_BIND_INDEX_BUFFER | READABLE, 0)
                   && made_as(D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DYNAMIC, 4096) == std::pair<UINT, UINT>(D3D11_BIND_INDEX_BUFFER, 0);
  sm::UnhookMeshBuffers();
  const bool good = raw && meshes && rest && others && errors && back && again && *slot == before;
  std::printf("%s: B-MESH the game's meshes readable %s, its other buffers as asked %s, a later device's too %s, a refused one refused %s; unhooked %s, hooked again %s; as raw bytes too %s\n", (good ? "PASS" : "FAIL"),
              (meshes ? "yes" : "NO"), (rest ? "yes" : "NO"), (others ? "yes" : "NO"), (errors ? "yes" : "NO"), (back ? "yes" : "NO"), (again ? "yes" : "NO"), (raw ? "yes" : "NO"));
  return good;
}

static std::atomic<uint32_t> asked = 0;

static bool TestPairs() {
  const std::string code = R"(
    void main(float3 p : POSITION, float2 t : TEXCOORD, uint n : SV_InstanceID, out float4 position : SV_Position, out float4 a : TEXCOORD0, out float4 b : TEXCOORD1, out float4 c : TEXCOORD2) {
      position = float4(p, 1 + n); a = p.xyzz * 2; b = float4(t, t * 3); c = sin(p.zyxx); })";
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  Require(SUCCEEDED(D3DCompile(code.data(), code.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &blob, &errors)), "a soldier's shader");
  const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
  const std::vector<std::vector<uint8_t>> codes(2, {bytes, bytes + blob->GetBufferSize()});
  // 20 sets of parts for each of the two.
  std::vector<twattila::dxbc::PartMasks> sets;
  for (uint8_t set = 0; set < 20; ++set) {
    auto& parts = sets.emplace_back();
    parts[0] = 0xF;
    parts[1] = set & 0xF;
    parts[2] = static_cast<uint8_t>(set >> 2);
    parts[3] = 0x1;
  }
  bool good = true;
  for (const bool single : {false, true}) {
    ComPtr<ID3D11DeviceContext> own_context;
    const auto own = MakeDevice(&own_context, (single ? static_cast<UINT>(D3D11_CREATE_DEVICE_SINGLETHREADED) : 0u));
    asked = 0;
    sm::NumberShaders shaders;
    const auto count = [](std::span<const uint8_t> made) -> uint32_t { return made.empty() ? 0u : ++asked; };
    sm::PrepareNumberShaders(own.Get(), count, &shaders);
    // The second one comes after the first one's versions were asked for (the game makes its shaders while it draws).
    bool prepared = sm::AddNumberShader(codes[0], &shaders) == 0;
    for (const auto& parts : sets) sm::TakeVersion(0, parts, &shaders);
    prepared = prepared && sm::AddNumberShader(codes[1], &shaders) == 1
               && std::ranges::all_of(shaders.untrimmed, [](const auto* version) { return version->state == sm::NumberShaders::State::READY && version->parts == sm::EVERY_PART; });
    size_t untrimmed = 0;
    size_t bad = 0;
    int frames = 0;
    size_t most = 0;
    size_t before = asked;
    for (; frames < 2000; ++frames) {
      untrimmed = 0;
      for (size_t vertex = 0; vertex < codes.size(); ++vertex) {
        for (const auto& parts : sets) {
          const auto& version = sm::TakeVersion(vertex, parts, &shaders);
          const bool whole = version.parts == sm::EVERY_PART;
          untrimmed += (whole ? 1u : 0u);
          bad += (version.vertex_shader != vertex || (!whole && version.parts != parts) || version.state != sm::NumberShaders::State::READY || !version.with_vertex_number
                          || !version.with_record || version.pattern == 0
                      ? 1u
                      : 0u);
        }
      }
      if (untrimmed == 0) break;
      sm::StepNumberShaders(&shaders);
      if (single) {
        most = std::max(most, asked - before);
        before = asked;
      } else {
        Sleep(1);
      }
    }
    // None can carry the numbers: refused, and the untrimmed one stays.
    twattila::dxbc::PartMasks unused = sets[3];
    unused[3] = 0;
    shaders.codes[0]->resize(40);
    sm::TakeVersion(0, unused, &shaders);
    const auto& asked_last = *shaders.versions.at({0, unused});
    for (int frame = 0; frame < 200 && asked_last.state == sm::NumberShaders::State::WANTED; ++frame) {
      sm::StepNumberShaders(&shaders);
      Sleep(1);
    }
    const bool refused = asked_last.state == sm::NumberShaders::State::REFUSED && &sm::TakeVersion(0, unused, &shaders) == shaders.untrimmed[0];
    const bool as_made = asked == codes.size() * (1 + sets.size()) && shaders.versions.size() == codes.size() * (1 + sets.size()) + 1;
    const bool paced = (single ? most == sm::SHADERS_A_FRAME && frames == 5 && shaders.worker == nullptr : shaders.worker != nullptr);
    const bool passed = prepared && untrimmed == 0 && bad == 0 && refused && as_made && paced;
    good = good && passed;
    std::printf("%s: B-PAIRS %s: %u versions for %zu pairs after %d frames, at most %zu a frame, %zu draws with a wrong one, a refused one untrimmed %s\n", (passed ? "PASS" : "FAIL"),
                (single ? "a single-threaded device" : "a thread pool's thread"), asked.load(), codes.size() * sets.size(), frames, most, bad, (refused ? "yes" : "NO"));
  }
  return good;
}

static bool TestRecords() {
  constexpr UINT INSTANCES = 173725;
  constexpr int FRAMES = 3;
  ComPtr<ID3D11DeviceContext1> context1;
  Require(SUCCEEDED(context.As(&context1)), "D3D11.1");
  const std::string code = R"(
    cbuffer first_record : register(b10) { uint first; }
    cbuffer draw : register(b0) { uint number; uint frame; }
    void main(uint instance : SV_InstanceID, out float4 position : SV_Position, out uint4 a : RECORD0, out uint4 b : RECORD1, out uint4 c : RECORD2, out uint4 d : RECORD3) {
      position = 0; a = uint4(number, instance, first, frame); b = a + 1; c = a + 2; d = a + 3; })";
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  Require(SUCCEEDED(D3DCompile(code.data(), code.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &blob, &errors)), "the point shader");
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> output;
  Require(SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader)), "the vertex shader");
  constexpr D3D11_SO_DECLARATION_ENTRY ENTRIES[] = {{0, "RECORD", 0, 0, 4, 0}, {0, "RECORD", 1, 0, 4, 0}, {0, "RECORD", 2, 0, 4, 0}, {0, "RECORD", 3, 0, 4, 0}};
  constexpr UINT STRIDE = sm::RECORD_BYTES;
  Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(blob->GetBufferPointer(), blob->GetBufferSize(), ENTRIES, 4, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                 nullptr, &output)), "the stream output");
  const D3D11_BUFFER_DESC draw_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> draw_constants;
  Require(SUCCEEDED(device->CreateBuffer(&draw_desc, nullptr, &draw_constants)), "constants");
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->GSSetShader(output.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, draw_constants.GetAddressOf());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);

  struct Draw {
    UINT first = 0;
    UINT instances = 0;
  };
  sm::Records records;
  ComPtr<ID3D11Buffer> one_record;
  std::array<std::vector<Draw>, FRAMES> frames;
  size_t refused = 0;
  size_t apart = 0;  // first records that are no block's start, or lie in another draw's
  size_t wrong = 0;  // records with another draw's, instance's or first record's number than their own
  size_t checked = 0;
  const auto check = [&](int frame, const sm::Records::Side& side) {
    D3D11_BUFFER_DESC desc = {.ByteWidth = side.capacity * sm::RECORD_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)), "staging");
    context->CopyResource(staging.Get(), side.buffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
    const auto* words = static_cast<const uint32_t*>(mapped.pData);
    for (size_t draw = 0; draw < frames[frame].size(); ++draw) {
      for (UINT instance = 0; instance < frames[frame][draw].instances; ++instance) {
        const uint32_t expected[4] = {static_cast<uint32_t>(draw), instance, frames[frame][draw].first, static_cast<uint32_t>(frame)};
        const uint32_t* record = words + ((size_t{frames[frame][draw].first} + instance) * 16);
        bool good = true;
        for (uint32_t word = 0; word < 16; ++word) good = good && record[word] == expected[word % 4] + (word / 4);
        wrong += (good ? 0u : 1u);
        ++checked;
      }
    }
    context->Unmap(staging.Get(), 0);
  };
  for (int frame = 0; frame < FRAMES; ++frame) {
    UINT left = INSTANCES;
    UINT end = 0;
    for (uint32_t number = 0; left != 0; ++number) {
      // 1 to 210 instances a draw, whole blocks and one past them among them.
      const UINT size = (number % 5 == 0 ? 64u : (number % 5 == 1 ? 65u : 1u + ((number * 37u) % 210u)));
      const UINT instances = std::min(left, size);
      left -= instances;
      UINT first = 0;
      if (FAILED(sm::TakeRecords(device.Get(), context.Get(), 100 + static_cast<uint64_t>(frame), instances, &records, &first))) {
        ++refused;
        frames[frame].push_back({});
        continue;
      }
      apart += (first % sm::BLOCK != 0 || first < end ? 1u : 0u);
      end = first + instances;
      frames[frame].push_back({.first = first, .instances = instances});
      const std::array<uint32_t, 4> constants = {number, static_cast<uint32_t>(frame), 0, 0};
      context->UpdateSubresource(draw_constants.Get(), 0, nullptr, constants.data(), 0, 0);
      // The last frame as without D3D11.1.
      sm::Bindings bindings;
      Require(SUCCEEDED(sm::BindFirstRecord(device.Get(), context.Get(), frame != FRAMES - 1, first, records, std::addressof(one_record), &bindings)), "the first record");
      if (bindings.count != 0) {
        context1->VSSetConstantBuffers1(10, 1, bindings.record.GetAddressOf(), &bindings.first, &bindings.count);
      } else {
        context->VSSetConstantBuffers(10, 1, bindings.record.GetAddressOf());
      }
      const UINT offset = first * sm::RECORD_BYTES;
      context->SOSetTargets(1, records.sides[records.index].buffer.GetAddressOf(), &offset);
      context->DrawInstanced(1, instances, 0, 0);
      ID3D11Buffer* none = nullptr;
      context->SOSetTargets(1, &none, nullptr);
    }
    check(frame, records.sides[records.index]);
    if (frame != 0) check(frame - 1, records.sides[records.index ^ 1]);
  }
  const bool good = refused == 0 && apart == 0 && wrong == 0 && checked == size_t{INSTANCES} * (FRAMES + FRAMES - 1);
  std::printf("%s: B-ALL %u instances a frame in %zu draws: %zu draws refused, %zu first records apart, %zu of %zu records wrong; grown inside a frame %u times, %u records of room\n",
              (good ? "PASS" : "FAIL"), INSTANCES, frames[0].size(), refused, apart, wrong, checked, records.grown, records.sides[records.index].capacity);
  return good;
}

// tests [part [control]]
int main(int argc, char** argv) try {
  const std::string part = (argc > 1 ? argv[1] : "all");
  const bool control = argc > 2;
  const auto tests = {std::pair{"records", &TestRecords}, std::pair{"pages", &TestPages}, std::pair{"hold", &TestHold}, std::pair{"mesh", &TestMesh}, std::pair{"pairs", &TestPairs}};
  std::vector<std::string> names;
  for (const auto& [name, test] : tests) names.emplace_back(name);
  if (part != "all") names = renodx_test::PartNames(part, names);
  device = MakeDevice(&context);
  bool good = true;
  for (const auto& [name, test] : tests) {
    if (std::ranges::find(names, name) == names.end()) continue;
    good = test() && good;
    context->ClearState();
  }
  Require(device->GetDeviceRemovedReason() == S_OK, "the device was lost");
  if (control) std::printf("%s %s\n", (good ? "MISSED control" : "CAUGHT control"), argv[2]);
  return (good != control ? 0 : 1);
} catch (const std::exception& error) {
  std::printf("FAIL: %s\n", error.what());
  return 2;
}
