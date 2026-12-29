// T-PROVOKING (R-2718; part "provoking") the soldiers' triangle numbers from meshoptimizer's provoking index buffer (provoking_index.hpp, K below), through
// soldier_host.hpp's Install with made-up card numbers (RENODX_TW_FAKE_VENDOR, RENODX_TW_FAKE_DEVICE). There is no such card here: a row proves what the code
// draws, not its time. The reference is the same frames numbered by SV_PrimitiveID (P: SoldierNumber=primitive), which part "numbers" holds against the scene.
//   Bars, written down before the first run. PICTURE of a frame: at every pixel both have, the same record and triangle, the depth within its last bit and the
//   colours within one step of 8 bits; pixels of the cut-out that come or go at most 1 in 100,000; the soldiers' records byte for byte.
//   list     every number of 16 bits with AMD's vendor: exactly the 22; with other vendors none.
//   cards    SoldierNumber's five values on a real, a listed, an unlisted, an Intel and a nameless card: the form of brief section 1, raw views on the vertex
//            buffers of NVIDIA's cards and where K is wanted alone, nothing of K's elsewhere; Fast Soldier Vertices off changes none of K's.
//   device   the card asked of the soldiers' own device: unlisted, then listed: K, checked anew; the other way round: P.
//   again    motion off and on again on the same device (anti_aliasing.hpp's Update): a refusal stays, every draw by P, no second line; without one nothing of
//            the game's is held meanwhile, then K again: PICTURE.
//   check    no draw by K before the picture check is right, its line once; every binding of the game's as it was after each step of it.
//   draws    six ranges of two buffers (16 and 32 bits, bound at an offset, three that share indices): PICTURE in every frame, also where P turns to K; one
//            form a range a frame; no draw by P once the ranges are ready; 100 frames of changing sets.
//   picture  the game's own draw: depth and colours by PICTURE's bar.
//   write    the game writes its indices: UpdateSubresource, CopySubresourceRegion, CopyResource, a part, a part of no range, all; before a frame's first draw; told on
//            another thread; on a deferred context that runs 6 frames later (one line in the log); while the range is being made; between the starts of a device on
//            a card that is not listed and of one more on the listed card: PICTURE in every frame, that buffer's draws P in the next frame (after a
//            deferred write for good), the other's K.
//   back     behind a K draw with nothing bound between: a P draw, a second K draw, RestoreInputLayout, a draw of the game's own: PICTURE, the game's index
//            buffer bound; every reader (vertex_fetch::GameIndexBuffer) sees the game's, also in the frame after the pool grew.
//   long     2,000 presents of 320 random meshes that come and go: none refused, all ready within 100 presents, pool and table no longer than twice what is
//            kept at once.
//   late     at most 1 ms of the frame's thread's own time for any step; by the clock in the middle one of long's groups. long runs three times with the same
//            meshes, each from nothing: what our work costs comes each time, what other programs cost a step (their cycles in this core's caches) does not: a
//            group of presents counts by its middle run. Behind the 2,000 presents of each run one group more, its meshes so far out in their buffer that the
//            pool is made anew (2,000 presents of the game's sizes never fill its first step): that step is held to the same bar.
//   unknown  the check's shaders not there, its own indices refused, a device that is lost in each phase of the check (D3D11On12 over a D3D12 device removed for good) and behind it, no
//            ID3D11DeviceContext1, a Map that says the device is lost: P for good, one line, no crash.
//   kin      (processor) the game's own soldier meshes (RENODX_TW_SOLDIER_MESHES, run.ps1): each triangle's first corner its number, its corners the game's
//            in their turn, no table longer than vertices + triangles.
//   part "provoking_same" (run.ps1 -Base <commit>) no key on NVIDIA's card, an unlisted card, SV_PrimitiveID, the vertex number: the calls on the context by
//            method, the bindings at every draw and the pixels, written to RENODX_TW_CALLS_FILE. This tree's file and the one of the exe with that commit's
//            object_motion.hpp and soldier_host.hpp are equal byte for byte; with K on every card they are not.
//   layer    (RENODX_TW_TEST_LAYER=1) no error and no warning of the debug layer but for a pixel shader's target that is not bound.
// CONTROLS (run.ps1, provoking_<row>_<what>): each must fail its row; where the picture check is what fails, the soldiers' pixels must still be right.
#pragma once

#include <d3d11on12.h>
#include <d3d11sdklayers.h>
#include <d3d12.h>
#include <meshoptimizer.h>

#include <chrono>
#include <fstream>
#include <thread>

#include "src/games/twattila/provoking_index.hpp"  // -Base: that commit's files do not name it

// ReShade.ini's [Attila] SoldierNumber, empty: not there. No other key is set.
static std::string soldier_number;
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char* key, char* value, size_t* size) {
  if (soldier_number.empty() || std::string_view(key) != "SoldierNumber" || *size <= soldier_number.size()) return false;
  std::memcpy(value, soldier_number.c_str(), soldier_number.size() + 1);
  *size = soldier_number.size();
  return true;
}

