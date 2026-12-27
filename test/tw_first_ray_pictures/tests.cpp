// A new scene's first pictures with rays (twattila/rt_core.hpp: PrepareClusterSet, Capture, Trace, ForgetScene; R-3130), on the graphics
// card: the real InstallScene, Update, Capture and Trace, and a stand-in helper that takes every request, keeps the cluster sets' bytes and
// answers with compact draws from its first scene on (rt_compact_ok). Every bar was written before its first run but k's limit: it said 4
// requests, and that run showed 69 MB of sets, which do not fit into 4 of 16 MB. m to o, r and v run with SET_MAIN_MS, the limit by time; the
// others without it: a slow PC would change their counts of pictures.
// a. 600 new meshes in one picture (300 soldiers, 300 kinds of placed grass, 1 M triangles): every soldier in its small form in at most 6
//    pictures. b. The grass's sets made in at most 8. (With 16 sets a picture, as before 12-25: 38 and more.)
// c. 600 soldiers past a full share, never in: their sets made in at most 6 pictures.
// d. Each set's bytes as the helper got them: MakeClusterSet's of the mesh's sorted triangles and its first instance's places, 600 of 600.
// e. The first picture that counts: no soldier as loose triangles in its request; s. the same with 1,100 meshes, more than one request takes.
// f. A mesh that never gets its set (the game writes its indices every picture): picture 60 counts, none before, and the log says "not all".
// g. A helper without compact draws: picture 3 counts, none before.
// h. 100 new meshes after the first picture that counted: every picture goes on counting, some of them with loose soldiers.
// i. Another scene (ForgetScene): pictures that don't count again, the first that does without a loose soldier, then each of 20.
// t. The helper's scene new in a running battle of 600 soldiers (rt_device; its sets need two requests): the same, in at most 4 pictures.
// u. A battle whose first two pictures have no soldier yet: the first that counts has them all, none loose.
// j. The upscaler's history starts again once, with the first picture that counts.
// k. 1,100 meshes, 20,000 clusters and more, 40 MB of set data and more, the first request with sets refused by the helper: every set
//    arrives, whole, with no more taken requests than their bytes fill (RT_CLUSTER_DATA_BYTES each).
// l. An index buffer written between the copy and its reading: the set of the new indices.
// m. The game's thread's time for the new sets, 600 soldiers, 1 M triangles, three scenes: no mesh begun, read or taken once 20 ms of a
//    picture are spent [NV: Donut TextureCache.cpp:688-705]; the worst picture's time is told. m, o and r only stand where every set was made
//    in the pictures they look at.
// n. The same in a picture without a new mesh: at most .1 ms, and more with one new mesh (the clock runs).
// o. Memory over what the process had before that scene, the most at any moment: at most 160 MB of private memory, at most 160 MB more of
//    the card's shared system memory, and more than 0 and 16 MB (else the read-backs were not seen: nothing measured); r. of the latter at
//    most 16 MB left once the sets are made and the driver has given back what nobody holds (the read-backs released).
// p. One line in the log a scene, with the number of traced pictures. q. A picture that doesn't count says so to a host that asks
//    (MasksOnTheirWay), one that counts does not.
// v. 21 ms of a picture spent before its first draw: none of 20 new meshes begun in it; 10 ms: some; none spent: all.
// w. Soldiers Out of View (their reach from the soldiers' room, UnitRoom), the last picture with rays more than 30 presents back: the whole
//    100 m from the second picture of the wait on, though the first four pictures' loose triangles find their share full.
// x. The masks' wait ends (60 lists without an answer) in the middle of ten pictures that each bring a new soldier: the first that counts
//    is a later one, without a loose soldier.
// CONTROLS (run.ps1): a wrong rt_core.hpp for each.
// tests.exe [letters: only their scenes, each of these rows must fail]
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace bridge_api = twattila::dlaa_bridge;
namespace action = renodx::utils::command_action;
using api_event = reshade::addon_event;

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "First ray pictures test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(api_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event, void*) {}
}

namespace {

#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit(2); } } while (false)

constexpr UINT GRID = 64;  // vertices a side
constexpr UINT CELLS = (GRID - 1) * (GRID - 1);
constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 32;
constexpr UINT GRASS_STRIDE = 28;
constexpr double MEGABYTE = 1024. * 1024.;
enum Shader : size_t { SOLDIER, GRASS, SHADERS };

mock::Device device_proxy;
std::array<core::SceneShader, SHADERS> scene_shaders;

// The stand-in helper's half; `mutex` for what both threads touch between its answers.
struct Helper {
  std::atomic<bool> stop = false;
  std::atomic<bool> compact = true;         // it takes compact draws
  std::atomic<bool> refuse_first = false;   // the first request with new sets goes unanswered
  std::atomic<uint32_t> set_requests = 0;   // the taken ones with new sets
  std::unordered_map<uint64_t, std::vector<uint8_t>> sets;
} helper_state;

std::string wanted;  // the rows that must fail; empty: all of them must pass
std::set<char> passed;
std::set<char> failed;

bool Asked(std::string_view rows) { return wanted.empty() || wanted.find_first_of(rows) != std::string::npos; }

void Row(char letter, bool good, const std::string& said) {
  (good ? passed : failed).insert(letter);
  std::printf("%s %c. %s\n", good ? "PASS" : "FAIL", letter, said.c_str());
}

ComPtr<ID3DBlob> Compile(const char* source, const char* model) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", model, 0, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
  }
  REQUIRE(code);
  return code;
}

std::span<const uint8_t> SpanOf(const ComPtr<ID3DBlob>& blob) { return {static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()}; }

