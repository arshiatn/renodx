// Fog Strength's hook of its layers' draws (src/games/twattila/fog_layers.hpp), as the add-on runs it: the add-on's own create callback, the draws once
// through command_action's RunCallbacks and once through its fast dispatch (tw_draw_dispatch's ReShade), a real D3D11 context under them.
// NVIDIA room: none (no light in it: which buffer stands at which draw).
// fog_hooks.exe <the rope DF98CBDF's .cso> <the lit particles ACE33D5D's .cso> (B7 draws at 4K; the particles' shader is the add-on's built one)
// The pixel stage's b7 is empty between draws. Two features take it, each in its own shaders' draws: this one (rivers, ropes, wakes, dust) and VFX
// Brightness' list of pictures (lit particles). Who binds it takes it off in the same draw's finalize callback.
//   H1. Strength 2: the strength stands at b7 for the hooks behind it, at the draw and in their post callbacks; nothing after the draw.
//   H2. A hook behind it leaves the draw out (no post callback runs then): nothing after it.
//   H3. Strength 1: nothing is ever bound.
//   H4. A foreign buffer at b7 at strength 1: one line in the log over all draws; the draw has our buffer with "the game's fog"; nothing after it.
//       H4b. The device's first draw on a deferred context, which starts empty: it doesn't stand for the immediate one, where the foreign buffer is.
//   H5. The slider moves: a buffer of its own for each value, none while it rests.
//   H6. Indexed draws as the others; a shader that is no layer keeps what stands at b7.
//   H7. The device goes: its buffer with it. Uninstalled: nothing is bound.
//   H8. A shader that the game let go of and Direct3D destroys inside the hook's own call, and the buffer that goes with the device: the lock is free
//       there (the destroy events take the pipelines' locks, under which a shader's making asks for it). The lock is only tried.
//   H9. An indirect draw as the others (RunCallbacks alone: the fast dispatch leaves it).
//   B7. Both features' real hooks, a lit particle's draw (VFX Brightness 2 / 3 / 5) and a rope's in the game's fog behind each other. 64 pictures, the
//       sparks' at 1 and at 40: with a battle's 1 alone the lists' second number is 0, and a rope that reads them keeps its fog by luck.
//       a. The particle, then the rope at strength 1: b7 is empty between them, the rope is the rope alone, bit for bit.
//       b. The same behind a particle that a later hook leaves out.
//       c. The rope at strength 2, then the particle: the lists stand at b7 for the particle and its post callbacks, each picture is its own alone.
//       "Alone": drawn by hand without any hook, the particle with every slider at 5.
//       CONTROL: with the lists left at b7 the rope at strength 1 is another picture; so are the rope at 2 and the particle at 2.
#define main DispatchMain
#include "test/tw_draw_dispatch/tests.cpp"
#undef main

#include <d3d11.h>
#include <d3d11shader.h>
#include <psapi.h>

#include <atomic>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <sstream>
#include <string_view>
#include <thread>
#include <tuple>

#include "src/games/twattila/effect_sheets.hpp"
#include "src/games/twattila/fog_layers.hpp"
#include "src/games/twattila/shared.h"
#include "test/tw_device.hpp"
#include "test/tw_tiles.hpp"
#include "test/tw_vanilla_exact/mutants.h"
namespace drawn {
#include "test/tw_fog_layers/scene.hpp"
}  // namespace drawn

namespace fog = twattila::fog_layers;
namespace sheets = twattila::effect_sheets;
using Microsoft::WRL::ComPtr;

static int failures = 0;
static void Bar(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "ok  " : "FAIL", what.c_str());
}

static ComPtr<ID3D11Device> native_device;
static ComPtr<ID3D11DeviceContext> native_context;

// B7's lists (vfx_slider.hlsli): the pictures 1 and 40 are the sparks', none is the haze's.
constexpr std::array<uint32_t, sheets::internal::LIST_BYTES / 4> LISTS = {1u << 1, 1u << (40 - 32)};