namespace provoking {

namespace pi = twattila::provoking_index;
namespace sm = twattila::soldier_motion;
namespace fetch = twattila::vertex_fetch;
namespace fast = twattila::fast_geometry_shader;
using DirectX::PackedVector::XMConvertFloatToHalf;

// The part of the screen the soldiers stand in: 10 places a rank, 3 ranks, 96 pixels a metre.
constexpr UINT BOX_WIDTH = 1024;
constexpr UINT BOX_HEIGHT = 512;
constexpr size_t PLACES = 30;
constexpr UINT COLUMNS = 8;
constexpr UINT LINES = 4;
constexpr UINT TRIANGLES = COLUMNS * LINES * 2;
constexpr UINT INDICES = TRIANGLES * 3;  // of a whole range
constexpr UINT FILLER = 32;              // indices before the first range
constexpr UINT VERTEX_BYTES = pi::internal::CHECK_VERTEX_BYTES;
constexpr UINT ROW_BYTES = 128;

struct Vertex {
  std::array<uint16_t, 4> place;
  std::array<uint8_t, 4> bones;
  std::array<uint8_t, 4> weights;
  std::array<uint16_t, 2> uv;
  std::array<uint8_t, 4> normal;
  std::array<uint8_t, 4> tangent;
};
static_assert(sizeof(Vertex) == VERTEX_BYTES);

struct Spec {
  size_t buffer = 0;
  UINT offset = 0;  // of the bound index buffer, in indices
  UINT first_index = 0;
  UINT count = INDICES;
  UINT instances = 1;
  bool again = false;  // nothing bound since the draw before it (of the same buffer and offset)
  bool over = false;   // at the places of the draw before it
};

struct Indices {
  std::vector<uint32_t> values;
  DXGI_FORMAT format = DXGI_FORMAT_R16_UINT;
  ComPtr<ID3D11Buffer> buffer;
  [[nodiscard]] UINT Bytes() const { return (format == DXGI_FORMAT_R32_UINT ? 4 : 2); }
  [[nodiscard]] std::vector<uint8_t> Packed() const {
    std::vector<uint8_t> bytes(values.size() * Bytes());
    for (size_t at = 0; at < values.size(); ++at) std::memcpy(&bytes[at * Bytes()], &values[at], Bytes());
    return bytes;
  }
};

struct Shot {
  std::vector<uint8_t> numbers;
  std::vector<uint8_t> marks;
  std::vector<uint8_t> colour;
  std::vector<uint8_t> depth;  // asked for alone (Rig::depths)
  std::vector<uint8_t> records;
};

struct Difference {
  size_t pixels = 0;
  size_t numbered = 0;  // in both
  bool numbers = false;  // compared
  size_t wrong = 0;
  size_t come_or_go = 0;
  size_t depth = 0;
  size_t colour = 0;
  size_t last_bits = 0;  // colours or depths not equal to the bit
  size_t records = 0;    // frames
  [[nodiscard]] bool Right() const { return pixels != 0 && (!numbers || numbered != 0) && wrong == 0 && depth == 0 && colour == 0 && records == 0 && come_or_go * 100000 <= pixels; }
  [[nodiscard]] std::string Text() const {
    return std::format("{} pixels, {} with numbers: {} of another record or triangle, {} come or go, {} depths and {} colours apart ({} in their last bits), {} frames of other records", pixels, numbered, wrong, come_or_go, depth,
                       colour, last_bits, records);
  }
};

template <typename T>
static T Load(const std::vector<uint8_t>& bytes, size_t at) {
  T value = {};
  std::memcpy(&value, &bytes[at * sizeof(T)], sizeof(T));
  return value;
}

// Added to `difference`. The colour's fourth channel is 1 where anything was drawn.
static void Compare(const Shot& a, const Shot& b, Difference* difference) {
  using Colour = std::array<float, 4>;
  using Numbers = std::array<float, 2>;
  difference->records += (a.records != b.records ? 1u : 0u);
  for (size_t at = 0; at < size_t{BOX_WIDTH} * BOX_HEIGHT; ++at) {
    const auto colour_a = Load<Colour>(a.colour, at);
    const auto colour_b = Load<Colour>(b.colour, at);
    if (colour_a[3] == 0.f && colour_b[3] == 0.f) continue;
    ++difference->pixels;
    if (colour_a[3] != colour_b[3]) {
      ++difference->come_or_go;
      continue;
    }
    bool bits = colour_a != colour_b;
    float apart = 0.f;
    for (size_t channel = 0; channel < colour_a.size(); ++channel) apart = std::max(apart, std::fabs(colour_a[channel] - colour_b[channel]));
    difference->colour += (apart <= 1.f / 255.f ? 0u : 1u);
    if (!a.numbers.empty() && !b.numbers.empty()) {
      // Not numbered in both: the game's own draw.
      const bool numbered_a = Load<float>(a.marks, at) >= 2.f;
      const bool numbered_b = Load<float>(b.marks, at) >= 2.f;
      difference->numbers = true;
      difference->numbered += (numbered_a && numbered_b ? 1u : 0u);
      difference->wrong += (numbered_a == numbered_b && (!numbered_a || Load<Numbers>(a.numbers, at) == Load<Numbers>(b.numbers, at)) ? 0u : 1u);
    }
    if (!a.depth.empty() && !b.depth.empty()) {
      const auto depth_a = static_cast<int64_t>(Load<uint32_t>(a.depth, at) & 0xFFFFFF);
      const auto depth_b = static_cast<int64_t>(Load<uint32_t>(b.depth, at) & 0xFFFFFF);
      difference->depth += (std::abs(depth_a - depth_b) <= 1 ? 0u : 1u);
      bits = bits || depth_a != depth_b;
    }
    difference->last_bits += (bits ? 1u : 0u);
  }
}

// `count` of the grid's triangles in an order of their own (`step` odd), each turned by its place in it.
static void AddTriangles(UINT count, UINT step, UINT shift, std::vector<uint32_t>* indices) {
  for (UINT at = 0; at < count; ++at) {
    const UINT triangle = ((at * step) + shift) % TRIANGLES;
    const UINT cell = triangle / 2;
    const UINT corner = ((cell / COLUMNS) * (COLUMNS + 1)) + (cell % COLUMNS);
    const UINT below = corner + COLUMNS + 1;
    const std::array<UINT, 3> corners = (triangle % 2 == 0 ? std::array{corner, corner + 1, below} : std::array{below, corner + 1, below + 1});
    for (UINT of = 0; of < 3; ++of) indices->push_back(corners[(at + of) % 3]);
  }
}

// Every binding of the immediate context's a check's step could leave wrong.
static std::vector<uint64_t> Bindings() {
  std::vector<uint64_t> words;
  const auto add = [&words](auto* object) {
    words.push_back(reinterpret_cast<uint64_t>(object));
    if (object != nullptr) object->Release();
  };
  ID3D11InputLayout* layout = nullptr;
  context->IAGetInputLayout(&layout);
  add(layout);
  std::array<ID3D11Buffer*, 32> vertices = {};
  std::array<UINT, 32> strides = {};
  std::array<UINT, 32> offsets = {};
  context->IAGetVertexBuffers(0, 32, vertices.data(), strides.data(), offsets.data());
  for (auto* buffer : vertices) add(buffer);
  words.insert(words.end(), strides.begin(), strides.end());
  words.insert(words.end(), offsets.begin(), offsets.end());
  ID3D11Buffer* indices = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT offset = 0;
  context->IAGetIndexBuffer(&indices, &format, &offset);
  add(indices);
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  context->IAGetPrimitiveTopology(&topology);
  words.insert(words.end(), {static_cast<uint64_t>(format), offset, static_cast<uint64_t>(topology)});
  const auto stage = [&](auto shader, auto get_shader, auto get_constants, auto get_views, auto get_samplers) {
    (context.Get()->*get_shader)(&shader, nullptr, nullptr);
    add(shader);
    std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants = {};
    (context.Get()->*get_constants)(0, static_cast<UINT>(constants.size()), constants.data());
    for (auto* buffer : constants) add(buffer);
    std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
    (context.Get()->*get_views)(0, static_cast<UINT>(views.size()), views.data());
    for (auto* view : views) add(view);
    std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
    (context.Get()->*get_samplers)(0, static_cast<UINT>(samplers.size()), samplers.data());
    for (auto* sampler : samplers) add(sampler);
  };
  using Context = ID3D11DeviceContext;
  stage(static_cast<ID3D11VertexShader*>(nullptr), &Context::VSGetShader, &Context::VSGetConstantBuffers, &Context::VSGetShaderResources, &Context::VSGetSamplers);
  stage(static_cast<ID3D11HullShader*>(nullptr), &Context::HSGetShader, &Context::HSGetConstantBuffers, &Context::HSGetShaderResources, &Context::HSGetSamplers);
  stage(static_cast<ID3D11DomainShader*>(nullptr), &Context::DSGetShader, &Context::DSGetConstantBuffers, &Context::DSGetShaderResources, &Context::DSGetSamplers);
  stage(static_cast<ID3D11GeometryShader*>(nullptr), &Context::GSGetShader, &Context::GSGetConstantBuffers, &Context::GSGetShaderResources, &Context::GSGetSamplers);
  stage(static_cast<ID3D11PixelShader*>(nullptr), &Context::PSGetShader, &Context::PSGetConstantBuffers, &Context::PSGetShaderResources, &Context::PSGetSamplers);
  stage(static_cast<ID3D11ComputeShader*>(nullptr), &Context::CSGetShader, &Context::CSGetConstantBuffers, &Context::CSGetShaderResources, &Context::CSGetSamplers);
  ID3D11RasterizerState* rasterizer = nullptr;
  context->RSGetState(&rasterizer);
  add(rasterizer);
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports = {};
  UINT count = static_cast<UINT>(viewports.size());
  context->RSGetViewports(&count, viewports.data());
  words.push_back(count);
  for (UINT at = 0; at < count; ++at) {
    for (const float value : {viewports[at].TopLeftX, viewports[at].TopLeftY, viewports[at].Width, viewports[at].Height, viewports[at].MinDepth, viewports[at].MaxDepth}) {
      words.push_back(std::bit_cast<uint32_t>(value));
    }
  }
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
  for (auto* target : targets) add(target);
  add(depth);
  ID3D11BlendState* blend = nullptr;
  std::array<float, 4> factor = {};
  UINT mask = 0;
  context->OMGetBlendState(&blend, factor.data(), &mask);
  add(blend);
  words.push_back(mask);
  ID3D11DepthStencilState* depth_state = nullptr;
  UINT stencil = 0;
  context->OMGetDepthStencilState(&depth_state, &stencil);
  add(depth_state);
  words.push_back(stencil);
  return words;
}

// The host's step, timed; while the check runs, the game's bindings before and after it.
static double longest_step = 0.0;  // ms of its own
static size_t steps_with_other_bindings = 0;
static size_t steps_checked = 0;

struct Time {
  double wall = 0.0;  // ms
  double own = 0.0;   // the same without what other programs take of it: this thread's cycles
};
static Time Measure(const std::function<void()>& work) {
  const auto measure = [](const auto& measured) {
    const auto start = std::chrono::steady_clock::now();
    ULONG64 before = 0;
    ULONG64 after = 0;
    QueryThreadCycleTime(GetCurrentThread(), &before);
    measured();
    QueryThreadCycleTime(GetCurrentThread(), &after);
    return Time{.wall = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), .own = static_cast<double>(after - before)};
  };
  static const double cycles = [&measure] {  // a millisecond's
    double most = 0.0;
    for (int part = 0; part < 20; ++part) {
      const Time spin = measure([] {
        for (const auto start = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2);) {}
      });
      most = std::max(most, spin.own / spin.wall);
    }
    return most;
  }();
  Time time = measure(work);
  time.own /= cycles;
  return time;
}

static void TimedStep(ID3D11Device* of, ID3D11DeviceContext* native, bool drew) {
  const bool checking = pi::Wanted() && pi::internal::state.check.phase != pi::internal::Phase::RIGHT;
  const std::vector<uint64_t> before = (checking ? Bindings() : std::vector<uint64_t>());
  const double time = Measure([&] { twattila::soldier_host::internal::Step(of, native, drew); }).own;
  if (pi::internal::state.device != nullptr) longest_step = std::max(longest_step, time);
  if (!checking) return;
  ++steps_checked;
  steps_with_other_bindings += (Bindings() == before ? 0u : 1u);
}

enum class Form : char { GAME = 'G', PROVOKING = 'K', CARD = 'P', VERTEX = 'V', NVIDIA = 'N' };

static Host* host = nullptr;
static bool refused_with_one_line = false;  // TestDraws' K, for the controls of the picture check
static bool draws_right = false;

struct Card {
  const char* vendor = nullptr;  // none: the real one
  const char* device = nullptr;
};
constexpr Card LISTED = {"1002", "731F"};
constexpr Card UNLISTED = {"1002", "73DF"};

static void SetCard(const Card& card) {
  SetEnvironmentVariableA("RENODX_TW_FAKE_VENDOR", card.vendor);
  SetEnvironmentVariableA("RENODX_TW_FAKE_DEVICE", card.device);
}

struct Rig {
  bool motion = true;
  bool depths = false;
  uint32_t own_vendor = twattila::dlaa_bridge::gpu_vendor.load();
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11DepthStencilState> less_equal;
  ComPtr<ID3D11ShaderResourceView> page;
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> rows;
  std::vector<Indices> indices;
  std::vector<Form> forms;  // the last frame's draws'
  fetch::Bound games;       // the last K draw's own binding
  size_t frames = 0;
  size_t early = 0;           // draws by K before the check was right
  size_t two_forms = 0;       // frames in which a range had two
  size_t readers_wrong = 0;   // GameIndexBuffer behind a K draw
  size_t not_put_back = 0;    // the game's index buffer behind RestoreInputLayout or RestoreBindings
  Difference settling;        // Settle's frames against its first one

