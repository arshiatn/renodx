// The ray tracing's known meshes (twattila/rt_core.hpp Capture, Trace, ForgetGoneBuffers; R-1663) when the game destroys a mesh's
// buffers and makes another mesh's at the same address, on the graphics card: the real InstallScene, Update, Capture and Trace, a
// stand-in helper that takes every request, buffers whose real end calls ReShade's destroy_resource listeners (as ReShade
// does, by the buffer's private data). Where D3D puts a new buffer is chance (4096 new ones: none at the old one's address), so
// R1 to R8 take the draw's side of it alone: the listeners told of the end, then a draw with that very address.
// A draw's answer is the number of its captures: 1, its triangles go to the helper (over those of the same key), 0, the mesh is
// known and only marked drawn.
// - R1 another mesh at a known one's vertex buffer: captured at its first draw (before the fix: 0, the old mesh stayed in
//   its place for the rays). R2 then known. R3, R4 the same for the index buffer.
// - R5 destroyed and made again within the frame of its first capture, both drawn in it: captured at the next frame's draw
//   (the frame's trace knew the old one), R6 then known.
// - R7 a known mesh drawn, destroyed and another one drawn in one frame: captured in it, R8 known two frames later.
// - R9 CONTROL: a buffer of no mesh destroyed, and a known mesh's draws: no capture. R10 without draws the list of ends is
//   empty after a present. R11 a known mesh's buffer let go by the game really ends (nobody else holds it): its address is free.
// - R12 another object's constant buffer at a known one's address: captured, R13 then known.
// - R14 a known one's place taken twice in one frame: the last is captured at the next frame's draw, R15 then known.
// - R16 captured over a gone one in a frame without a trace: captured again, then known. R17 its end in a frame without a draw or
//   a trace. R18 a new mesh captured and gone in a frame without a trace.
// - M1 to M8 a cut-out's mask on its way to the helper (hit_texture_pages.hpp MasksOnTheirWay; the helper's half of the block played here):
//   M1 frames without a used picture before a helper that never opens the block (the requests while it still makes its programs come
//   before them and are not counted), M2 a mesh drawn after such a trace stays out, M3 one drawn
//   before it is known, M4 every request from the second to the first used one tells the reset, the next does not; after the helper's scene
//   went: M5 the picture is used at the request after the list that brought the last of more masks than one list takes, M6 the ambient of a frame before is not used
//   with it, M7 the reset told as in M4, M8 the pages were open (the route's probes answered) before.
//   M9 the upscaler's history starts again with the first used picture alone, not in the wait and not with the next one.
// - R19 two objects of one mesh, their constants at b3 (the short key they share stands for neither): the end of one's
//   constants captures that one alone. R20 a tree's answers go with its buffer.
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;
using api_event = reshade::addon_event;

static std::array<std::vector<void*>, 512> event_lists;
extern "C" __declspec(dllexport) const char* const NAME = "Mesh reuse test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
}

namespace {

int failures = 0;
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); return 1; } } while (false)

void Judge(const char* bar, size_t captures, size_t expected, const char* what) {
  const bool passed = captures == expected;
  if (!passed) ++failures;
  std::printf("%s %s: %zu captures (%zu expected): %s\n", passed ? "PASS" : "FAIL", bar, captures, expected, what);
}

mock::Device device_proxy;
std::atomic<uint32_t> ends = 0;

// ReShade's word of a resource's end: the last reference of its private data.
class EndNotice : public IUnknown {
 public:
  explicit EndNotice(uint64_t handle) : handle(handle) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --references;
    if (left == 0) {
      ++ends;
      for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
        reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {handle});
      }
      delete this;
    }
    return left;
  }

 private:
  uint64_t handle;
  std::atomic<ULONG> references = 1;
};
constexpr GUID END_NOTICE = {0x2B7C9E10, 0x51F3, 0x4D8A, {0x9C, 0x11, 0x6E, 0x02, 0x7A, 0x44, 0xB9, 0x35}};

std::atomic<bool> helper_stop = false;
std::atomic<bool> helper_traces = true;  // false: it answers without a trace
std::atomic<uint32_t> helper_untraced = 0;  // the requests it answered so

}  // namespace