// What stands at the pixel stage's b7: its first two numbers, "lists" (B7's, all of them), or "empty".
static std::string AtSlot() {
  ComPtr<ID3D11Buffer> buffer;
  native_context->PSGetConstantBuffers(fog::SLOT, 1, &buffer);
  if (!buffer) return "empty";
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(native_device->CreateBuffer(&desc, nullptr, &staging))) return "unread";
  native_context->CopyResource(staging.Get(), buffer.Get());
  if (FAILED(native_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return "unread";
  const auto* values = static_cast<const float*>(mapped.pData);
  const bool lists = desc.ByteWidth == sizeof(LISTS) && std::memcmp(values, LISTS.data(), sizeof(LISTS)) == 0;
  const std::string said = (lists ? "lists" : std::format("{} {}", values[0], values[1]));
  native_context->Unmap(staging.Get(), 0);
  return said;
}

struct FogList : TestList {
  void draw(uint32_t, uint32_t, uint32_t, uint32_t) override { log_lines.push_back("draw " + AtSlot()); }
  void draw_indexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) override { log_lines.push_back("draw " + AtSlot()); }
  void draw_or_dispatch_indirect(reshade::api::indirect_command, reshade::api::resource, uint64_t, uint32_t, uint32_t) override { log_lines.push_back("draw " + AtSlot()); }
};

// Another feature's hook of the same shader, registered behind ours.
static bool leave_out = false;
constexpr auto LATER = []<typename Context>(Context&) -> action::CallbackResult<Context> {
  log_lines.push_back("later " + AtSlot());
  if (leave_out) return {.bypass = true};
  return {.post_callback = [](Context&, const void*) {
#ifdef PLANTED
    if (PLANTED(finalized_before_post)) {
      ID3D11Buffer* const none = nullptr;
      native_context->PSSetConstantBuffers(fog::SLOT, 1, &none);
    }
#endif
    log_lines.push_back("post " + AtSlot());
  }};
};

// A layer's draw both ways: what each step found at b7, then what is left of it.
static void Expect(FogList* list, Kind kind, const std::string& row, const std::string& wanted) {
  for (const bool fast_path : {false, true}) {
    const size_t taken = fast_taken;
    std::string said = RunCommand(list, kind, fast_path);
    said += " | after " + AtSlot();  // a statement of its own: behind the draw
    Bar(said == wanted, std::format("{}, {}: {}{}", row, fast_path ? "fast dispatch" : "RunCallbacks", said, said == wanted ? "" : ", wanted " + wanted));
    if (fast_path) Bar(fast_taken == taken + 1, row + ": the fast dispatch took it");
  }
}

// H8: what the destroyed thing's callback saw.
struct Gone {
  bool in_call = false;
  bool told_in_call = false;
  bool lock_free = false;
};
static Gone gone;
static void TellWhenGone(IUnknown* object) {
  ComPtr<ID3DDestructionNotifier> notifier;
  if (object == nullptr || FAILED(object->QueryInterface(IID_PPV_ARGS(&notifier)))) return;  // then ExpectFree is red
  UINT id = 0;
  notifier->RegisterDestructionCallback(
      [](void*) {
        gone.told_in_call = gone.in_call;
        gone.lock_free = fog::internal::runtime.mutex.try_lock();
        if (gone.lock_free) fog::internal::runtime.mutex.unlock();
      },
      nullptr, &id);
}
static void ExpectFree(const std::string& row) {
  Bar(gone.told_in_call, row + ": destroyed inside the call");  // else nothing was asked here
  Bar(gone.lock_free, row + ": the lock is free there");
}

// ---- B7.
// A lit particle pixel shader as the add-on names it (rt_core.hpp SmokePixelShader): its hash, the slot of its texture array.
struct LitShader {
  uint32_t hash = 0;
  UINT diffuse = 0;
};
constexpr std::array LIT_SHADERS = {LitShader{.hash = 0xACE33D5D, .diffuse = 4}};
constexpr uint32_t SPARK = 40;

struct DrawingList : FogList {
  void draw(uint32_t vertices, uint32_t instances, uint32_t first_vertex, uint32_t first_instance) override {
    FogList::draw(vertices, instances, first_vertex, first_instance);
    native_context->Draw(vertices, 0);
  }
};