  // The add-on on this card with SoldierNumber=`number` (empty: no key); `with_motion` false: the game alone.
  explicit Rig(const std::string& number, const Card& card = LISTED, bool with_motion = true) : motion(with_motion) {
    SetCard(card);
    soldier_number = number;
    DeleteFileW(fast::internal::MarkPath().c_str());
    longest_step = 0.0;
    steps_with_other_bindings = 0;
    steps_checked = 0;
    Start(host, SOLDIER);
    twattila::dlaa_bridge::gpu_vendor.store(0);
    static const auto check_vertex_code = CompileFile("soldier_check_vs.vs_4_0");
    static const auto check_pixel_code = CompileFile("soldier_check.ps_4_0");
    static const auto check_parts_code = CompileFile("soldier_check_parts.ps_4_0");
    om::Shaders shaders = om::internal::state.shaders;
    shaders.soldiers = twattila::soldier_host::Install({}, {.check_vertex_shader = check_vertex_code, .check_pixel_shader = check_pixel_code, .check_parts_pixel_shader = check_parts_code});
    Require(shaders.soldiers.has_value(), "the soldiers' host");
    if (shaders.soldiers->step != nullptr) shaders.soldiers->step = TimedStep;
    om::internal::drawn_motion_format.store(DXGI_FORMAT_R32G32_FLOAT);
    om::internal::drawn_depth_format.store(DXGI_FORMAT_R32_FLOAT);
    om::Install(shaders, [](ID3D11Buffer*, om::View* view) { return MakeView(nullptr, view); });
    const auto tell = [](reshade::api::pipeline_subobject_type type, reshade::api::pipeline_stage stage, uint32_t hash, const void* handle, const std::vector<uint8_t>& code) {
      reshade::api::shader_desc desc = {};
      desc.code = code.data();
      desc.code_size = code.size();
      const reshade::api::pipeline_subobject subobject = {type, 1, &desc};
      renodx::utils::pipeline::PipelineInfo info;
      info.pipeline = {reinterpret_cast<uint64_t>(handle)};
      info.shader_details.push_back({.subobject_index = 0, .shader_hash = hash, .stage = stage});
      om::internal::OnInitPipeline(&info, 1, &subobject);
    };
    tell(reshade::api::pipeline_subobject_type::pixel_shader, reshade::api::pipeline_stage::pixel_shader, 1, game_pixel_shader.Get(), game_pixel_code);
    tell(reshade::api::pipeline_subobject_type::vertex_shader, reshade::api::pipeline_stage::vertex_shader, SOLDIER.hash, host->game_shader.Get(), host->game_code);
    // The game's soldier layout, as the picture check has it.
    const auto& game_layout = pi::internal::CHECK_LAYOUT;
    Require(SUCCEEDED(device->CreateInputLayout(game_layout.data(), static_cast<UINT>(game_layout.size()), host->game_code.data(), host->game_code.size(), layout.GetAddressOf())), "the soldiers' layout");
    std::vector<reshade::api::input_element> elements;
    for (const auto& element : game_layout) {
      elements.push_back({.semantic = element.SemanticName, .semantic_index = element.SemanticIndex, .format = static_cast<reshade::api::format>(element.Format), .buffer_binding = element.InputSlot,
                          .offset = element.AlignedByteOffset, .instance_step_rate = element.InstanceDataStepRate});
    }
    const reshade::api::pipeline_subobject said = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = static_cast<uint32_t>(elements.size()), .data = elements.data()};
    om::internal::OnInitInputLayout(&mock_device, {}, 1, &said, {reinterpret_cast<uint64_t>(layout.Get())});
    constexpr D3D11_DEPTH_STENCIL_DESC DEPTH = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
    Require(SUCCEEDED(device->CreateDepthStencilState(&DEPTH, less_equal.GetAddressOf())), "a depth state");
    // Every bone at rest: a row of four texels each is one of the identity's.
    constexpr UINT PAGE = 256;
    std::vector<std::array<float, 4>> texels(size_t{PAGE} * 4);
    for (size_t texel = 0; texel < texels.size(); ++texel) texels[texel][texel % 3] = 1.f;
    constexpr D3D11_TEXTURE2D_DESC PAGE_DESC = {.Width = PAGE, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0},
                                                .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = PAGE * 16};
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(device->CreateTexture2D(&PAGE_DESC, &data, texture.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, page.GetAddressOf())), "a page");
    om::SetFetchVertices(true);
    MeetDevice();
    frame_number = 1000;
    time_now = 1.f;
  }

  Rig(const Rig&) = delete;
  Rig& operator=(const Rig&) = delete;

  ~Rig() {
    om::internal::RestoreBindings(context.Get());
    context->ClearState();
    om::SetActive(false);
    om::ClearMotionTargets();
    twattila::soldier_host::Uninstall();
    om::Uninstall();
    om::SetFetchVertices(false);
    DeleteFileW(fast::internal::MarkPath().c_str());
    SetCard({});
    soldier_number.clear();
    twattila::dlaa_bridge::gpu_vendor.store(own_vendor);
  }

  // The game's device as ReShade tells of it, then the meshes the game makes on it.
  void MeetDevice() {
    Raise<reshade::addon_event::init_device>(static_cast<reshade::api::device*>(&mock_device));
    std::array<Vertex, ((COLUMNS + 1) * (LINES + 1)) + 1> mesh = {};  // the first one before the buffer's offset
    for (UINT at = 0; at + 1 < mesh.size(); ++at) {
      const UINT column = at % (COLUMNS + 1);
      const UINT line = at / (COLUMNS + 1);
      mesh[at + 1] = {.place = {XMConvertFloatToHalf(0.8f * static_cast<float>(column) / COLUMNS), XMConvertFloatToHalf(1.2f * static_cast<float>(line) / LINES), 0, XMConvertFloatToHalf(1.f)},
                      .weights = {0, 0, 255, 255},
                      .uv = {XMConvertFloatToHalf(static_cast<float>(column) / COLUMNS), XMConvertFloatToHalf(static_cast<float>(line) / LINES)},
                      .normal = {static_cast<uint8_t>(100 + at), 128, 255, 255},
                      .tangent = {255, static_cast<uint8_t>(4 * at), 128, 255}};
    }
    std::vector<std::array<float, ROW_BYTES / 4>> places(PLACES);
    for (size_t at = 0; at < places.size(); ++at) {
      std::ranges::copy(At(-4.9 + static_cast<double>(at % 10), -0.9 + (1.6 * static_cast<double>(at / 10)), 0.0), places[at].begin());
    }
    vertices = MakeBuffer(sizeof(mesh), D3D11_BIND_VERTEX_BUFFER, mesh.data(), D3D11_USAGE_IMMUTABLE);
    rows = MakeBuffer(static_cast<UINT>(places.size() * ROW_BYTES), D3D11_BIND_VERTEX_BUFFER, places.data(), D3D11_USAGE_IMMUTABLE);
    MakeIndices();
  }

  // Two buffers of 16 and of 32 bits: the filler, then three whole ranges, each in an order of its own.
  void MakeIndices() {
    indices.clear();
    for (const DXGI_FORMAT format : {DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R32_UINT}) {
      Indices made = {.values = std::vector<uint32_t>(FILLER), .format = format};
      for (const UINT step : {1u, 5u, 11u}) AddTriangles(TRIANGLES, step, step * 7, &made.values);
      AddIndices(std::move(made));
    }
  }

  void AddIndices(Indices made) {
    const auto packed = made.Packed();
    made.buffer = MakeBuffer(static_cast<UINT>(packed.size()), D3D11_BIND_INDEX_BUFFER, packed.data());
    indices.push_back(std::move(made));
  }

  // The device goes and comes again as `card`'s.
  void ChangeCard(const Card& card) {
    om::internal::RestoreBindings(context.Get());
    context->ClearState();
    Raise<reshade::addon_event::destroy_device>(static_cast<reshade::api::device*>(&mock_device));
    om::OnDestroyDevice(device.Get());
    SetCard(card);
    MeetDevice();
  }

  [[nodiscard]] fetch::Bound Bound() const {
    ComPtr<ID3D11Buffer> buffer;  // held by the context
    fetch::Bound bound;
    context->IAGetIndexBuffer(buffer.GetAddressOf(), &bound.format, &bound.offset);
    bound.buffer = buffer.Get();
    return bound;
  }

  static bool Same(const fetch::Bound& a, const fetch::Bound& b) { return a.buffer == b.buffer && a.format == b.format && a.offset == b.offset; }

  void NotePutBack() { not_put_back += (Same(Bound(), games) ? 0u : 1u); }

  void Draw(const Spec& spec, size_t place) {
    const Indices& of = indices[spec.buffer];
    if (!spec.again) {
      BindGame(*host, nullptr, nullptr, less_equal.Get());
      context->IASetInputLayout(layout.Get());
      context->IASetIndexBuffer(of.buffer.Get(), of.format, spec.offset * of.Bytes());
      context->PSSetShaderResources(0, 1, page.GetAddressOf());
      context->VSSetShaderResources(0, 1, page.GetAddressOf());
      om::internal::ForgetKeptSlots();
    }
    const std::array<ID3D11Buffer*, 2> buffers = {vertices.Get(), rows.Get()};
    constexpr std::array<UINT, 2> STRIDES = {VERTEX_BYTES, ROW_BYTES};
    const std::array<UINT, 2> offsets = {VERTEX_BYTES, static_cast<UINT>(place * ROW_BYTES)};
    context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), offsets.data());
    Form form = Form::GAME;
    if (motion) {
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> command = {
          .cmd_list = &cmd_list, .arguments = {.index_count = spec.count, .instance_count = spec.instances, .first_index = spec.first_index}, .callback_data = host->rows.data()};
      const auto& draws = om::internal::state.objects.soldiers.draws;
      const size_t before = draws.size();
      bool draw_again = false;
      if (!om::internal::DrawObjectMotion(command, &draw_again)) om::internal::RestoreBindings(context.Get());
      if (draws.size() == before + 1) {
        const auto& entry = draws.back();
        const fetch::Bound own = {.buffer = of.buffer.Get(), .format = of.format, .offset = spec.offset * of.Bytes()};
        if (entry.number == sm::NumberForm::VERTEX) {
          form = Form::VERTEX;
        } else if (!entry.by_geometry) {
          form = Form::CARD;
        } else if (om::internal::state.soldier.geometry_shader != nullptr) {
          form = Form::NVIDIA;
        } else {
          form = Form::PROVOKING;
          games = own;
          early += (pi::internal::state.check.phase == pi::internal::Phase::RIGHT ? 0u : 1u);
          readers_wrong += (Bound().buffer == pi::internal::state.pool.buffer.Get() && Same(fetch::GameIndexBuffer(Bound()), games) ? 0u : 1u);
        }
        // The passes read the triangle by its number in the game's own order.
        const fetch::Bound told = {.buffer = entry.index_buffer.Get(), .format = entry.index_format, .offset = entry.index_offset};
        readers_wrong += (Same(told, own) && entry.first_index == spec.first_index ? 0u : 1u);
      }
    }
    forms.push_back(form);
    context->DrawIndexedInstanced(spec.count, spec.instances, spec.first_index, 0, 0);
  }

  static std::vector<uint8_t> ReadBox(ID3D11Texture2D* texture, UINT bytes) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const D3D11_TEXTURE2D_DESC box_desc = {.Width = BOX_WIDTH, .Height = BOX_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format, .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT};
    ComPtr<ID3D11Texture2D> box;
    D3D11_TEXTURE2D_DESC own = box_desc;
    own.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Require(SUCCEEDED(device->CreateTexture2D(&own, nullptr, box.GetAddressOf())), "the box");
    constexpr UINT LEFT = (WIDTH - BOX_WIDTH) / 2;
    constexpr UINT TOP = (HEIGHT - BOX_HEIGHT) / 2;
    constexpr D3D11_BOX PART = {.left = LEFT, .top = TOP, .front = 0, .right = LEFT + BOX_WIDTH, .bottom = TOP + BOX_HEIGHT, .back = 1};
    context->CopySubresourceRegion(box.Get(), 0, 0, 0, 0, texture, 0, &PART);
    return ReadTexture(box.Get(), bytes);
  }

  // A present, then `specs` drawn; `behind`: after a draw, by its number.
  void Frame(const std::vector<Spec>& specs, Shot* shot = nullptr, const std::function<void(size_t)>& behind = {}) {
    // What the last frame's last K draw left bound is the game's to every reader, also where the present makes the pool anew.
    const bool ours_bound = !forms.empty() && forms.back() == Form::PROVOKING && !behind_put_back;
    behind_put_back = false;
    om::ClearMotionTargets();
    if (ours_bound) readers_wrong += (Same(fetch::GameIndexBuffer(Bound()), games) ? 0u : 1u);
    om::SetActive(motion);
    BeginFrame(Camera(0.f, 1.5f, -20.f), FRAME);
    context->ClearRenderTargetView(color_views[0].Get(), std::array<float, 4>{}.data());
    forms.clear();
    size_t place = 0;
    size_t last_place = 0;
    for (size_t at = 0; at < specs.size(); ++at) {
      if (!specs[at].over) {
        last_place = place;
        place += specs[at].instances;
      }
      Require(place <= PLACES, "places for the soldiers");
      Draw(specs[at], last_place);
      if (behind) behind(at);
    }
    for (size_t at = 0; at < specs.size(); ++at) {
      for (size_t other = 0; other < at; ++other) {
        const bool same = specs[at].buffer == specs[other].buffer && specs[at].offset + specs[at].first_index == specs[other].offset + specs[other].first_index && specs[at].count == specs[other].count;
        two_forms += (same && forms[at] != forms[other] ? 1u : 0u);
      }
    }
    ++frames;
    EndFrame();
    if (shot == nullptr) return;
    *shot = {.colour = ReadBox(colors[0].Get(), 16)};
    if (depths) {
      const auto whole = ReadTexture(depth_texture.Get(), 4);
      shot->depth.resize(size_t{BOX_WIDTH} * BOX_HEIGHT * 4);
      for (size_t y = 0; y < BOX_HEIGHT; ++y) {
        std::memcpy(&shot->depth[y * BOX_WIDTH * 4], &whole[(((y + ((HEIGHT - BOX_HEIGHT) / 2)) * WIDTH) + ((WIDTH - BOX_WIDTH) / 2)) * 4], size_t{BOX_WIDTH} * 4);
      }
    }
    if (!motion) return;
    const auto& objects = om::internal::state.objects;
    Require(objects.drawn_motion && objects.drawn_depth, "the motion's targets");
    shot->numbers = ReadBox(objects.drawn_motion.Get(), 8);
    shot->marks = ReadBox(objects.drawn_depth.Get(), 4);
    const auto& records = objects.soldiers.records;
    if (const auto& side = records.sides[records.index]; side.buffer) shot->records = ReadBuffer(side.buffer.Get(), static_cast<UINT>(place + Overs(specs)) * sm::RECORD_BYTES);
  }

  static size_t Overs(const std::vector<Spec>& specs) {
    size_t count = 0;
    for (const Spec& spec : specs) count += (spec.over ? spec.instances : 0u);
    return count;
  }

  // Frames of `specs` until every draw of one has `form` (true) or `most` are over: all of them the first one's picture.
  bool Settle(const std::vector<Spec>& specs, Form form = Form::PROVOKING, int most = 600) {
    Shot first;
    Frame(specs, &first);
    for (int present = 0; present < most; ++present) {
      if (std::ranges::all_of(forms, [form](Form drawn) { return drawn == form; })) return true;
      Sleep(1);
      Shot now;
      Frame(specs, &now);
      Compare(first, now, &settling);
    }
    return false;
  }

  bool behind_put_back = false;  // the last frame's last draw was followed by a put back
};

