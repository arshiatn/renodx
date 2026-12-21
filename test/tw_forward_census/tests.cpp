// Forward Census (forward_census.hpp; G1 I0 and G-ALL I0a, d_gall_forward_rt_1218.md section 8): a planted frame's exact
// log. The game's draws, states and targets on WARP, ReShade's queue mocked, the add-on's steps set where its modules set
// them; the file the button writes is held to golden.txt, every byte.
// Must fail: each planted field changed alone (MUTANTS) gives another file.
// Off: a draw outside the census frame returns before it touches its command list (a null one).
// tests.exe <golden.txt> [write]
#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>

#include "../tw_device.hpp"
#include "src/games/twattila/forward_census.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace census = twattila::forward_census;
namespace rt = twattila::rt_scene::internal;
namespace aa = twattila::anti_aliasing::internal;
namespace bridge = twattila::dlaa_bridge;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Forward census test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

struct Queue : reshade::api::command_queue {
  mock::Device* owner = nullptr;
  ComPtr<ID3D11DeviceContext> native;
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(native.Get()); }
  reshade::api::device* get_device() override { return owner; }
  void get_private_data(const uint8_t[16], uint64_t*) const override {}
  void set_private_data(const uint8_t[16], const uint64_t) override {}
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return nullptr; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};

constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 36;
// Rows of the census: a reader (rigid, HDR), an alpha blend, an alpha overlay, a lit particle; the battle fog.
constexpr uint32_t READER = 0x001EE3E0;
constexpr uint32_t ALPHA_BLEND = 0x044359C8;
constexpr uint32_t ALPHA_OVERLAY = 0x0C1441BA;
constexpr uint32_t PARTICLE = 0xACE33D5D;
constexpr uint32_t FOG = 0xA6A0F887;
constexpr uint32_t NO_ROW = 0x00000001;
constexpr std::array<twattila::rt_scene::SceneShader, 1> SCENE = {{{.hash = 0x12345678}}};  // the scene's vertex shaders

// The planted fields, one changed a run.
enum class Mutant : uint8_t { NONE, BLEND, BLEND_TARGET, DUAL_SOURCE, ALPHA_TO_COVERAGE, DEPTH_WRITE, DEPTH_FUNC, DEPTH_BIAS, TARGET_COUNT, TARGET_FORMAT,
                              TRACE_PLACE, FOG_PLACE, DI_PLACE, GUIDES_PLACE, UPSCALER_PLACE, TONE_MAPPER_PLACE, FOG_REQUEST, PATH_FLAGS, IN_DRAW_MOTION, ONE_WAY,
                              COUNT };
constexpr std::array<std::string_view, static_cast<size_t>(Mutant::COUNT)> MUTANTS = {
    "none", "blend factor", "one target's blend", "dual-source factor", "alpha to coverage", "depth write", "depth function", "depth bias",
    "target count", "target format", "the trace's place", "the fog's place", "the DI's place", "the guides' place", "the upscaler's place", "the tone mapper's place",
    "the fog in the trace's flags", "the paths' flags", "in-draw motion", "a shader drawn both ways"};

struct Test {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  mock::Device game_device;
  Queue queue;
  ComPtr<ID3D11VertexShader> vertex_shader;
  std::array<ComPtr<ID3D11RenderTargetView>, 3> targets;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> motion;
  ComPtr<ID3D11DepthStencilView> depth;
  std::unique_ptr<bridge::Shared> shared = std::make_unique<bridge::Shared>();

