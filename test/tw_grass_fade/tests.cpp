// twattila/grass_fade.hpp on the graphics card (R-2339 S3, N5, N6), its draw callback with mock ReShade objects:
// 1. The game's 100 m (1): a grass draw asks for no second pass over the draw (no post callback), makes no buffer, binds
//    nothing, and doesn't wait for the module's lock (held by another thread).
// 2. Another distance: cb8 holds the fade's and the pre-pass's numbers for the draw, and nothing after it.
// 3. A shader with the game's fade, patched: 150 m away the ground's colour with cb8 unbound (the game's), a quarter of the
//    blade at twice the distance, the ground's again after the draw.
// 4. A device that can't make the buffer: the game's draw, one line in the log, tried once; a new device is tried again.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/grass_fade.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"
#include "test/tw_device.hpp"

using Microsoft::WRL::ComPtr;
namespace fade = twattila::grass_fade;
namespace action = renodx::utils::command_action;

// CHECK: nothing after it can run. EXPECT: counted, the next cases still run (an older header fails more than one).
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)
#define EXPECT(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
static int failures = 0;

extern "C" __declspec(dllexport) const char* const NAME = "Grass fade test";
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  log_lines.emplace_back(message);
}

// The device's CreateBuffer (slot 3), counted, refused while `refuse_buffers`.
using CreateBuffer = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
static CreateBuffer original_create_buffer = nullptr;
static uint32_t buffers_asked = 0;
static bool refuse_buffers = false;
static HRESULT STDMETHODCALLTYPE OnCreateBuffer(ID3D11Device* device, const D3D11_BUFFER_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Buffer** buffer) {
  ++buffers_asked;
  return refuse_buffers ? E_OUTOFMEMORY : original_create_buffer(device, desc, data, buffer);
}
static void CountBuffers(ID3D11Device* device) {
  auto* slot = &(*reinterpret_cast<void***>(device))[3];
  if (*slot == reinterpret_cast<void*>(&OnCreateBuffer)) return;
  DWORD protection = 0;
  VirtualProtect(slot, sizeof(*slot), PAGE_EXECUTE_READWRITE, &protection);
  original_create_buffer = reinterpret_cast<CreateBuffer>(*slot);
  *slot = reinterpret_cast<void*>(&OnCreateBuffer);
  VirtualProtect(slot, sizeof(*slot), protection, &protection);
}

struct Game {
  mock::Device device;
  mock::CommandList list;
  bool Make() {
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr, list.native.GetAddressOf()))) return false;
    list.owner = &device;
    CountBuffers(device.native.Get());
    return true;
  }
  ComPtr<ID3D11Buffer> Bound() const {
    ComPtr<ID3D11Buffer> buffer;
    list.native->PSGetConstantBuffers(fade::SLOT, 1, buffer.GetAddressOf());
    return buffer;
  }
  // A 1 x 1 or 4 x 1 resource's first four floats.
  std::array<float, 4> Read(ID3D11Resource* source, ID3D11Resource* staging) const {
    list.native->CopyResource(staging, source);
    std::array<float, 4> values = {NAN, NAN, NAN, NAN};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(list.native->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return values;
    std::memcpy(values.data(), mapped.pData, sizeof(values));
    list.native->Unmap(staging, 0);
    return values;
  }
};

static ComPtr<ID3DBlob> Compile(std::string_view source, const char* entry, const char* target) {
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, entry, target, 0, 0, blob.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  }
  return blob;
}

template <typename Arguments>
static int Run(const char* kind) {
  using Context = action::CommandContext<Arguments>;
  fade::internal::runtime.device.Reset();
  fade::internal::runtime.buffer.Reset();
  log_lines.clear();
  buffers_asked = 0;
  Game game;
  CHECK(game.Make());
  Context command = {.cmd_list = &game.list};

  // 1. The game's own distance.
  fade::Update(1.f);
  {
    std::unique_lock held(fade::internal::runtime.mutex);
    std::future<bool> draw = std::async(std::launch::async, [&command] { return fade::OnGrassDraw(command).post_callback != nullptr; });
    const bool waited = draw.wait_for(std::chrono::seconds(3)) != std::future_status::ready;
    held.unlock();
    const bool second_pass = draw.get();
    EXPECT(!waited);
    EXPECT(!second_pass);
  }
  EXPECT(buffers_asked == 0);
  EXPECT(game.Bound() == nullptr);
  ID3D11Buffer* none = nullptr;
  game.list.native->PSSetConstantBuffers(fade::SLOT, 1, &none);
  fade::internal::runtime.device.Reset();
  fade::internal::runtime.buffer.Reset();

  // 2. Twice the distance, then half of it.
  ComPtr<ID3D11Buffer> staging;
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  CHECK(SUCCEEDED(game.device.native->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf())));
  buffers_asked = 0;
  for (const auto& [distance, expected] : {std::pair{2.f, std::array<float, 4>{-0.5f, 100.f, 50.f, 0.f}}, std::pair{0.5f, std::array<float, 4>{1.f, -50.f, -25.f, 0.f}}}) {
    fade::Update(distance);
    const auto result = fade::OnGrassDraw(command);
    CHECK(result.post_callback != nullptr && !result.bypass);
    const ComPtr<ID3D11Buffer> bound = game.Bound();
    CHECK(bound != nullptr);
    CHECK(game.Read(bound.Get(), staging.Get()) == expected);
    result.post_callback(command, result.post_data);
    CHECK(game.Bound() == nullptr);
  }
  EXPECT(buffers_asked == 1);

  // 3. The fade as the game writes it: 1 - min(1, distance x 0.01), 150 m away.
  constexpr std::string_view SOURCE = R"(