static std::string Forms(const std::vector<Form>& forms) {
  std::string text;
  for (const Form form : forms) text += static_cast<char>(form);
  return text;
}

// Three ranges of each buffer: whole, whole, the second half of the first and the first half of the second; the first one's start with fewer indices.
static std::vector<Spec> Draws() {
  std::vector<Spec> specs;
  for (size_t buffer = 0; buffer < 2; ++buffer) {
    const UINT offset = (buffer == 0 ? 3u : 5u);
    const UINT first = FILLER - offset;
    specs.push_back({.buffer = buffer, .offset = offset, .first_index = first, .instances = 3});
    specs.push_back({.buffer = buffer, .offset = offset, .first_index = first + INDICES, .instances = 2});
    specs.push_back({.buffer = buffer, .offset = offset, .first_index = first + (INDICES / 2), .instances = 2});
    specs.push_back({.buffer = buffer, .offset = offset, .first_index = first, .count = INDICES / 2, .instances = 1});
    specs.push_back({.buffer = buffer, .first_index = FILLER + (2 * INDICES), .instances = 2});
  }
  return specs;
}

// `script` numbered by the card and by K: its shots' differences. `rig` is K's, for the rows after it.
using Script = std::function<void(Rig*, std::vector<Shot>*)>;
static Difference Twice(const Script& script, const std::function<void(const Rig&)>& judge, const Card& card = LISTED) {
  std::vector<Shot> wanted;
  {
    Rig rig("primitive", card);
    script(&rig, &wanted);
  }
  std::vector<Shot> shots;
  Rig rig("", card);
  script(&rig, &shots);
  Require(shots.size() == wanted.size() && !shots.empty(), "as many shots");
  Difference difference;
  for (size_t at = 0; at < shots.size(); ++at) Compare(wanted[at], shots[at], &difference);
  judge(rig);
  return difference;
}

static bool ByTheCard(const Rig&) { return soldier_number == "primitive"; }

static void TestList() {
  size_t listed = 0;
  size_t others = 0;
  for (uint32_t number = 0; number <= 0xFFFF; ++number) {
    listed += (pi::Listed({.vendor = 0x1002, .device = number}) ? 1u : 0u);
    for (const uint32_t vendor : {0x10DEu, 0x8086u, 0x1414u, 0u}) others += (pi::Listed({.vendor = vendor, .device = number}) ? 1u : 0u);
  }
  constexpr std::array<uint32_t, 22> RX_5000 = {0x7310, 0x7312, 0x7318, 0x7319, 0x731A, 0x731B, 0x731E, 0x731F, 0x7360, 0x7362, 0x7340,
                                                0x7341, 0x7347, 0x734F, 0x7343, 0x13DB, 0x13F9, 0x13FA, 0x13FB, 0x13FC, 0x13FE, 0x143F};
  const bool all = std::ranges::all_of(RX_5000, [](uint32_t number) { return pi::Listed({.vendor = 0x1002, .device = number}); });
  const bool none = std::ranges::none_of(std::array{0x73DFu, 0x73BFu, 0x744Cu, 0x67DFu, 0x687Fu, 0x7311u, 0u}, [](uint32_t number) { return pi::Listed({.vendor = 0x1002, .device = number}); });
  Check(all && none && listed == RX_5000.size() && others == 0, "T-PROVOKING list", std::format("{} of AMD's numbers, {} of other vendors'", listed, others));
}

static void TestCards() {
  struct Cell {
    Card card;
    const char* name;
    bool nvidia;
    bool listed;
  };
  const std::array<Cell, 6> cells = {{{{}, "the real card", true, false}, {LISTED, "1002 731F", false, true}, {UNLISTED, "1002 73DF", false, false},
                                     {{"8086", "56A0"}, "8086 56A0", false, false}, {{"0", "0"}, "0 0", false, false}, {{"1002", nullptr}, "1002 alone", false, false}}};
  const std::vector<Spec> specs = Draws();
  const int failures_before = failures;
  for (const char* number : {"provoking", "", "first", "nvidia", "primitive", "vertex"}) {
    const std::string key = number;
    for (const Cell& cell : cells) {
      const bool wants = key == "provoking" || (cell.listed && key != "primitive" && key != "vertex");
      const Form form = (wants ? Form::PROVOKING : (key == "vertex" ? Form::VERTEX : Form::CARD));
      for (const bool fast_vertices : {true, false}) {
        if (!fast_vertices && !wants) continue;
        Rig rig(key, cell.card);
        om::SetFetchVertices(fast_vertices);
        const bool by_nvidia = cell.nvidia && (key.empty() || key == "first" || key == "nvidia");
        // NVIDIA's own check takes its time and may refuse: hers or the card's own, never K.
        const bool settled = rig.Settle(specs, form, (wants ? 600 : 0));
        if (!wants) {
          for (int frame = 0; frame < 30; ++frame) rig.Frame(specs);
        }
        const bool right_form = (by_nvidia ? std::ranges::all_of(rig.forms, [](Form drawn) { return drawn == Form::NVIDIA || drawn == Form::CARD; })
                                           : std::ranges::all_of(rig.forms, [&](Form drawn) { return drawn == form; }));
        D3D11_BUFFER_DESC desc = {};
        rig.vertices->GetDesc(&desc);
        const bool raw = (desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS) != 0;
        const auto& state = pi::internal::state;
        const bool nothing = state.device == nullptr && state.ranges.empty() && !state.pool.buffer && !state.table.buffer && state.worker == nullptr;
        Check(right_form && (settled || !wants) && raw == (wants || cell.nvidia) && nothing == !wants && (rig.settling.pixels == 0 || rig.settling.Right()) && rig.early == 0,
              std::format("T-PROVOKING cards SoldierNumber={} on {}{}", key, cell.name, (fast_vertices ? "" : ", Fast Soldier Vertices off")),
              std::format("{} ({} asked for), raw views {}, {} of K's", Forms(rig.forms), static_cast<char>(form), raw, (nothing ? "nothing" : "objects")));
        if (!control_header.empty() && failures != failures_before) return;  // caught: the other cards would wait their 600 frames out
      }
    }
  }
}