struct Layer {
  std::string name;
  uint64_t pipeline = 0;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11VertexShader> vertex;
  drawn::Setup setup;
};

// 64 pictures of 64 x 64: noise in every level, the sparks' five alphas (effect_sheets.hlsli) in the level 16 texels wide of 1 and 40.
static ComPtr<ID3D11ShaderResourceView> MakePictures() {
  constexpr UINT SIZE = 64;
  constexpr UINT SLICES = 64;
  constexpr UINT LEVELS = 7;
  constexpr std::array<std::array<uint32_t, 3>, 5> SPARKS = {{{8, 8, 65}, {12, 6, 0}, {9, 8, 76}, {8, 9, 65}, {4, 5, 0}}};
  std::mt19937 noise(7);
  std::vector<std::vector<uint32_t>> texels(size_t{SLICES} * LEVELS);
  std::vector<D3D11_SUBRESOURCE_DATA> data(texels.size());
  for (size_t index = 0; index < texels.size(); ++index) {
    const UINT width = SIZE >> (index % LEVELS);
    texels[index].resize(size_t{width} * width);
    for (uint32_t& texel : texels[index]) texel = noise();
    data[index] = {.pSysMem = texels[index].data(), .SysMemPitch = width * 4};
  }
  for (const uint32_t slice : {1u, SPARK}) {
    for (const auto& [x, y, alpha] : SPARKS) {
      uint32_t& texel = texels[(size_t{slice} * LEVELS) + 2][(y * 16) + x];
      texel = (texel & 0x00FFFFFFu) | (alpha << 24u);
    }
  }
  constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = SIZE, .Height = SIZE, .MipLevels = LEVELS, .ArraySize = SLICES, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (SUCCEEDED(native_device->CreateTexture2D(&DESC, data.data(), &texture))) native_device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// `layer`'s state as the game sets it, over what the draw before it left; then `draw`; the answer is its picture's bits.
template <typename Draw>
static std::vector<uint32_t> Picture(const Layer& layer, const Draw& draw) {
  static ComPtr<ID3D11Texture2D> target;
  static ComPtr<ID3D11RenderTargetView> view;
  if (!target) {
    constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = drawn::WIDTH, .Height = drawn::HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                           .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    native_device->CreateTexture2D(&DESC, nullptr, &target);
    native_device->CreateRenderTargetView(target.Get(), nullptr, &view);
  }
  constexpr std::array<float, 4> CLEAR = {-7.f, -7.f, -7.f, -7.f};
  constexpr D3D11_VIEWPORT VIEWPORT = {.Width = static_cast<float>(drawn::WIDTH), .Height = static_cast<float>(drawn::HEIGHT), .MaxDepth = 1.f};
  native_context->ClearRenderTargetView(view.Get(), CLEAR.data());
  native_context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
  native_context->RSSetViewports(1, &VIEWPORT);
  native_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  native_context->VSSetShader(layer.vertex.Get(), nullptr, 0);
  native_context->PSSetShader(layer.pixel.Get(), nullptr, 0);
  drawn::Bind(layer.setup, drawn::Stage::PIXEL);
  draw();
  return drawn::ReadBack(target.Get());
}

static size_t PixelsApart(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
  size_t apart = 0;
  for (size_t at = 0; at < a.size(); at += 4) apart += (std::memcmp(&a[at], &b[at], 16) != 0) ? 1 : 0;
  return apart;
}

// `rope_code`, `particle_code`: the game's bytes. Behind it b7 is empty, as before it.
static void TestBoth(DrawingList* list, const Shader& rope_code, const Shader& particle_code, uint64_t rope_pipeline, uint64_t particle_pipeline) {
  drawn::device = native_device;
  drawn::context = native_context;
  const auto reflected = [](const Shader& shader) {
    drawn::Shader game = {.code = shader.code};
    D3DReflect(game.code.data(), game.code.size(), IID_PPV_ARGS(&game.reflection));
    return game;
  };
  const drawn::Shader rope_game = reflected(rope_code);
  const drawn::Shader particle_game = reflected(particle_code);
  const drawn::Scene scene = drawn::MakeScene(rope_game, rope_code.hash, drawn::IN_THE_MIDDLE);
  Layer rope = {.name = "the rope", .pipeline = rope_pipeline, .vertex = scene.vertex, .setup = drawn::SetupOf(scene, drawn::COLOURED, {})};
  const std::vector<uint8_t>& patched = fog::internal::runtime.patched.at(rope_code.hash).after;
  native_device->CreatePixelShader(patched.data(), patched.size(), nullptr, &rope.pixel);

  Layer particle = {.name = "the particle", .pipeline = particle_pipeline, .setup = drawn::MakeSetup(particle_game, particle_game, {}, "", "", false, false)};
  native_device->CreatePixelShader(__0xACE33D5D.data(), __0xACE33D5D.size(), nullptr, &particle.pixel);
  particle.vertex = drawn::VertexShaderFor(particle_game.reflection.Get(), false, "COLOR0=0.8,0.7,0.6,0.9");
  const ComPtr<ID3D11ShaderResourceView> pictures = MakePictures();
  for (auto& [slot, view] : particle.setup.views) {
    if (slot == LIT_SHADERS[0].diffuse || slot == LIT_SHADERS[0].diffuse + 1) view = pictures;  // the normal maps' array too
  }
  constexpr UINT EMITTERS = 512;
  for (auto& [slot, buffer] : particle.setup.constants) {
    if (slot == 5) {  // behaviour_mask: every emitter a spark, unlit
      std::vector<uint32_t> behaviours;
      for (UINT emitter = 0; emitter < EMITTERS; ++emitter) behaviours.insert(behaviours.end(), {0x00020000u, SPARK, 0u, 0u});
      buffer = drawn::ConstantBuffer(behaviours);
    } else if (slot == 6) {  // cb_vfx_emitter_constants_ps: seven lists of them
      buffer = drawn::ConstantBuffer(std::vector<uint32_t>(size_t{EMITTERS} * 7 * 4));
    }
  }
  // The add-on's settings (b13), 1 but the three sliders.
  const auto sliders = [&particle](float base, float weather, float snow) {
    std::vector<uint32_t> words(sizeof(ShaderInjectData) / 4, std::bit_cast<uint32_t>(1.f));
    words[offsetof(ShaderInjectData, vfxbasebrightness) / 4] = std::bit_cast<uint32_t>(base);
    words[offsetof(ShaderInjectData, vfxweather) / 4] = std::bit_cast<uint32_t>(weather);
    words[offsetof(ShaderInjectData, vfxsnow) / 4] = std::bit_cast<uint32_t>(snow);
    Layer layer = particle;
    layer.setup.constants.emplace_back(13, drawn::ConstantBuffer(words));
    return layer;
  };
  native_context->ClearState();
  const auto by_hand = [] { native_context->Draw(3, 0); };
  const std::vector<uint32_t> particle_alone = Picture(sliders(5.f, 5.f, 5.f), by_hand);
  const size_t particle_at_2 = PixelsApart(particle_alone, Picture(sliders(2.f, 2.f, 2.f), by_hand));
  particle = sliders(2.f, 3.f, 5.f);
  const std::vector<uint32_t> rope_at_1 = Picture(rope, by_hand);
  Layer strong_rope = rope;
  strong_rope.setup = drawn::SetupOf(scene, drawn::COLOURED, 2.f);
  const std::vector<uint32_t> rope_at_2 = Picture(strong_rope, by_hand);
  native_context->ClearState();
  constexpr size_t THIRD = size_t{drawn::WIDTH} * drawn::HEIGHT / 3;
  Bar(particle_at_2 > THIRD, std::format("B7 CONTROL the particle at 2 is another picture than at 5: {} pixels", particle_at_2));
  Bar(PixelsApart(rope_at_1, rope_at_2) > THIRD, std::format("B7 CONTROL the rope at strength 2 is another picture than at 1: {} pixels", PixelsApart(rope_at_1, rope_at_2)));

  // A draw through the hooks: what each step found at b7, and its picture against `alone` (null: it was left out).
  const auto expect = [list](const std::string& row, bool fast_path, const Layer& layer, const std::string& wanted, const std::vector<uint32_t>* alone) {
    const std::string way = std::format("{}, {}, {}", row, fast_path ? "fast dispatch" : "RunCallbacks", layer.name);
    const size_t taken = fast_taken;
    std::string said;
    Bind(list, pipeline_stage::pixel_shader, layer.pipeline);
    const std::vector<uint32_t> picture = Picture(layer, [&] { said = RunCommand(list, Kind::DRAW, fast_path); });
    said += " | after " + AtSlot();
    Bar(said == wanted, std::format("{}: {}{}", way, said, said == wanted ? "" : ", wanted " + wanted));
    Bar(fast_taken == taken + (fast_path ? 1 : 0), way + ": the way it went");
    if (alone != nullptr) {
      const size_t apart = PixelsApart(picture, *alone);
      Bar(apart == 0, std::format("{}'s picture: {} pixels unlike it alone", way, apart));
    }
    return picture;
  };
  const std::string the_games = "later empty | draw empty | post empty | SKIP | after empty";
  const std::string with_lists = "later lists | draw lists | post lists | SKIP | after empty";
  fog::Update(1.f);
  expect("B7 the device's first rope", false, rope, the_games, &rope_at_1);  // the slot is looked at here, once a device: free
  for (const bool fast_path : {false, true}) {
    fog::Update(1.f);
    expect("B7 a", fast_path, particle, with_lists, &particle_alone);
    expect("B7 a", fast_path, rope, the_games, &rope_at_1);
    native_context->ClearState();
    leave_out = true;
    expect("B7 b", fast_path, particle, "later lists | SKIP | after empty", nullptr);
    leave_out = false;
    expect("B7 b", fast_path, rope, the_games, &rope_at_1);
    native_context->ClearState();
    fog::Update(2.f);
    expect("B7 c", fast_path, rope, "later 2 1 | draw 2 1 | post 2 1 | SKIP | after empty", &rope_at_2);
    expect("B7 c", fast_path, particle, with_lists, &particle_alone);
    native_context->ClearState();
  }
  fog::Update(1.f);
  native_context->PSSetConstantBuffers(fog::SLOT, 1, sheets::internal::state.constants.GetAddressOf());
  const size_t foggy = PixelsApart(expect("B7 CONTROL the lists left at b7", false, rope, "later lists | draw lists | post lists | SKIP | after lists", nullptr), rope_at_1);
  Bar(foggy > THIRD, std::format("B7 CONTROL with the lists at b7 the rope is another picture: {} pixels", foggy));
  native_context->ClearState();
}

int main(int argc, char** argv) {
  CHECK(argc > 2);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &native_device, nullptr, &native_context)));
  std::ifstream file(argv[1], std::ios::binary);
  Shader rope = {.code = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()}, .type = pipeline_subobject_type::pixel_shader};
  rope.hash = renodx::utils::hash::ComputeCRC32(rope.code.data(), rope.code.size());
  CHECK(rope.hash == 0xDF98CBDF);
  std::ifstream particle_file(argv[2], std::ios::binary);
  Shader particle = {.code = {std::istreambuf_iterator<char>(particle_file), std::istreambuf_iterator<char>()}, .type = pipeline_subobject_type::pixel_shader};
  particle.hash = renodx::utils::hash::ComputeCRC32(particle.code.data(), particle.code.size());
  CHECK(particle.hash == LIT_SHADERS[0].hash);
  const Shader other = MakeShader("ps_5_0", 1);
  const Shader vertex = MakeShader("vs_5_0", 1);

  // As the add-on attaches: Fog Strength, VFX Brightness (its sliders apart), the hooks behind them, then the two dispatches.
  fog::Install();
  sheets::Install(std::span(LIT_SHADERS), [] { return true; });
  action::Register(LATER, {.shader_hash = rope.hash});
  action::Register(LATER, {.shader_hash = other.hash});
  action::Register(LATER, {.shader_hash = particle.hash});
  action::Use(DLL_PROCESS_ATTACH);
  fast::Use(DLL_PROCESS_ATTACH);
  auto device = std::make_unique<TestDevice>();
  device->native = native_device;
  auto list = std::make_unique<FogList>();
  auto drawing_list = std::make_unique<DrawingList>();
  list->owner = device.get();
  list->native = native_context;
  drawing_list->owner = device.get();
  drawing_list->native = native_context;
  InvokeVoid<api_event::init_device>(static_cast<reshade::api::device*>(device.get()));
  InvokeVoid<api_event::init_command_list>(static_cast<command_list*>(list.get()));
  InvokeVoid<api_event::init_command_list>(static_cast<command_list*>(drawing_list.get()));
  constexpr uint64_t VERTEX = 0x1000;
  constexpr uint64_t ROPE = 0x2000;
  constexpr uint64_t OTHER = 0x2040;
  constexpr uint64_t PARTICLE = 0x20C0;
  CreatePipeline(device.get(), VERTEX, {&vertex});
  CreatePipeline(device.get(), ROPE, {&rope});
  CreatePipeline(device.get(), OTHER, {&other});
  CreatePipeline(device.get(), PARTICLE, {&particle});
  Bar(fog::internal::runtime.patched.contains(rope.hash) && !fog::internal::runtime.patched.at(rope.hash).after.empty(), "the rope is patched as the game creates it");
  Bind(list.get(), pipeline_stage::vertex_shader, VERTEX);
  Bind(list.get(), pipeline_stage::pixel_shader, ROPE);
  warnings.clear();

  fog::Update(1.f);
  Expect(list.get(), Kind::DRAW, "H3 strength 1", "later empty | draw empty | post empty | SKIP | after empty");
  Bar(!fog::internal::runtime.buffer, "H3 no buffer is made");
  fog::Update(2.f);
  Expect(list.get(), Kind::DRAW, "H1 strength 2", "later 2 1 | draw 2 1 | post 2 1 | SKIP | after empty");
  leave_out = true;
  Expect(list.get(), Kind::DRAW, "H2 left out", "later 2 1 | SKIP | after empty");
  leave_out = false;

  const ComPtr<ID3D11Buffer> two = fog::internal::runtime.buffer;
  Expect(list.get(), Kind::INDEXED, "H6 indexed", "later 2 1 | draw 2 1 | post 2 1 | SKIP | after empty");
  Bar(two == fog::internal::runtime.buffer, "H5 the same buffer while the slider rests");
  fog::Update(0.f);
  Expect(list.get(), Kind::DRAW, "H5 strength 0", "later 0 1 | draw 0 1 | post 0 1 | SKIP | after empty");
  Bar(two != fog::internal::runtime.buffer, "H5 a buffer of its own for the new value");
  Bar(warnings.empty(), "no line in the log while nobody else is at b7");

  // H4, on a device not looked at yet.
  constexpr std::array<float, 4> FOREIGN = {7.f, 7.f, 7.f, 7.f};
  constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = sizeof(FOREIGN), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = FOREIGN.data()};
  ComPtr<ID3D11Buffer> foreign;
  CHECK(SUCCEEDED(native_device->CreateBuffer(&DESC, &initial, &foreign)));
  fog::OnDestroyDevice(device.get());
  Bar(!fog::internal::runtime.buffer && !fog::internal::runtime.device, "H7 the buffer goes with the device");
  fog::Update(1.f);
  for (int draw = 0; draw < 2; ++draw) {
    native_context->PSSetConstantBuffers(fog::SLOT, 1, foreign.GetAddressOf());
    Expect(list.get(), Kind::DRAW, "H4 a foreign buffer", "later 1 0 | draw 1 0 | post 1 0 | SKIP | after empty");
  }
  Bar(warnings.size() == 1 && warnings[0].find("slot 7") != std::string::npos, std::format("H4 one line in the log ({})", warnings.size()));

  ComPtr<ID3D11DeviceContext> deferred;
  CHECK(SUCCEEDED(native_device->CreateDeferredContext(0, &deferred)));
  fog::OnDestroyDevice(device.get());
  list->native = deferred;
  RunCommand(list.get(), Kind::DRAW, false);
  list->native = native_context;
  native_context->PSSetConstantBuffers(fog::SLOT, 1, foreign.GetAddressOf());
  Bar(RunCommand(list.get(), Kind::DRAW, false) == "later 1 0 | draw 1 0 | post 1 0 | SKIP", "H4b behind a deferred context's first draw our buffer stands in for the foreign one");

  // H9.
  fog::Update(2.f);
  log_lines.clear();
  InvokeBool<api_event::draw_or_dispatch_indirect>(static_cast<command_list*>(list.get()), reshade::api::indirect_command::draw, reshade::api::resource{1}, uint64_t{0}, 1u, 16u);
  std::string indirect;
  for (const auto& line : log_lines) indirect += line + " | ";
  indirect += "after " + AtSlot();
  Bar(indirect == "later 2 1 | draw 2 1 | post 2 1 | after empty", "H9 an indirect draw: " + indirect);

  // H8. The hook alone: no other call on the context between.
  ComPtr<ID3D11Multithread> threads;
  CHECK(SUCCEEDED(native_context.As(&threads)));
  const auto at_draw = [&](const std::string& row) {
    gone = {};
    ComPtr<ID3D11PixelShader> shader;
    native_device->CreatePixelShader(other.code.data(), other.code.size(), nullptr, &shader);
    TellWhenGone(shader.Get());
    // Bound once: its last release puts it off to a later call on the context, the next one after SetMultithreadProtected (ReShade: twice a present).
    native_context->PSSetShader(shader.Get(), nullptr, 0);
    native_context->PSSetShader(nullptr, nullptr, 0);
    shader.Reset();
    threads->SetMultithreadProtected(threads->SetMultithreadProtected(TRUE));
    action::CommandContext<action::DrawArguments> command = {.cmd_list = list.get(), .arguments = {.vertex_count = 3, .instance_count = 1}};
    gone.in_call = true;
    const auto result = fog::OnFogLayerDraw(command);
    gone.in_call = false;
    if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
    native_context->Flush();
    ExpectFree(row);
  };
  at_draw("H8 the strength's buffer is there");
  fog::Update(1.5f);
  at_draw("H8 a new strength");
  fog::OnDestroyDevice(device.get());
  at_draw("H8 a device's first draw");
  // Never bound, so its last release destroys it at once.
  ComPtr<ID3D11Buffer> unbound;
  CHECK(SUCCEEDED(native_device->CreateBuffer(&DESC, &initial, &unbound)));
  gone = {};
  TellWhenGone(unbound.Get());
  fog::internal::runtime.buffer.Swap(unbound);
  unbound.Reset();
  gone.in_call = true;
  fog::OnDestroyDevice(device.get());
  gone.in_call = false;
  ExpectFree("H8 the device goes");

  native_context->ClearState();
  Bind(drawing_list.get(), pipeline_stage::vertex_shader, VERTEX);
  TestBoth(drawing_list.get(), rope, particle, ROPE, PARTICLE);

  native_context->PSSetConstantBuffers(fog::SLOT, 1, foreign.GetAddressOf());
  Bind(list.get(), pipeline_stage::pixel_shader, OTHER);
  fog::Update(2.f);
  Expect(list.get(), Kind::DRAW, "H6 no layer", "later 7 7 | draw 7 7 | post 7 7 | SKIP | after 7 7");
  native_context->ClearState();
  fog::Uninstall();
  constexpr uint64_t ROPE_AGAIN = 0x2080;
  CreatePipeline(device.get(), ROPE_AGAIN, {&rope});
  Bind(list.get(), pipeline_stage::pixel_shader, ROPE_AGAIN);
  Expect(list.get(), Kind::DRAW, "H7 uninstalled", "later empty | draw empty | post empty | SKIP | after empty");

  std::printf("FOG HOOKS: %s (%d)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);  // the utilities' modules stay attached
}
