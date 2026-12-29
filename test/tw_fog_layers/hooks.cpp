// Fog Strength's hook of its layers' draws (src/games/twattila/fog_layers.hpp), as the add-on runs it: the add-on's own create callback, the draws once
// through command_action's RunCallbacks and once through its fast dispatch (tw_draw_dispatch's ReShade), a real D3D11 context under them.
// NVIDIA room: none (no light in it: which buffer stands at which draw).
// fog_hooks.exe <the rope DF98CBDF's .cso>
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
#define main DispatchMain
#include "test/tw_draw_dispatch/tests.cpp"
#undef main

#include <d3d11.h>

#include <fstream>
#include <iterator>

#include "src/games/twattila/fog_layers.hpp"
#include "test/tw_device.hpp"

namespace fog = twattila::fog_layers;
using Microsoft::WRL::ComPtr;

static int failures = 0;
static void Bar(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "ok  " : "FAIL", what.c_str());
}

static ComPtr<ID3D11Device> native_device;
static ComPtr<ID3D11DeviceContext> native_context;

// What stands at the pixel stage's b7: its first two numbers, or "empty".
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
  const std::string said = std::format("{} {}", values[0], values[1]);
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
  return {.post_callback = [](Context&, const void*) { log_lines.push_back("post " + AtSlot()); }};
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

int main(int argc, char** argv) {
  CHECK(argc > 1);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &native_device, nullptr, &native_context)));
  std::ifstream file(argv[1], std::ios::binary);
  Shader rope = {.code = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()}, .type = pipeline_subobject_type::pixel_shader};
  rope.hash = renodx::utils::hash::ComputeCRC32(rope.code.data(), rope.code.size());
  CHECK(rope.hash == 0xDF98CBDF);
  const Shader other = MakeShader("ps_5_0", 1);
  const Shader vertex = MakeShader("vs_5_0", 1);

  // As the add-on attaches: ours, then the hooks behind it, then the two dispatches.
  fog::Install();
  action::Register(LATER, {.shader_hash = rope.hash});
  action::Register(LATER, {.shader_hash = other.hash});
  action::Use(DLL_PROCESS_ATTACH);
  fast::Use(DLL_PROCESS_ATTACH);
  auto device = std::make_unique<TestDevice>();
  device->native = native_device;
  auto list = std::make_unique<FogList>();
  list->owner = device.get();
  list->native = native_context;
  InvokeVoid<api_event::init_device>(static_cast<reshade::api::device*>(device.get()));
  InvokeVoid<api_event::init_command_list>(static_cast<command_list*>(list.get()));
  constexpr uint64_t VERTEX = 0x1000;
  constexpr uint64_t ROPE = 0x2000;
  constexpr uint64_t OTHER = 0x2040;
  CreatePipeline(device.get(), VERTEX, {&vertex});
  CreatePipeline(device.get(), ROPE, {&rope});
  CreatePipeline(device.get(), OTHER, {&other});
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