static void TestDevice() {
  const std::vector<Spec> specs = Draws();
  for (const bool listed_last : {true, false}) {
    Rig rig("", (listed_last ? UNLISTED : LISTED));
    const bool first = rig.Settle(specs, (listed_last ? Form::CARD : Form::PROVOKING));
    rig.ChangeCard(listed_last ? LISTED : UNLISTED);
    const bool nothing = pi::internal::state.ranges.empty() && !pi::internal::state.pool.buffer;
    rig.early = 0;
    const size_t checked = steps_checked;
    const bool second = rig.Settle(specs, (listed_last ? Form::PROVOKING : Form::CARD));
    for (int frame = 0; frame < 30; ++frame) rig.Frame(specs);
    const bool stays = std::ranges::all_of(rig.forms, [&](Form form) { return form == (listed_last ? Form::PROVOKING : Form::CARD); });
    Check(first && nothing && second && stays && rig.early == 0 && (!listed_last || steps_checked > checked) && rig.settling.wrong == 0,
          std::string("T-PROVOKING device: first ") + (listed_last ? "an unlisted card's, then a listed one's" : "a listed card's, then an unlisted one's"),
          std::format("{}, {} after its device went, then {}", first, (nothing ? "nothing" : "something left"), Forms(rig.forms)));
  }
}

static void TestAgain() {
  const std::vector<Spec> specs = Draws();
  const auto& state = pi::internal::state;
  // The player's anti-aliasing off: the motion's objects go, no present steps this any more.
  const auto turn_off = [] {
    om::internal::RestoreBindings(context.Get());
    context->ClearState();
    const std::unique_lock lock(om::internal::state.mutex);
    om::internal::state.objects = {};
    for (auto& view : om::internal::drawn_target_views) view.store(0);
    pi::internal::Release();
  };
  for (const bool refused : {true, false}) {
    refusal_lines = 0;
    Rig rig("");
    const bool first = rig.Settle(specs);
    if (refused) pi::Refuse("test");
    turn_off();
    const bool nothing = state.ranges.empty() && state.batches.empty() && !state.pool.buffer && !state.table.buffer;
    size_t others = 0;  // draws of another form than P while it is refused
    if (refused) {
      for (int frame = 0; frame < 600; ++frame) {  // as long as Settle waits for K
        rig.Frame(specs);
        others += static_cast<size_t>(std::ranges::count_if(rig.forms, [](Form form) { return form != Form::CARD; }));
        Sleep(1);
      }
    }
    const bool settled = rig.Settle(specs, (refused ? Form::CARD : Form::PROVOKING));
    Check(first && nothing && settled && others == 0 && pi::Wanted() != refused && refusal_lines == (refused ? 1u : 0u) && rig.early == 0 && rig.settling.Right(),
          std::string("T-PROVOKING again: motion off and on, ") + (refused ? "refused before" : "not refused"),
          std::format("{} meanwhile, then {}, {} draws of another form, {} lines; {}", (nothing ? "nothing" : "something held"), Forms(rig.forms), others, refusal_lines, rig.settling.Text()));
  }
}

static void TestDraws() {
  const std::vector<Spec> specs = Draws();
  right_lines = 0;
  refusal_lines = 0;
  bool settled = true;
  size_t late_ones = 0;
  const Difference difference = Twice(
      [&](Rig* rig, std::vector<Shot>* shots) {
        const bool by_card = ByTheCard(*rig);
        rig->Frame(specs, &shots->emplace_back());  // the first one
        if (!by_card) settled = rig->Settle(specs);
        // Changing sets of them, one twice, the second over the first.
        for (size_t frame = 0; frame < 100; ++frame) {
          std::vector<Spec> some;
          for (size_t at = 0; at < 4; ++at) some.push_back(specs[(frame + (at * (1 + (frame % 3)))) % specs.size()]);
          some.push_back(some.back());
          some.back().over = true;
          rig->Frame(some, &shots->emplace_back());
          if (!by_card) late_ones += static_cast<size_t>(std::ranges::count_if(rig->forms, [](Form form) { return form != Form::PROVOKING; }));
        }
      },
      [&](const Rig& rig) {
        const bool refused = !pi::Wanted();
        const std::string text = std::format("settled {}, {} draws by the card behind it, {} lines \"right\", {} refusals; {} frames; before it: {}", settled, late_ones, right_lines, refusal_lines, rig.frames,
                                             rig.settling.Text());
        Check(settled && late_ones == 0 && right_lines == 1 && refusal_lines == 0 && rig.settling.Right() && rig.early == 0, "T-PROVOKING check, then all draws", text);
        Check(rig.two_forms == 0, "T-PROVOKING draws: one form a range a frame", std::format("{} times two", rig.two_forms));
        Check(rig.readers_wrong == 0, "T-PROVOKING draws: every reader sees the game's index buffer", std::format("{} times not", rig.readers_wrong));
        Check(steps_checked != 0 && steps_with_other_bindings == 0, "T-PROVOKING check: the game's bindings", std::format("{} of {} steps left others", steps_with_other_bindings, steps_checked));
        Check(longest_step <= 1.0, "T-PROVOKING late: the frame's thread", std::format("{:.3f} ms of its own the longest step", longest_step));
        // Where the check's word is what fails, the pixels must be right by the card's own numbers.
        refused_with_one_line = refused && refusal_lines == 1;
      });
  draws_right = difference.Right();
  Check(difference.Right(), "T-PROVOKING draws: 101 frames against SV_PrimitiveID's", difference.Text());
}

static void TestPicture() {
  const std::vector<Spec> specs = Draws();
  std::array<Shot, 2> shots;
  {
    Rig rig("primitive", {}, false);
    rig.depths = true;
    rig.Frame(specs, shots.data());
  }
  Rig rig("");
  const bool settled = rig.Settle(specs);
  rig.depths = true;
  rig.Frame(specs, &shots[1]);
  Difference difference;
  shots[1].records.clear();
  Compare(shots[0], shots[1], &difference);
  Check(settled && difference.Right(), "T-PROVOKING picture: the game's own", std::format("{}; {}", Forms(rig.forms), difference.Text()));
}

enum class Way : uint8_t { UPDATE, UPDATE_ALL, UPDATE_NO_RANGE, COPY_REGION, COPY_ALL, OTHER_THREAD, WHILE_MADE, DEFERRED_UPDATE, DEFERRED_COPY, BETWEEN_FRAMES, OTHER_DEVICE, WAYS };
constexpr std::array<const char*, static_cast<size_t>(Way::WAYS)> WAY_NAMES = {"UpdateSubresource of a part", "UpdateSubresource of all", "UpdateSubresource of a part no range has", "CopySubresourceRegion", "CopyResource",
                                                                               "told on another thread", "while the ranges are made", "UpdateSubresource on a deferred context", "CopySubresourceRegion on a deferred context",
                                                                               "UpdateSubresource between a present and the first draw",
                                                                               "behind the start of a device on a card that is not listed"};