int main() {
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  REQUIRE(adapter);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  device_proxy.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &device_proxy;
  cmd_list.native = context;

  const auto buffer_of = [&](UINT bind) {
    ComPtr<ID3D11Buffer> buffer;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 4096, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    if (SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))) {
      auto* notice = new EndNotice(reinterpret_cast<uintptr_t>(buffer.Get()));
      buffer->SetPrivateDataInterface(END_NOTICE, notice);
      notice->Release();
    }
    return buffer;
  };
  const auto camera_constants = buffer_of(D3D11_BIND_CONSTANT_BUFFER);
  const auto object_constants = buffer_of(D3D11_BIND_CONSTANT_BUFFER);  // b1 to b4 are in a mesh's key, the camera's b0 is not
  constexpr UINT WIDTH = 64;
  constexpr UINT HEIGHT = 32;
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth;
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, &depth_texture)));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), nullptr, &depth)));
  constexpr char VERTEX_SHADER[] = "float4 main(float4 position : POSITION) : SV_Position { return position; }";
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(VERTEX_SHADER, sizeof(VERTEX_SHADER) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr)));
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  const D3D11_INPUT_ELEMENT_DESC element = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_shader)));
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, code->GetBufferPointer(), code->GetBufferSize(), &layout)));

  // The stand-in helper: every request taken.
  auto& bridge = twattila::dlaa_bridge::bridge;
  static twattila::dlaa_bridge::Shared shared;
  ComPtr<ID3D11Device5> device5;
  REQUIRE(SUCCEEDED(device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.shared = &shared;
  shared.ready = 1;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.ray_tracing = true;
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
      shared.evaluated = (helper_traces.load() ? 1u : 0u);
      helper_untraced += 1u - shared.evaluated;
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });
  const std::unique_ptr<std::thread, decltype([](std::thread* thread) {
    helper_stop.store(true);
    SetEvent(twattila::dlaa_bridge::bridge.request);
    thread->join();
  })> helper_joined(&helper);

  static const std::array<core::SceneShader, 1> SHADERS = {{{.hash = 0x57EA4ED0}}};
  core::InstallScene(SHADERS, {.camera = [](ID3D11Buffer*, core::Camera*) { return true; },
                                .render_size = [] { return std::array<UINT, 2>{WIDTH, HEIGHT}; }});
  auto& runtime = core::internal::runtime;
  {
    const std::unique_lock lock(runtime.mutex);
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    core::internal::game_code[SHADERS[0].hash].assign(bytes, bytes + code->GetBufferSize());
  }

  const auto present = [&] { core::Update({.sun_shadows = true}); };
  ComPtr<ID3D11Buffer> more_constants;  // at b3: none, or the drawn object's
  // The draw of the mesh in `vertices` and `indices`; the captures it added.
  const auto draw = [&](const ComPtr<ID3D11Buffer>& vertices, const ComPtr<ID3D11Buffer>& indices) {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    context->OMSetRenderTargets(0, nullptr, depth.Get());
    context->VSSetConstantBuffers(0, 1, camera_constants.GetAddressOf());
    context->VSSetConstantBuffers(1, 1, object_constants.GetAddressOf());
    context->VSSetConstantBuffers(3, 1, more_constants.GetAddressOf());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->IASetInputLayout(layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    const auto captures = [&] {
      const std::unique_lock lock(runtime.mutex);
      return runtime.captures.size();
    };
    const size_t before = captures();
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = &cmd_list, .arguments = {.index_count = 36, .instance_count = 1, .first_index = 0, .vertex_offset = 0, .first_instance = 0}};
    core::internal::Capture(command, SHADERS[0]);
    context->ClearState();
    return captures() - before;
  };
  const auto trace = [&] {
    core::Trace(context.Get(), nullptr, core::Camera{});
    const std::unique_lock lock(runtime.mutex);
    return runtime.traced_frame == runtime.frame;
  };
  // The end of the buffer at `address`, told as ReShade does; a draw with it after this is another mesh's.
  const auto replace = [&](const ComPtr<ID3D11Buffer>& address) {
    for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
      reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(address.Get())});
    }
  };

  namespace hit = twattila::hit_textures;
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> mask;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &mask)));
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &bridge.rt_ambient.texture))
            && SUCCEEDED(device->CreateShaderResourceView(bridge.rt_ambient.texture.Get(), nullptr, &bridge.rt_ambient.srv)));
    const auto leaf = buffer_of(D3D11_BIND_VERTEX_BUFFER);
    const auto leaf_indices = buffer_of(D3D11_BIND_INDEX_BUFFER);
    const auto reset_told = [] { return (shared.rt_di_flags & twattila::dlaa_bridge::RT_DI_RESET) != 0; };
    const auto ambient_stands = [&] {
      const std::unique_lock lock(runtime.mutex);
      return core::internal::TracedAmbient() != nullptr;
    };
    const auto ambient_present = [&] { core::Update({.sun_shadows = true, .ambient_occlusion = true}); };
    uint32_t id = HIT_TEXTURE_NONE;
    size_t unused = 0;
    size_t untold = 0;
    size_t late_captures = 0;
    size_t known_captures = 0;
    // Ray tracing's programs still being made (the helper's scene_status): more requests than the wait has lists, none of them traced.
    // A mesh of their own: without a draw the core has no objects yet, and no request goes out.
    const auto start_vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER);
    const auto start_indices = buffer_of(D3D11_BIND_INDEX_BUFFER);
    helper_traces.store(false);
    strcpy_s(shared.rt_status, "Ray tracing starts: 1 of 2 programs ready");
    for (uint32_t request = 0; request < 2 * hit::PROBE_LISTS; ++request) {
      ambient_present();
      hit::pages.Use(mask.Get(), hit::DEFINE_KEEP_TOP);
      draw(start_vertices, start_indices);
      REQUIRE(!trace());
    }
    REQUIRE(helper_untraced.load() == 2 * hit::PROBE_LISTS);
    helper_traces.store(true);
    shared.rt_status[0] = '\0';
    bridge.reset_next = {};
    size_t early_resets = 0;
    for (bool used = false; !used && unused < 200;) {
      ambient_present();
      id = hit::pages.Use(mask.Get(), hit::DEFINE_KEEP_TOP);
      known_captures += draw(leaf, leaf_indices);
      used = trace();
      untold += (reset_told() || (!used && unused == 0)) ? 0u : 1u;
      if (used) continue;
      early_resets += bridge.reset_next[twattila::dlaa_bridge::EVALUATE] ? 1u : 0u;
      ++unused;
      REQUIRE(core::MasksOnTheirWay());
      late_captures += draw(buffer_of(D3D11_BIND_VERTEX_BUFFER), leaf_indices);
    }
    Judge("M1", unused, hit::PROBE_LISTS - 1, "(frames) no picture used before a helper that never opens the block");
    Judge("M2", late_captures, 0, "a new mesh after such a trace");
    Judge("M3", known_captures, 1, "a mesh in front of such traces: once");
    Judge("M4", untold, 0, "(requests) without the reset from the second to the first used one");
    Judge("M9", (early_resets == 0 && std::exchange(bridge.reset_next[twattila::dlaa_bridge::EVALUATE], false)) ? 1 : 0, 1,
          "(resets) of the upscaler's history with the first used picture alone");
    ambient_present();
    hit::pages.Use(mask.Get(), hit::DEFINE_KEEP_TOP);
    REQUIRE(trace());
    Judge("M4", reset_told() ? 1 : 0, 0, "(resets) told by the next one");
    Judge("M9", bridge.reset_next[twattila::dlaa_bridge::EVALUATE] ? 1 : 0, 0, "(resets) of the upscaler's history told by the next one");
    REQUIRE(ambient_stands());

    // The helper's half: a new device, and a texture manager that takes every list of its session. It answers after the request, so the
    // add-on reads it with the next one.
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, hit::BlockName(GetCurrentProcessId()).c_str());
    REQUIRE(mapping != nullptr);
    auto* block = static_cast<hit::Block*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    REQUIRE(block != nullptr);
    shared.rt_device = shared.rt_device + 1;
    size_t brought_at = 0;
    size_t used_at = 0;
    size_t stood = 0;
    size_t probed_at = 0;
    std::vector<ComPtr<ID3D11ShaderResourceView>> masks = {mask};
    const D3D11_TEXTURE2D_DESC tiny = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                        .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    while (masks.size() < hit::MAX_DEFINES + 8) {
      const std::array<uint32_t, 4> texels = {static_cast<uint32_t>(masks.size())};  // each its own bytes: none merged with another
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 4};
      ComPtr<ID3D11Texture2D> one;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&tiny, &data, &one)) && SUCCEEDED(device->CreateShaderResourceView(one.Get(), nullptr, &masks.emplace_back())));
    }
    std::unordered_set<uint32_t> missing;
    size_t first_at = 0;
    untold = 0;
    for (size_t request = 1; used_at == 0 && request < 100; ++request) {
      ambient_present();
      for (const auto& one : masks) {
        id = hit::pages.Use(one.Get(), hit::DEFINE_KEEP_TOP);
        REQUIRE(id != HIT_TEXTURE_NONE);
        if (request == 1) {
          missing.insert(id);
        }
      }
      draw(leaf, leaf_indices);
      const bool used = trace();
      untold += (reset_told() || (!used && request == 1)) ? 0u : 1u;
      if (used) {
        used_at = request;
      } else {
        stood += ambient_stands() ? 1u : 0u;
      }
      const hit::ToHelper& list = block->to_helper;
      hit::ToAddon& answer = block->to_addon;
      if (list.session == 9) {
        for (uint32_t run = 0; run < list.run_count; ++run) {
          if (missing.erase(list.runs[run].id) != 0) {
            first_at = (first_at == 0 ? request : first_at);
            brought_at = (missing.empty() ? request : 0);
          }
          if (list.runs[run].id < hit::FIRST_ID) {
            answer.probe_done |= 1u << (list.runs[run].id - 1);
            answer.probe_passed = answer.probe_done;
            probed_at = request;
          }
        }
        answer.serial = list.serial;
      }
      answer.session = 9;
      answer.looked = list.serial;
    }
    std::printf("the pages' probes with request %zu, %zu masks with requests %zu to %zu, the first used picture with request %zu\n", probed_at, masks.size(), first_at, brought_at,
                used_at);
    REQUIRE(used_at != 0);
    REQUIRE(brought_at == 0 || brought_at > first_at);  // one list did not take them all
    Judge("M5", brought_at != 0 ? used_at - brought_at : 0, 1, "(requests) from the last mask's list to the first used picture");
    Judge("M6", stood, 0, "(frames) with the ambient of a picture that is not used");
    Judge("M7", untold, 0, "(requests) without the reset from the second to the first used one");
    Judge("M8", (probed_at != 0 && first_at > probed_at) ? 1 : 0, 1, "(answers) of the probes before the first mask's list");
    UnmapViewOfFile(block);
    CloseHandle(mapping);
    hit::pages.ReleaseAll();
    bridge.rt_ambient = {};
  }

  auto vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER);
  auto indices = buffer_of(D3D11_BIND_INDEX_BUFFER);
  present();
  Judge("setup", draw(vertices, indices), 1, "a new mesh");
  REQUIRE(trace());
  present();
  Judge("setup", draw(vertices, indices), 0, "the same again");
  REQUIRE(trace());

  present();
  replace(vertices);
  Judge("R1", draw(vertices, indices), 1, "another mesh at the known one's vertex buffer");
  REQUIRE(trace());
  present();
  Judge("R2", draw(vertices, indices), 0, "it again");
  REQUIRE(trace());

  present();
  replace(indices);
  Judge("R3", draw(vertices, indices), 1, "another mesh at the known one's index buffer");
  REQUIRE(trace());
  present();
  Judge("R4", draw(vertices, indices), 0, "it again");
  REQUIRE(trace());

  auto second = buffer_of(D3D11_BIND_VERTEX_BUFFER);
  present();
  Judge("setup", draw(second, indices), 1, "a second new mesh");
  replace(second);
  draw(second, indices);
  REQUIRE(trace());
  present();
  Judge("R5", draw(second, indices), 1, "one that took the place of a mesh captured in its own frame");
  REQUIRE(trace());
  present();
  Judge("R6", draw(second, indices), 0, "it again");
  REQUIRE(trace());

  present();
  Judge("setup", draw(second, indices), 0, "known, drawn");
  replace(second);
  Judge("R7", draw(second, indices), 1, "another in its place in the same frame");
  REQUIRE(trace());
  present();
  draw(second, indices);
  REQUIRE(trace());
  present();
  Judge("R8", draw(second, indices), 0, "two frames later");
  REQUIRE(trace());

  present();
  replace(object_constants);
  Judge("R12", draw(second, indices), 1, "another object's constants at the known one's buffer");
  REQUIRE(trace());
  present();
  Judge("R13", draw(second, indices), 0, "it again");
  REQUIRE(trace());

  present();
  replace(second);
  Judge("setup", draw(second, indices), 1, "a third mesh there");
  replace(second);
  draw(second, indices);
  REQUIRE(trace());
  present();
  Judge("R14", draw(second, indices), 1, "a fourth, in the frame the third was captured in");
  REQUIRE(trace());
  present();
  Judge("R15", draw(second, indices), 0, "it again");
  REQUIRE(trace());

  present();
  replace(second);
  Judge("setup", draw(second, indices), 1, "another one there, in a frame without a trace");
  present();
  Judge("R16", draw(second, indices), 1, "it again: no trace took its capture");
  REQUIRE(trace());
  present();
  Judge("R16", draw(second, indices), 0, "then known");
  REQUIRE(trace());
  present();
  replace(second);
  present();
  Judge("R17", draw(second, indices), 1, "one whose end fell in a frame without a draw or a trace");
  REQUIRE(trace());
  present();
  Judge("R17", draw(second, indices), 0, "then known");
  REQUIRE(trace());
  const auto third = buffer_of(D3D11_BIND_VERTEX_BUFFER);
  present();
  Judge("setup", draw(third, indices), 1, "a new mesh, in a frame without a trace");
  replace(third);
  present();
  Judge("R18", draw(third, indices), 1, "another one there");
  REQUIRE(trace());
  present();
  Judge("R18", draw(third, indices), 0, "then known");
  REQUIRE(trace());

  const auto shared_mesh = buffer_of(D3D11_BIND_VERTEX_BUFFER);
  const auto first_object = buffer_of(D3D11_BIND_CONSTANT_BUFFER);
  const auto second_object = buffer_of(D3D11_BIND_CONSTANT_BUFFER);
  const auto draw_object = [&](const ComPtr<ID3D11Buffer>& constants) {
    more_constants = constants;
    const size_t captures = draw(shared_mesh, indices);
    more_constants.Reset();
    return captures;
  };
  present();
  Judge("setup", draw_object(first_object) + draw_object(second_object), 2, "two objects of one mesh");
  REQUIRE(trace());
  present();
  Judge("setup", draw_object(first_object) + draw_object(second_object), 0, "both known");
  REQUIRE(trace());
  present();
  replace(second_object);
  Judge("R19", draw_object(first_object), 0, "the first, the second one's constants gone");
  Judge("R19", draw_object(second_object), 1, "the second");
  REQUIRE(trace());
  present();
  Judge("R19", draw_object(first_object) + draw_object(second_object), 0, "then both known");
  REQUIRE(trace());

  constexpr uint64_t PLANT = 77;
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.plants.try_emplace(PLANT).first->second.used_frame = runtime.frame;
    runtime.mesh_buffers[reinterpret_cast<uintptr_t>(third.Get())].insert(PLANT);
  }
  replace(third);
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    Judge("R20", runtime.plants.count(PLANT), 0, "(plants) a tree's answers after its buffer's end");
  }

  present();
  draw(vertices, indices);
  draw(second, indices);
  REQUIRE(trace());

  present();
  buffer_of(D3D11_BIND_VERTEX_BUFFER).Reset();
  context->Flush();
  Judge("R9 CONTROL", draw(vertices, indices) + draw(second, indices), 0, "a buffer of no mesh destroyed");
  REQUIRE(trace());
#if !defined(TEST_OLD_CODE)
  for (int made = 0; made < 100; ++made) buffer_of(D3D11_BIND_VERTEX_BUFFER).Reset();
  context->Flush();
  present();
  Judge("R10", core::internal::gone_buffers.handles.size(), 0, "(ends kept after a present without draws)");
#endif
  for (int frame = 0; frame < 4; ++frame) {
    present();
    draw(vertices, indices);
    REQUIRE(trace());
  }
  const uint32_t ends_before = ends.load();
  second.Reset();
  context->Flush();
  Judge("R11", ends.load() - ends_before, 1, "(ends) a known mesh's buffer let go");
  core::UninstallScene();
  std::printf(failures == 0 ? "MESH REUSE PASS\n" : "MESH REUSE: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