struct Mesh {
  std::vector<uint32_t> indices;
  ComPtr<ID3D11Buffer> buffer;
};

// What one picture showed.
struct Picture {
  size_t loose = 0;     // of the soldiers drawn in it, those its request has no compact draw of
  bool traced = false;  // the helper took its request
  bool counts = false;
  bool waits = false;   // rt_scene::MasksOnTheirWay behind it
  bool reset = false;   // the upscaler's history starts again
  double set_ms = 0.;   // the game's thread's time for new sets
  double last_ms = 0.;  // of it spent before the last draw that took a set further
};

class Game {
 public:
  Game() {
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    REQUIRE(adapter && SUCCEEDED(adapter.As(&adapter3_)));
    REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_)));
    device_proxy.native = device_;
    cmd_list_.owner = &device_proxy;
    cmd_list_.native = context_;

    for (UINT z = 0; z < GRID; ++z) {
      for (UINT x = 0; x < GRID; ++x) {
        const std::array<float, 3> place = {static_cast<float>(x), static_cast<float>((x * 7 + z * 13) % 5) * 0.25f, static_cast<float>(z)};
        places_.push_back(place);
        points_.push_back({place[0], place[1], place[2], 1.f});
        // Exact halves from 1 to 2: a capture's packed UV is a plain number then.
        const std::array<float, 2> uv = {1.f + (static_cast<float>(x) / 64.f), 1.f + (static_cast<float>(z) / 64.f)};
        GrassVertex vertex = {.place = place, .uv = uv, .normal = 0, .colour = 0x80FFFFFFu};
        grass_vertices_.push_back(vertex);
      }
    }
    vertices_ = Buffer(points_.data(), points_.size() * 16, D3D11_BIND_VERTEX_BUFFER);
    grass_buffer_ = Buffer(grass_vertices_.data(), grass_vertices_.size() * GRASS_STRIDE, D3D11_BIND_VERTEX_BUFFER);
    camera_ = Buffer(std::array<float, 64>{}.data(), 256, D3D11_BIND_CONSTANT_BUFFER);

    game_code_ = Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }", "vs_5_0");
    grass_code_ = Compile("float4 main(float4 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0) : SV_Position { return p + uv.xyxy + c; }", "vs_5_0");
    capture_ = Compile("void main(float4 p : POSITION, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 w : TEXCOORD0) {\n"
                       "  o = 0.f; w = float4(p.xyz + float3(1000.f * i, 0.f, 0.f), 1.f); }", "vs_5_0");
    grass_capture_ = Compile("void main(float4 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 w : TEXCOORD0) {\n"
                             "  o = 0.f; w = float4(p.xyz + float3(1000.f * i, 0.f, 0.f), asfloat(f32tof16(uv.x) | (f32tof16(uv.y) << 16))); }", "vs_5_0");
    grass_rows_ = Compile("void main(float4 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0, uint i : SV_InstanceID, out float4 o : SV_Position, out float4 r[4] : TEXCOORD0) {\n"
                          "  o = 0.f; r[0] = float4(1.f, 0.f, 0.f, 1000.f * i); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = p; }", "vs_5_0");
    REQUIRE(SUCCEEDED(device_->CreateVertexShader(game_code_->GetBufferPointer(), game_code_->GetBufferSize(), nullptr, &vertex_shaders_[SOLDIER])));
    REQUIRE(SUCCEEDED(device_->CreateVertexShader(grass_code_->GetBufferPointer(), grass_code_->GetBufferSize(), nullptr, &vertex_shaders_[GRASS])));
    constexpr D3D11_INPUT_ELEMENT_DESC PLACE = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
    REQUIRE(SUCCEEDED(device_->CreateInputLayout(&PLACE, 1, game_code_->GetBufferPointer(), game_code_->GetBufferSize(), &layouts_[SOLDIER])));
    constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 4> BLADES = {{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    }};
    REQUIRE(SUCCEEDED(device_->CreateInputLayout(BLADES.data(), static_cast<UINT>(BLADES.size()), grass_code_->GetBufferPointer(), grass_code_->GetBufferSize(), &layouts_[GRASS])));

    const D3D11_TEXTURE2D_DESC depth_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
    ComPtr<ID3D11Texture2D> depth;
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&depth_desc, nullptr, &depth)) && SUCCEEDED(device_->CreateDepthStencilView(depth.Get(), nullptr, &depth_)));
    const D3D11_TEXTURE2D_DESC colour_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> colour;
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&colour_desc, nullptr, &colour)) && SUCCEEDED(device_->CreateRenderTargetView(colour.Get(), nullptr, &colour_)));
    const std::vector<uint32_t> white(size_t{64} * 64, UINT32_MAX);
    const D3D11_TEXTURE2D_DESC mask_desc = {64, 64, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA mask_data = {.pSysMem = white.data(), .SysMemPitch = 64 * 4};
    ComPtr<ID3D11Texture2D> mask;
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&mask_desc, &mask_data, &mask)) && SUCCEEDED(device_->CreateShaderResourceView(mask.Get(), nullptr, &mask_)));
    constexpr D3D11_QUERY_DESC IDLE = {.Query = D3D11_QUERY_EVENT};
    REQUIRE(SUCCEEDED(device_->CreateQuery(&IDLE, &idle_)));

    auto& bridge = bridge_api::bridge;
    static bridge_api::Shared shared;
    static std::vector<uint8_t> set_data(bridge_api::RT_CLUSTER_DATA_BYTES);
    ComPtr<ID3D11Device5> device5;
    REQUIRE(SUCCEEDED(device_.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
    bridge.shared = &shared;
    bridge.cluster_data = set_data.data();
    shared.ready = 1;
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.width = WIDTH;
    bridge.height = HEIGHT;
    bridge.input_width = WIDTH;
    bridge.input_height = HEIGHT;
    bridge.ray_tracing = true;
    helper_ = std::thread([] {
      while (WaitForSingleObject(bridge_api::bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_state.stop.load()) {
        const uint32_t count = shared.rt_new_set_count;
        const bool takes = count == 0 || !helper_state.refuse_first.exchange(false);
        if (takes) {
          for (const bridge_api::RtClusterSet& sent : std::span(shared.rt_new_sets, count)) {
            const uint8_t* const first = bridge_api::bridge.cluster_data + sent.offset;
            helper_state.sets[sent.key].assign(first, first + bridge_api::ClusterSetBytes(sent, bridge_api::VERSION));
          }
          helper_state.set_requests += (count != 0) ? 1u : 0u;
          shared.rt_compact_ok = helper_state.compact.load() ? 1u : 0u;
        }
        shared.evaluated = takes ? 1u : 0u;
        std::atomic_ref(shared.done_value).store(shared.value, std::memory_order_release);
        SetEvent(bridge_api::bridge.done);
      }
    });

    scene_shaders = {{{.hash = 0x57EA4ED0, .capture_shader = SpanOf(capture_), .dynamic = true},
                      {.hash = 0x57EA4ED1, .capture_shader = SpanOf(grass_capture_), .rows_shader = SpanOf(grass_rows_), .foliage = true, .grass = true}}};
    core::InstallScene(scene_shaders, {.camera = [](ID3D11Buffer*, core::Camera*) { return true; },
                                       .render_size = [] { return std::array<UINT, 2>{WIDTH, HEIGHT}; }});
    REQUIRE(!core::internal::clip_captures);
    const std::array<reshade::api::input_element, 4> told = {{
        {.semantic = "POSITION", .format = reshade::api::format::r32g32b32_float, .offset = 0},
        {.semantic = "TEXCOORD", .format = reshade::api::format::r32g32_float, .offset = 12},
        {.semantic = "NORMAL", .format = reshade::api::format::r8g8b8a8_unorm, .offset = 20},
        {.semantic = "COLOR", .format = reshade::api::format::b8g8r8a8_unorm, .offset = 24},
    }};
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = 4, .data = const_cast<reshade::api::input_element*>(told.data())};
    core::internal::OnInitGrassLayout(&device_proxy, {}, 1, &subobject, {reinterpret_cast<uint64_t>(layouts_[GRASS].Get())});
  }

  ~Game() {
    helper_state.stop.store(true);
    SetEvent(bridge_api::bridge.request);
    helper_.join();
    {
      const std::unique_lock lock(runtime.mutex);
      core::internal::ForgetScene();
    }
  }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  // `cells` of the grid from its cell `start` on, their triangles in no order.
  Mesh Make(UINT start, UINT cells, uint32_t seed) {
    std::vector<std::array<uint32_t, 3>> triangles;
    for (UINT index = 0; index < cells; ++index) {
      const UINT cell = (start + index) % CELLS;
      const uint32_t corner = ((cell / (GRID - 1)) * GRID) + (cell % (GRID - 1));
      triangles.push_back({corner, corner + 1, corner + GRID});
      triangles.push_back({corner + 1, corner + GRID + 1, corner + GRID});
    }
    for (size_t left = triangles.size(); left > 1; --left) {
      seed = (seed * 1664525u) + 1013904223u;
      std::swap(triangles[left - 1], triangles[(seed >> 8) % left]);
    }
    Mesh mesh;
    for (const auto& triangle : triangles) mesh.indices.insert(mesh.indices.end(), triangle.begin(), triangle.end());
    mesh.buffer = Buffer(mesh.indices.data(), mesh.indices.size() * 4, D3D11_BIND_INDEX_BUFFER);
    return mesh;
  }

  std::vector<Mesh> MakeMany(size_t count, UINT cells, uint32_t seed) {
    std::vector<Mesh> meshes;
    for (size_t index = 0; index < count; ++index) meshes.push_back(Make(static_cast<UINT>(index * 37), cells + static_cast<UINT>(index % 7), seed + static_cast<uint32_t>(index)));
    return meshes;
  }

  // The set as it is meant: the mesh's triangles by place, its first instance's places behind them.
  [[nodiscard]] bridge_api::ClusterSetData Meant(const std::vector<uint32_t>& indices) const {
    std::vector<uint32_t> sorted = indices;
    std::vector<std::array<float, 4>> corners;
    corners.reserve(indices.size());
    for (const uint32_t index : indices) corners.push_back(points_[index]);
    bridge_api::SortTriangles(sorted, corners);
    return bridge_api::MakeClusterSet(sorted, places_);
  }

  // A scene of its own: nothing left of the last one, two presents without a trace behind it. `same_helper`: the helper's own scene stays (a
  // loading screen); else it starts anew too, and takes compact draws from its first answer on.
  void NewScene(bool same_helper = false) {
    core::Update(settings);
    {
      const std::unique_lock lock(runtime.mutex);
      core::internal::ForgetScene();
    }
    if (!same_helper) {
      bridge_api::bridge.shared->rt_compact_ok = 0;
    }
    for (int present = 0; present < 2; ++present) core::Update(settings);
    by_buffer_.clear();
    bridge_api::bridge.reset_next = {};
    helper_state.sets.clear();
    helper_state.set_requests.store(0);
    const std::unique_lock lock(log_mutex);
    log_lines.clear();
  }

  [[nodiscard]] auto Held(const Mesh& mesh) const {
    // A mesh that waits for its turn (SET_MAIN_MS) holds no buffer yet: looked at anew.
    if (by_buffer_.size() != runtime.cluster_meshes.size() || by_buffer_.contains(nullptr)) {
      by_buffer_.clear();
      for (const auto& [set_key, held] : runtime.cluster_meshes) by_buffer_[held.indices.Get()] = set_key;
    }
    const auto found = by_buffer_.find(mesh.buffer.Get());
    return (found != by_buffer_.end()) ? runtime.cluster_meshes.find(found->second) : runtime.cluster_meshes.end();
  }

  // One picture: the present before it, its draws, its trace, the helper's answer, the card and the workers done.
  // `no_room`: the draws find their share full. `changed`: this mesh's indices written behind the draws.
  Picture Play(std::span<const Mesh> soldiers, std::span<const Mesh> grass = {}, bool no_room = false, const Mesh* changed = nullptr) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    core::Update(settings);
    runtime.set_main_ticks += std::exchange(spent_ms, 0) * frequency.QuadPart / 1000;
    if (no_room) {
      runtime.dynamic_vertices = core::internal::MAX_DYNAMIC_VERTICES;
    }
    context_->OMSetRenderTargets(0, nullptr, depth_.Get());
    context_->VSSetConstantBuffers(0, 1, camera_.GetAddressOf());
    context_->PSSetShaderResources(scene_shaders[GRASS].mask_slot, 1, mask_.GetAddressOf());
    for (const Mesh& mesh : soldiers) Draw(SOLDIER, mesh);
    for (const Mesh& mesh : grass) Draw(GRASS, mesh);
    if (changed != nullptr) {
      context_->UpdateSubresource(changed->buffer.Get(), 0, nullptr, changed->indices.data(), 0, 0);
      core::internal::OnUpdateIndices(&device_proxy, changed->indices.data(), {reinterpret_cast<uint64_t>(changed->buffer.Get())}, 0, changed->indices.size() * 4);
    }
    Picture picture = {.set_ms = static_cast<double>(runtime.set_main_ticks + std::exchange(set_ticks_, 0)) * 1000. / static_cast<double>(frequency.QuadPart),
                       .last_ms = static_cast<double>(std::exchange(last_ticks_, 0)) * 1000. / static_cast<double>(frequency.QuadPart)};
    // The camera moves, as at a battle's start: placed meshes are looked at in every picture.
    core::Trace(context_.Get(), nullptr, core::Camera{.position = {static_cast<float>(++pictures_), 0.f, 0.f}});
    auto& shared = *bridge_api::bridge.shared;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::atomic_ref(shared.done_value).load(std::memory_order_acquire) != shared.value) {
      REQUIRE(std::chrono::steady_clock::now() < deadline);
      std::this_thread::yield();
    }
    picture.traced = runtime.traced_frame == runtime.frame || runtime.uncounted_frame == runtime.frame;
    picture.counts = runtime.traced_frame == runtime.frame;
    picture.waits = core::MasksOnTheirWay();
    picture.reset = std::exchange(bridge_api::bridge.reset_next[bridge_api::EVALUATE], false);
    std::unordered_set<uint64_t> small_forms;
    for (const auto& compact : std::span(shared.rt_compact, shared.rt_compact_count)) small_forms.insert(compact.set);
    for (const Mesh& mesh : soldiers) {
      const auto held = Held(mesh);
      picture.loose += (held == runtime.cluster_meshes.end() || !small_forms.contains(held->first)) ? 1u : 0u;
    }
    context_->ClearState();
    context_->End(idle_.Get());
    context_->Flush();
    while (context_->GetData(idle_.Get(), nullptr, 0, 0) == S_FALSE) {
      REQUIRE(std::chrono::steady_clock::now() < deadline);
      std::this_thread::yield();
    }
    const std::unique_lock lock(runtime.mutex);
    for (auto& [set_key, mesh] : runtime.cluster_meshes) {
      if (mesh.making.valid()) mesh.making.wait_until(deadline);
    }
    return picture;
  }

  // How many of `meshes` have their set made.
  [[nodiscard]] size_t Made(std::span<const Mesh> meshes) const {
    return static_cast<size_t>(std::ranges::count_if(meshes, [&](const Mesh& mesh) {
      const auto held = Held(mesh);
      return held != runtime.cluster_meshes.end() && held->second.remap != nullptr;
    }));
  }

  // How many of `meshes` the add-on (`in_helper`: the helper) holds the meant set of, byte for byte.
  [[nodiscard]] size_t Right(std::span<const Mesh> meshes, std::span<const bridge_api::ClusterSetData> meant, bool in_helper) const {
    size_t right = 0;
    for (size_t index = 0; index < meshes.size(); ++index) {
      const auto held = Held(meshes[index]);
      if (held == runtime.cluster_meshes.end()) continue;
      const auto sent = helper_state.sets.find(held->first);
      if (in_helper) {
        right += (sent != helper_state.sets.end() && sent->second == meant[index].data) ? 1u : 0u;
      } else {
        right += (held->second.data == meant[index].data) ? 1u : 0u;
      }
    }
    return right;
  }

  // The card's memory in the system's, this process's, in bytes.
  [[nodiscard]] uint64_t SharedMemory() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    adapter3_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &info);
    return info.CurrentUsage;
  }

  // The driver keeps a released buffer's memory for the next one, through any number of flushes and hundreds of presents, until this.
  void Trim() const {
    ComPtr<IDXGIDevice3> dxgi_device;
    REQUIRE(SUCCEEDED(device_.As(&dxgi_device)));
    dxgi_device->Trim();
  }

  // A scene until its first picture that counts, at most `limit` pictures: how many it took (0: none counted), that picture's loose
  // soldiers, the worst picture's time on the game's thread, and what the host and the upscaler were told meanwhile.
  struct Start {
    size_t pictures = 0;
    size_t loose = 0;
    size_t all_small = 0;  // the first picture without a loose soldier (0: none)
    double worst_ms = 0.;
    double last_ms = 0.;  // the most of Picture::last_ms
    size_t resets = 0;
    bool reset_in_time = false;
    bool waits_told = true;
  };
  Start Begin(std::span<const Mesh> soldiers, size_t limit, const Mesh* changed = nullptr) {
    Start start;
    for (size_t picture = 1; picture <= limit; ++picture) {
      const Picture shown = Play(soldiers, {}, false, changed);
      start.worst_ms = std::max(start.worst_ms, shown.set_ms);
      start.last_ms = std::max(start.last_ms, shown.last_ms);
      start.resets += shown.reset ? 1u : 0u;
      if (shown.loose == 0 && start.all_small == 0) {
        start.all_small = picture;
      }
      start.waits_told = start.waits_told && (!shown.traced || shown.waits == !shown.counts);
      if (!shown.counts) continue;
      start.pictures = picture;
      start.loose = shown.loose;
      start.reset_in_time = shown.reset;
      break;
    }
    return start;
  }

  core::Settings settings = {.sun_shadows = true, .grass_sway = true};
  bool limited = false;  // SET_MAIN_MS holds; else no draw finds any of the picture's time spent
  int64_t spent_ms = 0;  // of the next picture's time for new sets, before its first draw
  decltype(core::internal::runtime)& runtime = core::internal::runtime;

 private:
  struct GrassVertex {
    std::array<float, 3> place;
    std::array<float, 2> uv;
    uint32_t normal;
    uint32_t colour;  // its alpha: the sway weight
  };
  static_assert(sizeof(GrassVertex) == GRASS_STRIDE);

  ComPtr<ID3D11Buffer> Buffer(const void* data, size_t bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    REQUIRE(SUCCEEDED(device_->CreateBuffer(&desc, &initial, &buffer)));
    return buffer;
  }

  void Draw(Shader shader, const Mesh& mesh) {
    constexpr UINT NO_OFFSET = 0;
    constexpr std::array<UINT, SHADERS> STRIDES = {16, GRASS_STRIDE};
    if (shader == GRASS) {  // the G-buffer's draw: Capture leaves out placed grass without a colour target, the game's depth pre-pass
      context_->OMSetRenderTargets(1, colour_.GetAddressOf(), depth_.Get());
    }
    context_->IASetInputLayout(layouts_[shader].Get());
    context_->IASetVertexBuffers(0, 1, (shader == GRASS ? grass_buffer_ : vertices_).GetAddressOf(), &STRIDES[shader], &NO_OFFSET);
    context_->IASetIndexBuffer(mesh.buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_shaders_[shader].Get(), nullptr, 0);
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = &cmd_list_, .arguments = {.index_count = static_cast<uint32_t>(mesh.indices.size()), .instance_count = 2}};
    // How far its mesh's set is: its indices copied, read, its index buffer taken.
    const auto step = [&] {
      const auto keys = runtime.index_buffer_sets.find(reinterpret_cast<uint64_t>(mesh.buffer.Get()));
      if (keys == runtime.index_buffer_sets.end()) return 0;
      const auto held = runtime.cluster_meshes.find(keys->second.front());
      if (held == runtime.cluster_meshes.end()) return 0;
      if (held->second.remap) return 3;
      return held->second.making.valid() ? 2 : 1;
    };
    if (!limited) {
      set_ticks_ += std::exchange(runtime.set_main_ticks, 0);
    }
    const int step_before = step();
    const int64_t ticks_before = runtime.set_main_ticks;
    core::internal::Capture(command, scene_shaders[shader]);
    if (step() != step_before) {
      last_ticks_ = std::max(last_ticks_, ticks_before);
    }
  }

  ComPtr<IDXGIAdapter3> adapter3_;
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  mock::CommandList cmd_list_;
  std::vector<std::array<float, 3>> places_;
  std::vector<std::array<float, 4>> points_;
  std::vector<GrassVertex> grass_vertices_;
  ComPtr<ID3D11Buffer> vertices_;
  ComPtr<ID3D11Buffer> grass_buffer_;
  ComPtr<ID3D11Buffer> camera_;
  ComPtr<ID3DBlob> game_code_;
  ComPtr<ID3DBlob> grass_code_;
  ComPtr<ID3DBlob> capture_;
  ComPtr<ID3DBlob> grass_capture_;
  ComPtr<ID3DBlob> grass_rows_;
  std::array<ComPtr<ID3D11VertexShader>, SHADERS> vertex_shaders_;
  std::array<ComPtr<ID3D11InputLayout>, SHADERS> layouts_;
  ComPtr<ID3D11DepthStencilView> depth_;
  ComPtr<ID3D11RenderTargetView> colour_;
  ComPtr<ID3D11ShaderResourceView> mask_;
  ComPtr<ID3D11Query> idle_;
  std::thread helper_;
  mutable std::unordered_map<ID3D11Buffer*, uint64_t> by_buffer_;
  uint32_t pictures_ = 0;
  int64_t set_ticks_ = 0;   // the picture's time for new sets while not `limited`
  int64_t last_ticks_ = 0;  // Picture::last_ms
};