void Vertex(uint id : SV_VertexID, out float3 world : WORLD, out float4 position : SV_Position) {
  world = float3(150, 0, 0);
  position = float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);
}
float4 Pixel(float3 world : WORLD) : SV_Target { return 1 - min(1, length(world) * 0.01); }
)";
  const ComPtr<ID3DBlob> vertex = Compile(SOURCE, "Vertex", "vs_5_0");
  const ComPtr<ID3DBlob> pixel = Compile(SOURCE, "Pixel", "ps_5_0");
  CHECK(vertex != nullptr && pixel != nullptr);
  const std::vector<uint8_t> patched = fade::internal::Patch({static_cast<const uint8_t*>(pixel->GetBufferPointer()), pixel->GetBufferSize()}, false);
  CHECK(!patched.empty());
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  CHECK(SUCCEEDED(game.device.native->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
  CHECK(SUCCEEDED(game.device.native->CreatePixelShader(patched.data(), patched.size(), nullptr, pixel_shader.GetAddressOf())));
  D3D11_TEXTURE2D_DESC target_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11Texture2D> target_staging;
  CHECK(SUCCEEDED(game.device.native->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf())));
  CHECK(SUCCEEDED(game.device.native->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf())));
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  CHECK(SUCCEEDED(game.device.native->CreateTexture2D(&target_desc, nullptr, target_staging.GetAddressOf())));
  ID3D11DeviceContext* context = game.list.native.Get();
  const D3D11_VIEWPORT viewport = {.Width = 1.f, .Height = 1.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);
  const auto drawn = [&] {
    constexpr std::array<float, 4> CLEAR = {-1.f, -1.f, -1.f, -1.f};
    context->ClearRenderTargetView(target_view.Get(), CLEAR.data());
    context->Draw(3, 0);
    return game.Read(target.Get(), target_staging.Get())[0];
  };
  fade::Update(2.f);
  const float unbound = drawn();
  const auto result = fade::OnGrassDraw(command);
  const float doubled = drawn();
  result.post_callback(command, result.post_data);
  const float after = drawn();
  std::printf("3. %s: 150 m away, the blade's share: the game's %g, at twice the distance %g, after the draw %g\n", kind, unbound, doubled, after);
  CHECK(unbound == 0.f && std::abs(doubled - 0.25f) < 1e-6f && after == 0.f);

  // 4. A device without room for it, then a new one.
  fade::internal::runtime.device.Reset();
  fade::internal::runtime.buffer.Reset();
  buffers_asked = 0;
  refuse_buffers = true;
  for (uint32_t draw = 0; draw < 3; ++draw) CHECK(fade::OnGrassDraw(command).post_callback == nullptr);
  refuse_buffers = false;
  EXPECT(buffers_asked == 1);
  EXPECT(game.Bound() == nullptr);
  EXPECT(std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("Grass fade: its constant buffer could not be made (0x8007000E)") != std::string::npos; }) == 1);
  Game other;
  CHECK(other.Make());
  Context other_command = {.cmd_list = &other.list};
  CHECK(fade::OnGrassDraw(other_command).post_callback != nullptr);
  EXPECT(other.Bound() != nullptr && log_lines.size() == 1);
  std::printf("%s: %s\n", kind, failures == 0 ? "passed" : "FAIL");
  return 0;
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  failures += Run<action::DrawArguments>("draws");
  failures += Run<action::DrawIndexedArguments>("indexed draws");
  // The module's buffer goes with its device here, not at the process's end.
  fade::internal::runtime.buffer.Reset();
  fade::internal::runtime.device.Reset();
  if (failures != 0) return 1;
  std::printf("PASS\n");
  return 0;
}