static void TestWrite() {
  const std::vector<Spec> specs = Draws();
  deferred_lines = 0;
  for (size_t of = 0; of < WAY_NAMES.size(); ++of) {
    const auto way = static_cast<Way>(of);
    const bool deferred = way == Way::DEFERRED_UPDATE || way == Way::DEFERRED_COPY;
    std::string after;
    bool forms_right = true;
    // The written buffer's draws by the card, the other's by K.
    const auto judge_forms = [&](const Rig& rig) {
      after = Forms(rig.forms);
      for (size_t at = 0; at < specs.size(); ++at) forms_right = forms_right && rig.forms[at] == (specs[at].buffer == 0 ? Form::CARD : Form::PROVOKING);
    };
    const Difference difference = Twice(
        [&](Rig* rig, std::vector<Shot>* shots) {
          const bool by_card = ByTheCard(*rig);
          if (!by_card) forms_right = rig->Settle(specs) && forms_right;
          if (way == Way::WHILE_MADE) {
            rig->MakeIndices();
            rig->Frame(specs, &shots->emplace_back());  // asked for
            rig->Frame(specs, &shots->emplace_back());  // their copies made
          }
          // New orders for the first two ranges; the filler alone where no range is to be touched.
          Indices& written = rig->indices[0];
          Indices next = {.values = std::vector<uint32_t>(FILLER), .format = written.format};
          for (const UINT step : {13u, 3u}) AddTriangles(TRIANGLES, step, step, &next.values);
          next.values.insert(next.values.end(), written.values.begin() + FILLER + (2 * INDICES), written.values.end());
          UINT first = FILLER;
          UINT count = 2 * INDICES;
          if (way == Way::UPDATE_NO_RANGE) {
            next.values = written.values;
            first = 0;
            count = FILLER;
          } else if (way == Way::UPDATE_ALL || way == Way::COPY_ALL) {
            first = 0;
            count = static_cast<UINT>(next.values.size());
          }
          const auto packed = next.Packed();
          const auto source = MakeBuffer(static_cast<UINT>(packed.size()), D3D11_BIND_INDEX_BUFFER, packed.data());
          const D3D11_BOX box = {.left = first * next.Bytes(), .top = 0, .front = 0, .right = (first + count) * next.Bytes(), .bottom = 1, .back = 1};
          const uint8_t* const data = packed.data() + box.left;
          const uint64_t bytes = box.right - box.left;
          const reshade::api::resource from = {reinterpret_cast<uint64_t>(source.Get())};
          const reshade::api::resource to = {reinterpret_cast<uint64_t>(written.buffer.Get())};
          const auto tell_update = [&](uint64_t size) {
            Raise<reshade::addon_event::update_buffer_region>(static_cast<reshade::api::device*>(&mock_device), static_cast<const void*>(data), to, uint64_t{box.left}, size);
          };
          const auto copy_region = [&](mock::CommandList* list) {
            Raise<reshade::addon_event::copy_buffer_region>(static_cast<reshade::api::command_list*>(list), from, uint64_t{box.left}, to, uint64_t{box.left}, bytes);
            list->native->CopySubresourceRegion(written.buffer.Get(), 0, box.left, 0, 0, source.Get(), 0, &box);
          };
          switch (way) {
            case Way::UPDATE_ALL:
              tell_update(UINT64_MAX);
              context->UpdateSubresource(written.buffer.Get(), 0, nullptr, packed.data(), 0, 0);
              break;
            case Way::COPY_REGION: copy_region(&cmd_list); break;
            case Way::COPY_ALL:
              Raise<reshade::addon_event::copy_resource>(static_cast<reshade::api::command_list*>(&cmd_list), from, to);
              context->CopyResource(written.buffer.Get(), source.Get());
              break;
            case Way::OTHER_THREAD:
              std::thread([&] { tell_update(bytes); }).join();
              context->UpdateSubresource(written.buffer.Get(), 0, &box, data, 0, 0);
              break;
            case Way::DEFERRED_UPDATE:
            case Way::DEFERRED_COPY: {
              mock::CommandList list;
              list.owner = &mock_device;
              Require(SUCCEEDED(device->CreateDeferredContext(0, list.native.GetAddressOf())), "a deferred context");
              if (way == Way::DEFERRED_COPY) {
                copy_region(&list);
              } else {
                Raise<reshade::addon_event::update_buffer_region_command>(static_cast<reshade::api::command_list*>(&list), static_cast<const void*>(data), to, uint64_t{box.left}, bytes);
                // Without a box: where the driver has no command lists of its own, the runtime reads a boxed source at another place (UpdateSubresource's page).
                list.native->UpdateSubresource(written.buffer.Get(), 0, nullptr, packed.data(), 0, 0);
              }
              ComPtr<ID3D11CommandList> commands;
              Require(SUCCEEDED(list.native->FinishCommandList(FALSE, commands.GetAddressOf())), "a command list");
              for (int frame = 0; frame < 6; ++frame) {
                rig->Frame(specs, &shots->emplace_back());
                if (!by_card) judge_forms(*rig);
                Sleep(2);
              }
              context->ExecuteCommandList(commands.Get(), TRUE);
              break;
            }
            case Way::OTHER_DEVICE: {
              const auto start_device = [](const Card& card) {
                SetCard(card);
                Raise<reshade::addon_event::init_device>(static_cast<reshade::api::device*>(&mock_device));
              };
              start_device(UNLISTED);
              tell_update(bytes);
              context->UpdateSubresource(written.buffer.Get(), 0, &box, data, 0, 0);
              start_device(LISTED);
              break;
            }
            case Way::BETWEEN_FRAMES: om::ClearMotionTargets(); [[fallthrough]];  // no draw waits for its passes now
            default:
              tell_update(bytes);
              context->UpdateSubresource(written.buffer.Get(), 0, &box, data, 0, 0);
          }
          written.values = next.values;
          for (int frame = 0; frame < 24; ++frame) {
            rig->Frame(specs, &shots->emplace_back());
            if (!by_card && ((frame == 0 && way != Way::WHILE_MADE) || deferred)) judge_forms(*rig);
            Sleep(2);
          }
          if (!by_card && !deferred) forms_right = rig->Settle(specs) && forms_right;
          rig->Frame(specs, &shots->emplace_back());
        },
        [](const Rig&) {});
    Check(forms_right && difference.Right(), std::string("T-PROVOKING write: ") + WAY_NAMES[of], std::format("{} after it; {}", after, difference.Text()));
  }
  Check(deferred_lines == 1, "T-PROVOKING write: the deferred ones in the log", std::format("{} lines", deferred_lines));
}

static void TestBack() {
  // One buffer at one offset: a K draw, a range never asked for (P), a K draw, another K draw.
  const std::vector<Spec> all = Draws();
  std::vector<Spec> specs = {all[0], {.buffer = 0, .offset = all[0].offset, .first_index = all[0].first_index, .count = INDICES / 4, .instances = 2, .again = true}, all[1], all[3]};
  specs[2].again = true;
  specs[3].again = true;
  bool settled = true;
  bool forms_right = true;
  std::string forms;
  bool grew = false;
  const Difference difference = Twice(
      [&](Rig* rig, std::vector<Shot>* shots) {
        const bool by_card = ByTheCard(*rig);
        if (!by_card) settled = rig->Settle(all);
        for (UINT frame = 0; frame < 6; ++frame) {
          specs[1].first_index = all[0].first_index + (3 * (frame + 1));  // new in each frame
          rig->Frame(specs, &shots->emplace_back(), [&](size_t at) {
            if (at == 2) {  // a ray capture behind a soldier: the game's binding is there, the next soldier's draw finds it
              om::RestoreInputLayout(context.Get());
              if (!by_card) rig->NotePutBack();
            }
            if (at != 3) return;
            om::internal::RestoreBindings(context.Get());
            if (!by_card) rig->NotePutBack();
            rig->behind_put_back = true;
            // The game's own draw, nothing bound but its rows.
            constexpr UINT STRIDE = ROW_BYTES;
            constexpr UINT OFFSET = 20 * ROW_BYTES;
            context->IASetVertexBuffers(1, 1, rig->rows.GetAddressOf(), &STRIDE, &OFFSET);
            context->DrawIndexedInstanced(INDICES, 2, all[1].first_index, 0, 0);
          });
          if (!by_card) {
            forms = Forms(rig->forms);
            forms_right = forms_right && forms == "KPKK";
          }
        }
        // A range far out: the pool is made anew while the old one is bound.
        Indices far_out = {.values = std::vector<uint32_t>(1200000), .format = DXGI_FORMAT_R32_UINT};
        const auto first = static_cast<UINT>(far_out.values.size());
        AddTriangles(TRIANGLES, 7, 3, &far_out.values);
        rig->AddIndices(std::move(far_out));
        std::vector<Spec> more = all;
        more.pop_back();
        more.insert(more.begin(), {.buffer = 2, .first_index = first});
        const uint64_t before = pi::internal::state.pool.capacity;
        if (!by_card) settled = rig->Settle(more) && settled;
        grew = pi::internal::state.pool.capacity > before;
        rig->Frame(more, &shots->emplace_back());
      },
      [&](const Rig& rig) {
        Check(settled && forms_right && rig.not_put_back == 0, "T-PROVOKING back: the game's index buffer", std::format("{}; {} times not there", forms, rig.not_put_back));
        Check(grew && rig.readers_wrong == 0, "T-PROVOKING back: the readers, also after the pool grew", std::format("grew {}, {} times not the game's", grew, rig.readers_wrong));
      });
  Check(difference.Right(), "T-PROVOKING back: the draws behind a K draw", difference.Text());
}

static void TestLong() {
  constexpr size_t RUNS = 3;
  constexpr size_t GROUPS = 8;
  constexpr size_t RANGES = 40;
  constexpr uint64_t PRESENTS = 2000;
  constexpr uint64_t PRESENTS_A_GROUP = 100;
  std::mt19937 random(2718);
  struct Group {
    ComPtr<ID3D11Buffer> buffer;
    std::vector<pi::Draw> draws;
  };
  std::array<Group, GROUPS + 1> groups;  // the last one: the pool is made anew for it
  for (Group& group : groups) {
    std::vector<uint16_t> values(&group == &groups.back() ? pi::internal::POOL_STEP : 0u);
    for (size_t range = 0; range < RANGES; ++range) {
      const UINT count = 3 * std::uniform_int_distribution<UINT>(20, 700)(random);
      std::uniform_int_distribution<uint32_t> vertex(0, std::uniform_int_distribution<uint32_t>(2, 900)(random));
      group.draws.push_back({.format = DXGI_FORMAT_R16_UINT, .first_index = static_cast<UINT>(values.size()), .index_count = count});
      for (UINT at = 0; at < count; ++at) values.push_back(static_cast<uint16_t>(vertex(random)));
    }
    group.buffer = MakeBuffer(static_cast<UINT>(values.size() * 2), D3D11_BIND_INDEX_BUFFER, values.data());
    for (auto& draw : group.draws) draw.buffer = group.buffer.Get();
  }
  const auto& state = pi::internal::state;
  bool wanted = true;
  double longest = 0.0;
  std::array<std::vector<double>, (PRESENTS / PRESENTS_A_GROUP) + 1> groups_own;  // each run's longest step in a group of presents
  std::vector<double> groups_longest;                                             // the same by the clock, all runs'
  size_t runs_grown = 0;
  size_t not_ready = 0;
  size_t refused = 0;
  uint64_t most_kept = 0;
  uint64_t most_kept_order = 0;
  uint64_t pool_end = 0;
  uint64_t table_end = 0;
  size_t runs = 0;
  // A planted fault that no later run can take back is caught: a place kept, or two of the three runs over the bar.
  const auto certain = [&] {
    return pool_end > 2 * most_kept || table_end > 2 * most_kept_order
           || std::ranges::any_of(groups_own, [](const std::vector<double>& group_own) { return std::ranges::count_if(group_own, [](double own) { return own > 1.0; }) == 2; });
  };
  while (runs < RUNS && (control_header.empty() || !certain())) {
    ++runs;
    Rig rig("");
    if (!rig.Settle(Draws())) {
      Check(false, "T-PROVOKING long", "no K before it: " + Forms(rig.forms));
      return;
    }
    const uint64_t first_capacity = state.pool.capacity;
    for (uint64_t present = 0; present < PRESENTS + PRESENTS_A_GROUP; ++present) {
      const bool far_out = present >= PRESENTS;
      const Group& group = (far_out ? groups.back() : groups[(present / PRESENTS_A_GROUP) % GROUPS]);
      size_t missing = 0;
      for (const auto& draw : group.draws) missing += (pi::Find(draw) ? 0u : 1u);
      if (present % PRESENTS_A_GROUP == PRESENTS_A_GROUP - 1) not_ready += missing;
      const Time time = Measure([] { pi::Step(device.Get(), context.Get(), false); });
      longest = std::max(longest, time.own);
      std::vector<double>& group_own = groups_own[present / PRESENTS_A_GROUP];
      if (present % PRESENTS_A_GROUP == 0) {
        group_own.push_back(0.0);
        groups_longest.push_back(0.0);
      }
      group_own.back() = std::max(group_own.back(), time.own);
      groups_longest.back() = std::max(groups_longest.back(), time.wall);
      context->Flush();
      Sleep(1);
      uint64_t kept = 0;
      uint64_t kept_order = 0;
      for (const auto& [key, range] : state.ranges) {
        refused += (range.state == pi::internal::Range::State::REFUSED ? 1u : 0u);
        kept += (range.index_place ? key.count : 0u);
        if (range.order_place) kept_order += state.table.taken.at(*range.order_place) - *range.order_place;
      }
      if (far_out) continue;  // a place in the pool is never before the game's own
      most_kept = std::max(most_kept, kept);
      most_kept_order = std::max(most_kept_order, kept_order);
      for (const auto& [first, end] : state.pool.taken) pool_end = std::max(pool_end, end);
      for (const auto& [first, end] : state.table.taken) table_end = std::max(table_end, end);
    }
    wanted = wanted && pi::Wanted();
    runs_grown += (state.pool.capacity > first_capacity ? 1u : 0u);
  }
  Check(wanted && not_ready == 0 && refused == 0 && pool_end <= 2 * most_kept && table_end <= 2 * most_kept_order, "T-PROVOKING long",
        std::format("{} not ready at a group's end, {} refused; pool to {} for {} kept at once, table to {} for {}", not_ready, refused, pool_end, most_kept, table_end, most_kept_order));
  // The clock's too, for a wait is no time of the thread's own: the middle one of the groups, as other programs run beside this one.
  const double middle = tw_test::Times(groups_longest).median;
  double own = 0.0;
  for (const std::vector<double>& group_own : groups_own) own = std::max(own, tw_test::Times(group_own).median);
  Check(own <= 1.0 && middle <= 1.0 && runs_grown == runs, "T-PROVOKING late: 40 new meshes at once",
        std::format("{:.3f} ms of its own the longest step ({:.3f} in one run of the {}), {:.3f} where the pool is made anew (in {} runs); by the clock {:.3f} in the middle group, {:.3f} in the worst",
                    own, longest, runs, tw_test::Times(groups_own.back()).median, runs_grown, middle, std::ranges::max(groups_longest)));
}