uint64_t PrivateBytes() {
  PROCESS_MEMORY_COUNTERS_EX counters = {.cb = sizeof(counters)};
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
  return counters.PrivateUsage;
}

}  // namespace

int main(int argc, char** argv) {
  wanted = (argc > 1) ? argv[1] : "";
  const auto game = std::make_unique<Game>();
  constexpr UINT DAY_CELLS = 834;  // 600 of them: 1 M triangles, day1's
  // The device's own first pictures (its objects, its shaders) are nobody's row.
  const std::vector<Mesh> warm_up = game->MakeMany(1, 100, 9000);
  game->NewScene();
  REQUIRE(game->Begin(warm_up, 100).pictures != 0);

  if (Asked("mnor")) {
    const std::vector<Mesh> soldiers = game->MakeMany(600, DAY_CELLS, 1);
    double last_ms = 0.;
    game->limited = true;
    bool whole = true;  // each scene's pictures until the first that counts hold the making of every set
    std::string each;
    for (int scene = 0; scene < 3; ++scene) {
      game->NewScene();
      const uint64_t private_before = PrivateBytes();
      const uint64_t shared_before = game->SharedMemory();
      std::atomic<bool> over = false;
      uint64_t private_most = private_before;
      uint64_t shared_most = shared_before;
      std::thread watch([&] {
        while (!over.load()) {
          private_most = std::max(private_most, PrivateBytes());
          shared_most = std::max(shared_most, game->SharedMemory());
          std::this_thread::yield();
        }
      });
      const auto start = game->Begin(soldiers, 100);
      over.store(true);
      watch.join();
      last_ms = std::max(last_ms, start.last_ms);
      whole = whole && start.pictures > 1 && start.loose == 0 && game->Made(soldiers) == soldiers.size();
      each += std::format("{}{:.2f}", each.empty() ? "" : ", ", start.worst_ms);
      if (scene == 0) {
        const auto over_before = [](uint64_t now, uint64_t before) { return (static_cast<double>(now) - static_cast<double>(before)) / MEGABYTE; };
        const double private_mb = over_before(private_most, private_before);
        const double shared_mb = over_before(shared_most, shared_before);
        for (int picture = 0; picture < 12; ++picture) game->Play(soldiers);
        game->Trim();
        const double left_mb = over_before(game->SharedMemory(), shared_before);
        Row('o', whole && private_mb > 0. && private_mb <= 160. && shared_mb > 16. && shared_mb <= 160.,
            std::format("memory, 600 new meshes of 1 M triangles: at most {:.1f} MB more private memory, {:.1f} MB more of the card's in the system's", private_mb, shared_mb));
        Row('r', whole && left_mb <= 16., std::format("of the latter {:.1f} MB left 12 pictures later ({:.1f} MB private)", left_mb, over_before(PrivateBytes(), private_before)));
      }
    }
    Row('m', whole && last_ms <= static_cast<double>(core::internal::SET_MAIN_MS),
        std::format("the game's thread for 600 new meshes: the last one of a picture begun after {:.2f} ms at most; three scenes' worst pictures: {} ms; every set made: {}", last_ms, each, whole));
    game->settings.debug_log = true;  // counted outside the wait too
    game->Play(soldiers);
    double idle_ms = 0.;
    for (int picture = 0; picture < 5; ++picture) idle_ms = std::max(idle_ms, game->Play(soldiers).set_ms);
    std::vector<Mesh> more = soldiers;
    more.push_back(game->Make(5, 100, 9100));
    const double one_ms = game->Play(more).set_ms;
    game->settings.debug_log = false;
    game->limited = false;
    Row('n', idle_ms <= .1 && one_ms > idle_ms, std::format("a picture without a new mesh: {:.4f} ms; with one: {:.4f} ms", idle_ms, one_ms));
  }

  if (Asked("ab")) {
    const std::vector<Mesh> soldiers = game->MakeMany(300, DAY_CELLS, 1000);
    const std::vector<Mesh> grass = game->MakeMany(300, DAY_CELLS, 2000);
    game->NewScene();
    size_t small_at = 0;
    size_t grass_at = 0;
    size_t picture = 1;
    for (; picture <= 60 && (small_at == 0 || grass_at == 0); ++picture) {
      const Picture shown = game->Play(soldiers, grass);
      if (small_at == 0 && shown.loose == 0) {
        small_at = picture;
      }
      if (grass_at == 0 && game->Made(grass) == grass.size()) {
        grass_at = picture;
      }
    }
    const size_t once = static_cast<size_t>(std::ranges::count_if(grass, [&](const Mesh& mesh) {
      const auto held = game->Held(mesh);
      return held != game->runtime.cluster_meshes.end() && held->second.once == core::internal::ONCE_DONE;
    }));
    Row('a', small_at != 0 && small_at <= 6, std::format("300 soldiers beside 300 kinds of grass, all new in one picture: every soldier small in picture {}", small_at));
    Row('b', grass_at != 0 && grass_at <= 8 && once == grass.size(),
        std::format("the grass: every set made in picture {}, {} of them from the game's own vertices", grass_at, once));
  }

  if (Asked("cd")) {
    const std::vector<Mesh> soldiers = game->MakeMany(600, 200, 3000);
    std::vector<bridge_api::ClusterSetData> meant;
    for (const Mesh& mesh : soldiers) meant.push_back(game->Meant(mesh.indices));
    game->NewScene();
    size_t made_at = 0;
    for (size_t picture = 1; picture <= 60 && made_at == 0; ++picture) {
      game->Play(soldiers, {}, true);
      if (game->Made(soldiers) == soldiers.size()) {
        made_at = picture;
      }
    }
    const size_t left_out_right = game->Right(soldiers, meant, false);
    Row('c', made_at != 0 && made_at <= 6 && helper_state.sets.empty(), std::format("600 soldiers never in: every set made in picture {}, {} sent", made_at, helper_state.sets.size()));
    game->NewScene();
    const auto start = game->Begin(soldiers, 100);
    const size_t right = game->Right(soldiers, meant, true);
    Row('d', start.pictures != 0 && right == soldiers.size() && left_out_right == soldiers.size(),
        std::format("the sets the helper got: {} of 600 as meant, byte for byte; those of the soldiers left out: {} of 600", right, left_out_right));
  }

  if (Asked("ehijpqtu")) {
    const std::vector<Mesh> soldiers = game->MakeMany(600, 200, 4000);
    game->NewScene();
    const auto start = game->Begin(soldiers, 100);
    Row('e', start.pictures > 1 && start.loose == 0,
        std::format("600 soldiers: picture {} is the first that counts, {} loose in it (none loose from picture {} on)", start.pictures, start.loose, start.all_small));
    size_t resets = start.resets;
    for (int picture = 0; picture < 10; ++picture) resets += game->Play(soldiers).reset ? 1u : 0u;
    Row('j', start.reset_in_time && resets == 1, std::format("the upscaler's history: started again {} times, with the first picture that counts: {}", resets, start.reset_in_time));
    Row('q', start.waits_told, std::format("a host that asks is told of each picture whether it waits: {}", start.waits_told));
    size_t lines = 0;
    bool numbers = false;
    {
      const std::unique_lock lock(log_mutex);
      for (const std::string& line : log_lines) {
        if (line.find("the scene's meshes are ready after") == std::string::npos) continue;
        ++lines;
        numbers = line.find(std::format("after {} traced pictures: 600 small forms, 0 draws still as triangles", start.pictures)) != std::string::npos;
        std::printf("    %s\n", line.c_str());
      }
    }
    Row('p', lines == 1 && numbers, std::format("the log's line: {} times, its numbers right: {}", lines, numbers));

    // More soldiers, 100 of them new.
    std::vector<Mesh> more = soldiers;
    const std::vector<Mesh> late = game->MakeMany(100, 150, 5000);
    more.insert(more.end(), late.begin(), late.end());
    size_t uncounted = 0;
    size_t with_loose = 0;
    for (int picture = 0; picture < 12; ++picture) {
      const Picture shown = game->Play(more);
      uncounted += shown.counts ? 0u : 1u;
      with_loose += (shown.loose != 0) ? 1u : 0u;
    }
    Row('h', uncounted == 0 && with_loose != 0, std::format("100 new meshes later: {} of 12 pictures don't count, {} had loose soldiers", uncounted, with_loose));

    game->NewScene(true);
    const auto again = game->Begin(soldiers, 100);
    size_t lost = 0;
    for (int picture = 0; picture < 20; ++picture) lost += game->Play(soldiers).counts ? 0u : 1u;
    Row('i', again.pictures > 1 && again.loose == 0 && lost == 0,
        std::format("another scene: picture {} is the first that counts, {} loose in it; of the next 20, {} don't count", again.pictures, again.loose, lost));

    ++bridge_api::bridge.shared->rt_device;
    const auto anew = game->Begin(soldiers, 100);
    Row('t', anew.pictures > 1 && anew.pictures <= 4 && anew.loose == 0,
        std::format("the helper's scene new in the battle: picture {} is the first that counts, {} loose in it", anew.pictures, anew.loose));

    game->NewScene();
    size_t counted_empty = 0;
    size_t traced_empty = 0;
    for (int picture = 0; picture < 2; ++picture) {
      const Picture shown = game->Play({});
      counted_empty += shown.counts ? 1u : 0u;
      traced_empty += shown.traced ? 1u : 0u;
    }
    const auto later = game->Begin(soldiers, 100);
    Row('u', traced_empty == 2 && counted_empty == 0 && later.pictures > 1 && later.loose == 0,
        std::format("soldiers from the third picture on: {} of the two before are traced, {} count, then picture {} is the first, {} loose in it", traced_empty, counted_empty,
                    later.pictures, later.loose));
  }

  if (Asked("f")) {
    const std::vector<Mesh> soldiers = game->MakeMany(2, 200, 6000);
    game->NewScene();
    const auto start = game->Begin(soldiers, 100, &soldiers[1]);
    size_t lines = 0;
    {
      const std::unique_lock lock(log_mutex);
      lines = static_cast<size_t>(std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("meshes are not all ready after 60 traced pictures: 1 small forms") != std::string::npos; }));
    }
    Row('f', start.pictures == 60 && lines == 1,
        std::format("a mesh written every picture: picture {} is the first that counts, {} loose in it; the log says so {} times", start.pictures, start.loose, lines));
  }

  if (Asked("g")) {
    const std::vector<Mesh> soldiers = game->MakeMany(20, 200, 7000);
    helper_state.compact.store(false);
    game->NewScene();
    const auto start = game->Begin(soldiers, 100);
    Row('g', start.pictures == 3, std::format("a helper without compact draws: picture {} is the first that counts", start.pictures));
    helper_state.compact.store(true);
    game->Play(soldiers);
  }

  if (Asked("ks")) {
    const std::vector<Mesh> soldiers = game->MakeMany(1100, 1900, 8000);
    std::vector<bridge_api::ClusterSetData> meant;
    size_t clusters = 0;
    size_t bytes = 0;
    for (const Mesh& mesh : soldiers) {
      const auto& set = meant.emplace_back(game->Meant(mesh.indices));
      clusters += set.clusters;
      bytes += set.data.size();
    }
    REQUIRE(clusters >= 20000 && bytes >= (size_t{40} << 20));
    game->NewScene();
    helper_state.refuse_first.store(true);
    const auto start = game->Begin(soldiers, 100);
    for (int picture = 0; picture < 4; ++picture) game->Play(soldiers);
    const bool refused = !helper_state.refuse_first.exchange(false);
    const size_t right = game->Right(soldiers, meant, true);
    const uint32_t requests = helper_state.set_requests.load();
    const size_t fewest = (bytes + bridge_api::RT_CLUSTER_DATA_BYTES - 1) / bridge_api::RT_CLUSTER_DATA_BYTES;
    Row('s', start.pictures > 1 && start.loose == 0,
        std::format("1,100 soldiers: picture {} is the first that counts, {} loose in it, {:.2f} ms on the game's thread in the worst", start.pictures, start.loose, start.worst_ms));
    Row('k', refused && right == soldiers.size() && requests <= fewest,
        std::format("1,100 meshes, {} clusters, {:.1f} MB, one request refused: {} sets arrived whole, with {} requests ({} hold them)", clusters,
                    static_cast<double>(bytes) / MEGABYTE, right, requests, fewest));
  }

  if (Asked("l")) {
    std::vector<Mesh> soldier = game->MakeMany(1, 200, 8500);
    const Mesh other = game->Make(1500, 200, 8600);
    REQUIRE(other.indices.size() == soldier[0].indices.size());
    game->NewScene();
    // Its indices copied, then written, then read.
    size_t copied_at = 0;
    for (size_t picture = 1; picture <= 5 && copied_at == 0; ++picture) {
      game->Play(soldier);
      const auto held = game->Held(soldier[0]);
      if (held != game->runtime.cluster_meshes.end() && held->second.staging) {
        copied_at = picture;
      }
    }
    soldier[0].indices = other.indices;
    game->Play(soldier, {}, false, soldier.data());
    const auto start = game->Begin(soldier, 100);
    const std::array meant = {game->Meant(other.indices)};
    const size_t right = game->Right(soldier, meant, true);
    Row('l', copied_at != 0 && start.pictures != 0 && right == 1, std::format("written behind the copy of picture {}: the helper has the new indices' set: {}", copied_at, right == 1));
  }

  if (Asked("v")) {
    const std::vector<Mesh> soldiers = game->MakeMany(20, 200, 8700);
    const auto begun = [&] { return std::ranges::count_if(soldiers, [&](const Mesh& mesh) { return game->Held(mesh) != game->runtime.cluster_meshes.end(); }); };
    game->NewScene();
    game->limited = true;
    game->Play(soldiers);  // brings the helper's first answer: no set asked for before it
    game->spent_ms = 21;
    game->Play(soldiers);
    const auto past = begun();
    game->spent_ms = 10;
    game->Play(soldiers);
    const auto within = begun();
    game->Play(soldiers);
    const auto all = begun();
    game->limited = false;
    Row('v', past == 0 && within > 0 && all == 20, std::format("of 20 new meshes begun: {} with 21 ms of the picture spent, {} with 10, {} with none", past, within, all));
  }

  if (Asked("w")) {
    const std::vector<Mesh> soldiers = game->MakeMany(20, 200, 8750);
    game->NewScene();
    // The last scene's pictures with rays, too, tell nothing any more.
    for (uint64_t present = 0; present <= core::internal::SCENE_GONE_FRAMES; ++present) core::Update(game->settings);
    size_t first = 0;
    size_t whole = 0;
    twattila::soldier_reach::State state;
    for (size_t picture = 1; picture <= 100 && first == 0; ++picture) {
      const bool counts = game->Play(soldiers, {}, picture <= 4).counts;
      whole += (twattila::soldier_reach::Next(&state, 100.f, core::UnitRoom()) == 100.f && picture > 1) ? 1u : 0u;
      if (counts) {
        first = picture;
      }
    }
    Row('w', first > 4 && whole == first - 1, std::format("soldiers out of view: the whole reach in {} of the pictures 2 to {}, the first that counts", whole, first));
  }

  if (Asked("x")) {
    const std::vector<Mesh> soldiers = game->MakeMany(20, 200, 8800);
    const std::vector<Mesh> grass = game->MakeMany(1, 200, 8900);  // its mask is the one that is waited for
    game->NewScene();
    // The helper's scene new: the masks' lists are counted from here on, over the next scene's start too (ForgetScene leaves them).
    ++bridge_api::bridge.shared->rt_device;
    size_t counted = 0;
    for (int picture = 0; picture < 40; ++picture) counted += game->Play(std::span(soldiers).first(10), grass).counts ? 1u : 0u;
    {
      const std::unique_lock lock(game->runtime.mutex);
      core::internal::ForgetScene();
    }
    // The 60th list is picture 20's; a new soldier in each of the pictures 15 to 24.
    size_t first = 0;
    size_t loose = 0;
    for (size_t picture = 1; picture <= 50 && first == 0; ++picture) {
      const Picture shown = game->Play(std::span(soldiers).first(std::clamp<size_t>(picture, 14, 24) - 4), grass);
      if (shown.counts) {
        first = picture;
        loose = shown.loose;
      }
    }
    Row('x', counted == 0 && first > 20 && first <= 40 && loose == 0,
        std::format("new soldiers as the masks' wait ends: {} of 40 pictures count before, then picture {} is the first, {} loose in it", counted, first, loose));
  }

  bool good = failed.empty();
  if (!wanted.empty()) {
    good = std::ranges::all_of(wanted, [](char letter) { return failed.contains(letter); });
    std::printf("%s: the rows %s %s\n", good ? "caught" : "NOT CAUGHT", wanted.c_str(), good ? "fail, as they must" : "do not all fail");
  } else {
    std::printf("%s: %zu rows\n", good ? "ALL PASS" : "FAILED", passed.size());
    good = good && passed.size() == 24;
  }
  std::fflush(stdout);
  std::_Exit(good ? 0 : 1);
}