  bool Make() {
    if (FAILED(D3D11CreateDevice(tw_test::Adapter(true).Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
                                 &context))) {
      return false;
    }
    game_device.native = device;
    queue.owner = &game_device;
    queue.native = context;
    const auto target = [&](DXGI_FORMAT format, ID3D11RenderTargetView** view) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {1, 0},
                                         .BindFlags = D3D11_BIND_RENDER_TARGET};
      ComPtr<ID3D11Texture2D> texture;
      return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, view));
    };
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                             .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    ComPtr<ID3D11Texture2D> depth_texture;
    // The whole viewport at depth 0.5.
    constexpr std::string_view SOURCE = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0.5, 1); }";
    ComPtr<ID3DBlob> code;
    return target(DXGI_FORMAT_R16G16B16A16_FLOAT, &targets[0]) && target(DXGI_FORMAT_R8G8B8A8_UNORM, &targets[1]) && target(DXGI_FORMAT_R32_FLOAT, &targets[2])
           && target(DXGI_FORMAT_R32G32_FLOAT, &motion[0]) && target(DXGI_FORMAT_R32_FLOAT, &motion[1])
           && SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, &depth_texture))
           && SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), nullptr, &depth))
           && SUCCEEDED(D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr))
           && SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_shader));
  }

  // A present with the device's work done: the occlusion queries' answers are the same in every run.
  void Present() {
    const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT};
    ComPtr<ID3D11Query> done;
    if (SUCCEEDED(device->CreateQuery(&desc, &done))) {
      context->End(done.Get());
      while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) Sleep(1);
    }
    census::internal::OnPresent(&queue, nullptr, nullptr, nullptr, 0, nullptr);
  }

  // The planted frame; the file it writes ("" without one).
  std::string Frame(Mutant mutant) {
    const auto planted = [mutant](Mutant field) { return mutant == field; };
    const auto path = std::filesystem::path(Exe()).parent_path() / "tw_forward_census.txt";
    std::error_code error;
    std::filesystem::remove(path, error);
    uint64_t frame = 0;
    {
      const std::unique_lock lock(rt::runtime.mutex);
      frame = ++rt::runtime.frame;
    }
    {
      const std::unique_lock lock(aa::runtime.mutex);
      aa::runtime.frame = frame + 100;  // its own count
    }
    twattila::frame_history::tonemapped.store(false);
    *shared = {};
    shared->rt_request = 4;  // the last frame's DI: none of this frame's before its trace
    context->ClearState();
    context->ClearDepthStencilView(depth.Get(), D3D11_CLEAR_DEPTH, 0.75f, 0);

    std::unique_ptr<renodx::utils::settings::Setting> button(census::Button("test"));
    button->on_change();
    Present();  // the census frame starts
    const D3D11_VIEWPORT main_view = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &main_view);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);

    const auto bind = [&](UINT count, bool with_motion = false) {
      std::array<ID3D11RenderTargetView*, 8> views = {};
      for (UINT slot = 0; slot < count; ++slot) views[slot] = targets[slot].Get();
      if (with_motion) {
        views[6] = motion[0].Get();
        views[7] = motion[1].Get();
      }
      context->OMSetRenderTargets(with_motion ? 8 : count, views.data(), depth.Get());
    };
    const auto blend = [&](const D3D11_BLEND_DESC& desc) {
      ComPtr<ID3D11BlendState> made;
      device->CreateBlendState(&desc, &made);
      context->OMSetBlendState(made.Get(), nullptr, UINT32_MAX);
    };
    const auto depth_state = [&](bool write, D3D11_COMPARISON_FUNC function) {
      const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
                                             .DepthFunc = function, .FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS},
                                             .BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS}};
      ComPtr<ID3D11DepthStencilState> made;
      device->CreateDepthStencilState(&desc, &made);
      context->OMSetDepthStencilState(made.Get(), 0);
    };
    const auto raster = [&](int bias, float slope) {
      const D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthBias = bias, .SlopeScaledDepthBias = slope,
                                          .DepthClipEnable = TRUE};
      ComPtr<ID3D11RasterizerState> made;
      device->CreateRasterizerState(&desc, &made);
      context->RSSetState(made.Get());
    };
    const auto draw = [&](uint32_t pixel_shader) { census::internal::KeepDraw(context.Get(), pixel_shader, SCENE[0].hash, "draw", 3, 1, 0, 0, 0, nullptr, 0); };
    const auto opaque = [&] {
      D3D11_BLEND_DESC desc = {};
      desc.RenderTarget[0] = {.SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                              .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
      return desc;
    };
    const auto alpha = [&](D3D11_BLEND source, D3D11_BLEND destination) {
      D3D11_BLEND_DESC desc = opaque();
      desc.RenderTarget[0].BlendEnable = TRUE;
      desc.RenderTarget[0].SrcBlend = source;
      desc.RenderTarget[0].DestBlend = destination;
      return desc;
    };
    const auto trace = [&] {
      shared->rt_flags = bridge::RT_SUN_SHADOWS | (planted(Mutant::FOG_REQUEST) ? 0u : bridge::RT_FOG_SHADOWS);
      shared->rt_request = 1;
      const std::unique_lock lock(rt::runtime.mutex);
      rt::runtime.traced_frame = rt::runtime.frame;
      rt::runtime.occlusion_frame = rt::runtime.frame;
    };
    const auto guides = [&] {
      const std::unique_lock lock(aa::runtime.mutex);
      aa::runtime.objects.guides_frame = aa::runtime.frame;
    };
    const auto upscaler = [&] {
      shared->ray_reconstruction = 1;
      const std::unique_lock lock(aa::runtime.mutex);
      aa::runtime.upscaled_frame = aa::runtime.frame;
    };

    // Draw 0: a scene shader's draw into the G-buffer, no forward row. The trace. Draws 1, 2: the reader, opaque, 2 targets.
    bind(2);
    blend(opaque());
    depth_state(true, D3D11_COMPARISON_LESS_EQUAL);
    raster(0, 0.f);
    draw(NO_ROW);
    if (!planted(Mutant::TRACE_PLACE)) trace();
    if (planted(Mutant::TARGET_COUNT)) bind(1);
    if (planted(Mutant::TARGET_FORMAT)) std::swap(targets[1], targets[2]);
    if (planted(Mutant::TARGET_FORMAT)) bind(2);
    if (planted(Mutant::DEPTH_FUNC)) depth_state(true, D3D11_COMPARISON_LESS);
    draw(READER);
    if (planted(Mutant::TRACE_PLACE)) trace();
    draw(READER);
    if (planted(Mutant::TARGET_FORMAT)) std::swap(targets[1], targets[2]);
    // Draw 3: the reader again with the in-draw motion's targets kept from it (its next draw finds them).
    twattila::object_motion::internal::drawn_target_views[0].store(reinterpret_cast<uint64_t>(motion[0].Get()));
    twattila::object_motion::internal::drawn_target_views[1].store(reinterpret_cast<uint64_t>(motion[1].Get()));
    bind(2, true);
    depth_state(true, D3D11_COMPARISON_LESS_EQUAL);
    draw(READER);
    twattila::object_motion::internal::targets_kept.store(!planted(Mutant::IN_DRAW_MOTION));
    // The paths, then the game's fog (draw 4).
    shared->rt_path_flags = planted(Mutant::PATH_FLAGS) ? bridge::RT_PATH_TRACING : (bridge::RT_PATH_TRACING | bridge::RT_PATH_AMBIENT);
    {
      const std::unique_lock lock(rt::runtime.mutex);
      rt::runtime.bounced_frame = rt::runtime.frame;
    }
    draw(planted(Mutant::FOG_PLACE) ? NO_ROW : FOG);
    twattila::object_motion::internal::targets_kept.store(false);
    // Draw 5: an alpha blend, no depth write, a depth bias; draw 6: the reader fading (blending on target 0 alone).
    bind(1);
    D3D11_BLEND_DESC coat = alpha(D3D11_BLEND_SRC_ALPHA, planted(Mutant::BLEND) ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA);
    coat.AlphaToCoverageEnable = planted(Mutant::ALPHA_TO_COVERAGE);
    blend(coat);
    depth_state(planted(Mutant::DEPTH_WRITE), D3D11_COMPARISON_LESS_EQUAL);
    raster(planted(Mutant::DEPTH_BIAS) ? -5 : -4, -1.5f);
    draw(ALPHA_BLEND);
    if (!planted(Mutant::DI_PLACE)) shared->rt_request = 4;
    bind(2);
    D3D11_BLEND_DESC fade = planted(Mutant::ONE_WAY) ? opaque() : alpha(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA);
    fade.IndependentBlendEnable = TRUE;
    fade.RenderTarget[1] = planted(Mutant::BLEND_TARGET) ? fade.RenderTarget[0] : opaque().RenderTarget[0];
    blend(fade);
    depth_state(true, D3D11_COMPARISON_LESS_EQUAL);
    raster(0, 0.f);
    draw(READER);
    if (planted(Mutant::DI_PLACE)) shared->rt_request = 4;
    // The guides; draw 7: an overlay with dual-source factors, on the depth (at 0.75).
    if (!planted(Mutant::GUIDES_PLACE)) guides();
    bind(1);
    blend(alpha(D3D11_BLEND_ONE, planted(Mutant::DUAL_SOURCE) ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC1_ALPHA));
    depth_state(false, D3D11_COMPARISON_EQUAL);
    D3D11_VIEWPORT viewport = main_view;
    viewport.MinDepth = 0.75f;
    viewport.MaxDepth = 0.75f;
    context->RSSetViewports(1, &viewport);
    draw(ALPHA_OVERLAY);
    if (planted(Mutant::GUIDES_PLACE)) guides();
    // The upscaler and the tone mapper; draw 8: a lit particle at half the size, after them and behind the depth.
    if (!planted(Mutant::UPSCALER_PLACE)) upscaler();
    if (!planted(Mutant::TONE_MAPPER_PLACE)) twattila::frame_history::tonemapped.store(true);
    viewport = {.Width = static_cast<float>(WIDTH / 2), .Height = static_cast<float>(HEIGHT / 2), .MinDepth = 1.f, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    blend(alpha(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA));
    depth_state(false, D3D11_COMPARISON_LESS_EQUAL);
    draw(PARTICLE);
    if (planted(Mutant::UPSCALER_PLACE)) upscaler();
    if (planted(Mutant::TONE_MAPPER_PLACE)) twattila::frame_history::tonemapped.store(true);
    draw(planted(Mutant::FOG_PLACE) ? FOG : NO_ROW);  // draw 9
    for (uint32_t present = 0; present < 200 && census::internal::state.phase != census::internal::Phase::IDLE; ++present) Present();
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  }

  static std::wstring Exe() {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    return exe;
  }
};