static void TestUnknown() {
  const std::vector<Spec> specs = {Draws()[0]};
  constexpr std::array<const char*, 3> MISSING = {"the soldiers' shader never made", "an object that can not be made", "the check's own indices refused"};
  for (size_t missing = 0; missing < MISSING.size(); ++missing) {
    refusal_lines = 0;
    Rig rig("");
    if (missing == 0) {
      pi::sources.soldier_code = [](uint32_t) { return std::vector<uint8_t>(); };
    } else if (missing == 1) {
      pi::sources.check_pixel_shader = {};
    } else {
      pi::sources.make = [](unsigned int* made, unsigned int* order, const unsigned int* indices, size_t index_count, size_t vertex_count) {
        const size_t length = meshopt_generateProvokingIndexBuffer(made, order, indices, index_count, vertex_count);
        std::swap(made[1], made[2]);  // a mirrored triangle
        return length;
      };
    }
    rig.Frame(specs);
    Require(pi::Wanted(), "K wanted on a listed card");
    for (uint64_t frame = 0; frame < pi::internal::KEPT_PRESENTS + 20 && pi::Wanted(); ++frame) rig.Frame(specs);
    // The rig's frames take no time, the check's job on the thread pool does: on a full PC it is not done behind them.
    for (int wait = 0; wait < 10000 && pi::Wanted(); ++wait) {
      Sleep(1);
      rig.Frame(specs);
    }
    for (int frame = 0; frame < 5; ++frame) rig.Frame(specs);
    Check(!pi::Wanted() && refusal_lines == 1 && Forms(rig.forms) == "P" && rig.early == 0,
          std::string("T-PROVOKING unknown: ") + MISSING[missing],
          std::format("{} after {} frames, {} lines", Forms(rig.forms), rig.frames, refusal_lines));
  }
}

// provoking_index.hpp by itself, as object_motion.hpp steps it, on `of` until its check is in `phase`; false: it never came there.
static bool Reach(ID3D11Device* of, ID3D11DeviceContext* native, pi::internal::Phase phase) {
  static const auto check_pixel_code = CompileFile("soldier_check.ps_4_0");
  pi::sources = {.make = meshopt_generateProvokingIndexBuffer, .soldier_code = [](uint32_t) { return host->game_code; }, .check_pixel_shader = check_pixel_code};
  pi::Begin(of, {.vendor = 0x1002, .device = 0x731F});
  for (int present = 0; present < 2000 && pi::Wanted() && pi::internal::state.check.phase != phase; ++present) {
    pi::Step(of, native, true);
    native->Flush();
    Sleep(1);
  }
  return pi::Wanted() && pi::internal::state.check.phase == phase;
}

static HRESULT(STDMETHODCALLTYPE* query_interface)(IUnknown*, REFIID, void**) = nullptr;
static HRESULT STDMETHODCALLTYPE QueryWithoutContext1(IUnknown* self, REFIID iid, void** object) {
  if (iid != __uuidof(ID3D11DeviceContext1)) return query_interface(self, iid, object);
  *object = nullptr;
  return E_NOINTERFACE;
}

static HRESULT STDMETHODCALLTYPE MapOfALostDevice(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*) { return DXGI_ERROR_DEVICE_REMOVED; }

static void TestLost() {
  using pi::internal::Phase;
  const auto own_sources = pi::sources;
  constexpr std::array<const char*, 7> PHASES = {"the check's shader", "its objects made", "its ranges", "its target cleared", "its picture", "waiting for it", "behind it"};
  for (size_t at = 0; at < PHASES.size(); ++at) {
    const auto phase = static_cast<Phase>(at);
    refusal_lines = 0;
    {
      ComPtr<ID3D12Device5> under;
      ComPtr<ID3D12CommandQueue> queue;
      ComPtr<ID3D11Device> lost;
      ComPtr<ID3D11DeviceContext> lost_context;
      constexpr D3D12_COMMAND_QUEUE_DESC QUEUE = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
      // A process has one D3D12 device a card, and none new before every reference to a removed one is gone [Microsoft: D3D12CreateDevice, Remarks].
      // Behind the last Release here D3D11On12 or the driver may still hold the last round's for a moment; what the module holds, it holds for ever.
      const auto adapter = tw_test::Adapter();
      const auto asked = std::chrono::steady_clock::now();
      const auto waited = [asked] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - asked).count(); };
      HRESULT made = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(under.GetAddressOf()));
      const bool held = made == DXGI_ERROR_DEVICE_REMOVED;
      while (made == DXGI_ERROR_DEVICE_REMOVED && waited() < 10.0) {
        Sleep(10);
        made = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(under.GetAddressOf()));
      }
      if (held) {
        Check(SUCCEEDED(made), "T-PROVOKING unknown: the device lost before goes", std::format("0x{:08X} after {:.2f} s", static_cast<uint32_t>(made), waited()));
        if (FAILED(made)) break;
      }
      Require(SUCCEEDED(made), std::format("no D3D12 device (0x{:08X})", static_cast<uint32_t>(made)).c_str());
      Require(SUCCEEDED(under->CreateCommandQueue(&QUEUE, IID_PPV_ARGS(queue.GetAddressOf()))), "a queue");
      std::array<IUnknown*, 1> queues = {queue.Get()};
      Require(SUCCEEDED(D3D11On12CreateDevice(under.Get(), 0, nullptr, 0, queues.data(), 1, 0, lost.GetAddressOf(), lost_context.GetAddressOf(), nullptr)), "D3D11 over it");
      const std::vector<uint16_t> values(1024, 1);
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 2), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_INDEX_BUFFER};
      const D3D11_SUBRESOURCE_DATA start = {.pSysMem = values.data()};
      ComPtr<ID3D11Buffer> indices;
      Require(SUCCEEDED(lost->CreateBuffer(&desc, &start, indices.GetAddressOf())), "indices");
      const bool there = Reach(lost.Get(), lost_context.Get(), phase);
      under->RemoveDevice();
      const bool gone = FAILED(under->GetDeviceRemovedReason());
      for (UINT present = 0; present < 200 && pi::Wanted(); ++present) {
        // New ranges, as a battle asks for them; none while the picture is on its way: drawn before the loss, it may still be right.
        if (pi::internal::state.check.phase != Phase::WAITING) pi::Find({.buffer = indices.Get(), .format = DXGI_FORMAT_R16_UINT, .first_index = 3 * present, .index_count = 3});
        pi::Step(lost.Get(), lost_context.Get(), true);
        // As a present would. Not behind the refusal: on a removed device D3D11On12 frees what is released at once, also what its open command list
        // still names, and a Flush then reads it (seen with none of our code).
        if (pi::Wanted()) {
          lost_context->Flush();
        }
        Sleep(1);
      }
      // The picture drawn before the loss may be right, and D3D11On12 then hands out small buffers on a removed device: no call fails, nothing to tell. What
      // D3D11 says there is the Map rows' below.
      const bool nothing_failed = phase == Phase::WAITING && pi::Wanted() && refusal_lines == 0;
      const bool refused = !pi::Wanted() && refusal_lines == 1 && !pi::Find({.buffer = indices.Get(), .format = DXGI_FORMAT_R16_UINT, .index_count = 3});
      Check(there && gone && (refused || nothing_failed), std::string("T-PROVOKING unknown: the device lost at ") + PHASES[at],
            std::format("reached {}, removed {}, still wanted {}, {} lines", there, gone, pi::Wanted(), refusal_lines));
      pi::End();
      lost_context->ClearState();
    }
  }
  refusal_lines = 0;
  const bool there = Reach(device.Get(), context.Get(), Phase::DRAWING);
  void** const table = *reinterpret_cast<void***>(context.Get());
  const auto set = [table](size_t slot, void* function) {
    DWORD protection = 0;
    Require(VirtualProtect(&table[slot], sizeof(void*), PAGE_READWRITE, &protection) != 0, "the context's table");
    table[slot] = function;
    VirtualProtect(&table[slot], sizeof(void*), protection, &protection);
  };
  query_interface = reinterpret_cast<decltype(query_interface)>(table[0]);
  set(0, reinterpret_cast<void*>(&QueryWithoutContext1));
  pi::Step(device.Get(), context.Get(), true);
  set(0, reinterpret_cast<void*>(query_interface));
  Check(there && !pi::Wanted() && refusal_lines == 1, "T-PROVOKING unknown: no ID3D11DeviceContext1", std::format("reached {}, still wanted {}, {} lines", there, pi::Wanted(), refusal_lines));
  pi::End();
  // D3D11On12 hands out on a removed device what it had copied before; ID3D11DeviceContext::Map says DXGI_ERROR_DEVICE_REMOVED on a card that is gone.
  constexpr size_t MAP = 14;
  void* const own_map = table[MAP];
  for (const Phase phase : {Phase::RANGES, Phase::WAITING}) {
    refusal_lines = 0;
    const bool reached = Reach(device.Get(), context.Get(), phase);
    set(MAP, reinterpret_cast<void*>(&MapOfALostDevice));
    for (UINT present = 0; present < 20 && pi::Wanted(); ++present) pi::Step(device.Get(), context.Get(), true);
    set(MAP, own_map);
    Check(reached && !pi::Wanted() && refusal_lines == 1, std::string("T-PROVOKING unknown: Map says the device is lost at ") + PHASES[static_cast<size_t>(phase)],
          std::format("reached {}, still wanted {}, {} lines", reached, pi::Wanted(), refusal_lines));
    pi::End();
  }
  pi::Listen(false);
  pi::sources = own_sources;
}

static void TestKin() {
  std::array<char, MAX_PATH> path = {};
  GetEnvironmentVariableA("RENODX_TW_SOLDIER_MESHES", path.data(), static_cast<DWORD>(path.size()));
  std::ifstream file(path.data(), std::ios::binary);
  const std::vector<uint8_t> scene((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  // A header of 100 bytes, its second word the meshes; a mesh: its vertices' and indices' counts, vertices of 28 bytes, indices of 16 bits.
  constexpr size_t HEADER = 100;
  if (scene.size() < HEADER) {
    Check(false, "T-PROVOKING kin", "no soldier meshes (RENODX_TW_SOLDIER_MESHES)");
    return;
  }
  const auto word = [&scene](size_t at) {
    uint32_t value = 0;
    Require(at + sizeof(value) <= scene.size(), "a whole scene of meshes");
    std::memcpy(&value, &scene[at], sizeof(value));
    return value;
  };
  auto& state = pi::internal::state;
  const auto own_sources = pi::sources;
  pi::sources.make = meshopt_generateProvokingIndexBuffer;
  std::vector<pi::internal::Batch::Part> parts;
  size_t at = HEADER;
  for (uint32_t mesh = 0; mesh < word(4); ++mesh) {
    const size_t indices = at + 8 + (size_t{word(at)} * VERTEX_BYTES);
    const pi::internal::Key key = {.first = mesh, .count = word(at + 4), .format = DXGI_FORMAT_R16_UINT};
    at = indices + (size_t{key.count} * 2);
    Require(at <= scene.size(), "a whole mesh");
    state.ranges[key].version = mesh + 1;
    parts.push_back({.key = key, .version = mesh + 1, .at = indices});
  }
  pi::internal::MakeRanges(parts, scene);
  size_t refused = 0;
  size_t wrong = 0;
  size_t triangles = 0;
  size_t longest = 0;
  size_t too_long = 0;
  for (const auto& part : parts) {
    const auto& range = state.ranges.at(part.key);
    if (range.state != pi::internal::Range::State::MADE) {
      ++refused;
      continue;
    }
    std::vector<uint16_t> game(part.key.count);
    std::memcpy(game.data(), &scene[part.at], game.size() * 2);
    longest = std::max(longest, range.order.size());
    too_long += (range.order.size() <= size_t{std::ranges::max(game)} + 1 + (game.size() / 3) ? 0u : 1u);
    for (size_t first = 0; first < game.size(); first += 3) {
      ++triangles;
      bool right = false;
      for (size_t turn = 0; turn < 3; ++turn) {
        bool same = range.indices[first] == first / 3;
        for (size_t corner = 0; corner < 3; ++corner) same = same && range.order.at(range.indices[first + corner]) == game[first + ((corner + turn) % 3)];
        right = right || same;
      }
      wrong += (right ? 0u : 1u);
    }
  }
  Check(!parts.empty() && refused == 0 && wrong == 0 && too_long == 0, "T-PROVOKING kin", std::format("{} of the game's soldier meshes, {} triangles: {} refused, {} triangles wrong, the longest table {}, {} too long",
                                                                                                   parts.size(), triangles, refused, wrong, longest, too_long));
  state.ranges.clear();
  pi::internal::wrong_indices = false;
  pi::sources = own_sources;
}

static void TestSame() {
  std::array<char, MAX_PATH> path = {};
  if (GetEnvironmentVariableA("RENODX_TW_CALLS_FILE", path.data(), static_cast<DWORD>(path.size())) == 0) return;
  Host soldier = MakeHost(SOLDIER, true, true);
  host = &soldier;
  ComPtr<ID3D11DeviceContext1> context1;
  Require(SUCCEEDED(context.As(&context1)), "ID3D11DeviceContext1");
  std::ofstream out(path.data(), std::ios::binary);
  struct Arm {
    const char* name;
    const char* number;
    Card card;
    Form form;
  };
  constexpr std::array<Arm, 4> ARMS = {{{"NVIDIA, no key", "", {}, Form::NVIDIA}, {"an unlisted card, no key", "", UNLISTED, Form::CARD}, {"NVIDIA, primitive", "primitive", {}, Form::CARD}, {"NVIDIA, vertex", "vertex", {}, Form::VERTEX}}};
  const std::vector<Spec> specs = Draws();
  constexpr size_t SETTLED = 700;  // frames: the same number in both exes, behind every thread's work
  size_t draws = 0;
  for (const Arm& arm : ARMS) {
    Rig rig(arm.number, arm.card);
    rig.Settle(specs, arm.form);
    while (rig.frames < SETTLED) {
      rig.Frame(specs);
      Sleep(1);
    }
    rig.depths = true;
    for (int frame = 0; frame < 3; ++frame) {
      Shot shot;
      std::string bindings;
      slot_calls = {};
      CountContextCalls(context1.Get(), true);
      rig.Frame(specs, &shot, [&](size_t) {
        const auto counted = slot_calls;
        std::map<uint64_t, size_t> objects;  // by their first place: addresses are another process' own
        for (const uint64_t value : Bindings()) bindings += (value > UINT32_MAX ? std::format(" #{}", objects.emplace(value, objects.size()).first->second) : std::format(" {}", value));
        bindings += '\n';
        slot_calls = counted;
        ++draws;
      });
      CountContextCalls(context1.Get(), false);
      out << arm.name << ' ' << Forms(rig.forms) << "\ncalls";
      for (const size_t calls : slot_calls) out << ' ' << calls;
      out << '\n' << bindings;
      for (const auto* part : {&shot.numbers, &shot.marks, &shot.colour, &shot.depth, &shot.records}) {
        out << part->size() << ' ' << std::hash<std::string_view>{}({reinterpret_cast<const char*>(part->data()), part->size()}) << '\n';
      }
    }
  }
  Check(out.good() && draws == ARMS.size() * 3 * specs.size(), "T-PROVOKING same: written", std::format("{} draws", draws));
  host = nullptr;
}

static void TestLayer() {
  ComPtr<ID3D11InfoQueue> queue;
  if (FAILED(device.As(&queue))) return;  // no layer asked for
  size_t bad = 0;
  size_t unbound = 0;
  for (UINT64 at = 0; at < queue->GetNumStoredMessages(); ++at) {
    SIZE_T bytes = 0;
    queue->GetMessage(at, nullptr, &bytes);
    std::vector<uint8_t> room(bytes);
    auto* const message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
    if (FAILED(queue->GetMessage(at, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
    // "This is OK, as writes of an unbound Render Target View are discarded": soldier_check.ps_4_0.hlsl's own target and its mark have none, on purpose.
    if (message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET) {
      ++unbound;
      continue;
    }
    if (bad++ < 12) std::printf("layer: %s\n", message->pDescription);
  }
  Check(bad == 0, "T-PROVOKING layer", std::format("{} errors and warnings of {} messages kept, {} more of a target that is not bound", bad, queue->GetNumStoredMessages(), unbound));
}

static void Test() {
  Host soldier = MakeHost(SOLDIER, true, true);
  host = &soldier;
  const int failures_before = failures;
  // A control runs the row its name says.
  const std::vector<std::pair<std::string, void (*)()>> rows = {{"list", TestList}, {"cards", TestCards}, {"device", TestDevice}, {"again", TestAgain}, {"draws", TestDraws}, {"picture", TestPicture},
                                                               {"write", TestWrite}, {"back", TestBack}, {"long", TestLong}, {"unknown", TestUnknown}, {"unknown", TestLost}, {"kin", TestKin}, {"layer", TestLayer}};
  for (const auto& [name, test] : rows) {
    if (control_header.empty() || control_header.starts_with("provoking_" + name)) test();
  }
  if (!control_header.empty()) {
    bool caught = failures != failures_before;
    // These are for the picture check itself: it must refuse with one line, and the soldiers stay right.
    if (control_header.starts_with("provoking_draws_refused")) caught = caught && refused_with_one_line && draws_right;
    failures = failures_before;
    Check(caught, "CONTROL T-PROVOKING " + control_header + " must fail" + (control_header.starts_with("provoking_draws_refused") ? ", refused by the picture check with every pixel right" : ""));
  }
  host = nullptr;
}

}  // namespace provoking