int main(int argc, char** argv) {
  CHECK(argc >= 2);
  // Off: no census frame, so a draw returns before it reads its command list (a null one would crash).
  CHECK(!census::internal::OnDraw(nullptr, 3, 1, 0, 0) && !census::internal::OnDrawIndexed(nullptr, 3, 1, 0, 0, 0)
        && !census::internal::OnIndirect(nullptr, reshade::api::indirect_command::draw, {0}, 0, 1, 0) && census::internal::state.draws == 0);
  std::printf("off: a draw outside the census frame reads nothing\n");

  // The tables: sorted, no row twice, none in FORWARD_ROWS too; G-ALL's 555 and the 8 lit particles.
  size_t others = 0;
  for (const auto& other : census::internal::OTHER_FORWARD) {
    CHECK(std::ranges::adjacent_find(other.hashes, std::ranges::greater_equal()) == other.hashes.end());
    for (const uint32_t hash : other.hashes) CHECK(!std::ranges::binary_search(census::FORWARD_ROWS, hash, {}, &census::ForwardRow::hash));
    others += other.hashes.size();
  }
  CHECK(others == 563);
  std::printf("tables: %zu rows beside FORWARD_ROWS' %zu\n", others, census::FORWARD_ROWS.size());

  Test test;
  CHECK(test.Make());
  bridge::bridge.shared = test.shared.get();
  rt::scene_shaders = SCENE;
  twattila::frame_history::render_width.store(WIDTH);
  twattila::frame_history::render_height.store(HEIGHT);
  const std::string text = test.Frame(Mutant::NONE);
  CHECK(!text.empty());
  if (argc > 2 && std::string_view(argv[2]) == "write") {
    std::ofstream(argv[1], std::ios::binary | std::ios::trunc) << text;
    std::printf("golden.txt written (%zu bytes)\n", text.size());
  }
  std::ifstream file(argv[1], std::ios::binary);
  std::string golden((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  std::erase(golden, '\r');
  int failures = 0;
  if (text != golden) {
    const auto [mine, theirs] = std::ranges::mismatch(text, golden);
    const size_t at = static_cast<size_t>(mine - text.begin());
    const size_t from = at < 40 ? 0 : at - 40;
    std::printf("FAIL: the planted frame's log is not golden.txt from byte %zu\n  mine:   %s\n  golden: %s\n", at, text.substr(from, 120).c_str(),
                golden.substr(std::min(from, golden.size()), 120).c_str());
    ++failures;
  } else {
    std::printf("the planted frame's log is golden.txt, every byte (%zu)\n", text.size());
  }
  // The same frame again: the same file (nothing kept from the last one).
  if (test.Frame(Mutant::NONE) != text) {
    std::printf("FAIL: the frame planted again gives another log\n");
    ++failures;
  }
  for (size_t mutant = 1; mutant < MUTANTS.size(); ++mutant) {
    const std::string changed = test.Frame(static_cast<Mutant>(mutant));
    const bool caught = !changed.empty() && changed != text;
    const auto [now, before] = std::ranges::mismatch(changed, text);
    const size_t at = static_cast<size_t>(now - changed.begin());
    const size_t from = text.find_last_of("\t|\n", at == 0 ? 0 : at - 1) + 1;
    const auto cut = [from](const std::string& log) { return log.substr(std::min(from, log.size()), std::min(log.find_first_of("\t|\n", from) - from, size_t{140})); };
    std::printf("CONTROL %s changed: %s [%s] for [%s]\n", MUTANTS[mutant].data(), caught ? "another log" : "FAIL: the same log", cut(changed).c_str(),
                cut(text).c_str());
    failures += caught ? 0 : 1;
  }
  census::internal::OnDestroyDevice(nullptr);
  bridge::bridge.shared = nullptr;
  std::printf(failures == 0 ? "PASS\n" : "FAIL (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
