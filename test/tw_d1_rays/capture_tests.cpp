// Divinity: Original Sin EE's rays' scene (ray_tracing.hpp SceneDraw, through the real rt_core Capture) on the GPU, with the
// game's own vertex and pixel shaders (the census's bytes) bound as its G-buffer draws bind them (five targets, gBuffer1
// R32F at rt1, R1's camera at b12, the object's matrix at b0). No helper: a bridge of the test's own that stands ready.
// Each captured draw's corners are read back from the stream-output buffer and compared with camera x matrix x vertex.
// 1. Every WHOLE_PIXEL_SHADERS and TREE_PIXEL_SHADERS hash is a shipped pixel shader's CRC32, and its draw is in the scene:
//    the first whole (no alpha test), the second cut out by t1's alpha (the atlas slice holds t1's, not t0's).
//    CONTROLS: a shader with its cut-out at t0 (0x12019871) is still cut out by t0; the blood surface (0x30A9FAA1) still
//    stays out; a shader let go by destroy_pipeline is no longer known.
// 2. One mesh drawn twice in a frame with two matrices in the same b0 (two barrels; two people with one body mesh): both in
//    the scene, each where it stands.
// 3. The mesh with another matrix a frame later (an opened door): captured again where it stands now.
// 4. Characters alone count as units (Characters Ray Tracing Range, the soldiers' share); a barrel doesn't.
// 5. A five-target draw at 610 x 900 (a portrait) is no part of the scene and leaves the render size alone.
// d1_capture.exe <the census's cso folder>.
#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/divinityoriginalsinenhanced/ray_tracing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace rays = divinity::ray_tracing;
namespace core = twattila::rt_scene::internal;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Divinity 1 capture test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT INDICES = 9;
// The largest gap of a corner, as a share of its largest clip component: float rounding of the game's own products.
constexpr double POSITION_BAR = 1e-5;
constexpr uint32_t RIGID_VERTEX_SHADER = 0x6030403B;
constexpr uint32_t SKINNED_VERTEX_SHADER = 0xAF02AECF;
constexpr uint32_t WALL = 0xCA10D80A;
constexpr uint32_t HERO = 0x6A453AB2;
constexpr uint32_t CUT_OUT_AT_T0 = 0x12019871;
constexpr uint32_t BLOOD = 0x30A9FAA1;

using Matrix = std::array<std::array<double, 4>, 4>;
// R1's camera (tests.cpp).
constexpr Matrix VIEW = {{{0.47485608, -0.0, 0.88006353, -434.66394},
                          {-0.6309851, 0.6970971, 0.34046078, 102.41439},
                          {-0.6134897, -0.71697676, 0.33102077, 125.72453},
                          {0.0, 0.0, 0.0, 1.0}}};
constexpr Matrix PROJECTION = {{{1.357995, 0.0, 0.0, 0.0}, {0.0, 2.4142134, 0.0, 0.0}, {0.0, 0.0, 1.0005003, -0.10005005}, {0.0, 0.0, 1.0, 0.0}}};
constexpr std::array<std::array<float, 3>, 5> CORNERS = {{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.5f, 0.f}, {0.f, 0.f, 2.f}, {1.f, 1.f, 1.f}}};
// The corners' UVs (TEXCOORD0), what a cut-out is read by.
constexpr std::array<std::array<float, 2>, 5> UVS = {{{0.1f, 0.2f}, {0.3f, 0.4f}, {0.5f, 0.6f}, {0.7f, 0.8f}, {0.9f, 0.15f}}};
constexpr std::array<uint16_t, INDICES> INDEX_LIST = {0, 1, 2, 1, 3, 2, 2, 3, 4};

Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) result[row][column] += a[row][k] * b[k][column];
    }
  }
  return result;
}

// An object at `x`, `y`, `z`, turned by `angle` about the vertical.
Matrix Placed(double x, double y, double z, double angle) {
  return {{{std::cos(angle), 0.0, std::sin(angle), x}, {0.0, 1.0, 0.0, y}, {-std::sin(angle), 0.0, std::cos(angle), z}, {0.0, 0.0, 0.0, 1.0}}};
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device game_device;
mock::CommandList cmd_list;

struct Census {
  std::filesystem::path folder;
  std::vector<uint8_t> Read(uint32_t hash) const {
    for (const char* target : {"ps_5_0", "ps_4_0", "vs_4_0", "vs_5_0"}) {
      std::array<char, 40> name = {};
      std::snprintf(name.data(), name.size(), "0x%08X.%s.cso", hash, target);
      std::ifstream file(folder / name.data(), std::ios::binary);
      if (file) return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
    }
    return {};
  }
};

// `shader` made from `code`: what ReShade tells the add-on (the module's own callback and rt_core's).
void Tell(reshade::api::pipeline_subobject_type type, const std::vector<uint8_t>& code, void* shader) {
  reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
  const reshade::api::pipeline_subobject subobject = {.type = type, .count = 1, .data = &desc};
  const reshade::api::pipeline pipeline = {reinterpret_cast<uint64_t>(shader)};
  core::OnInitPipeline(&game_device, {}, 1, &subobject, pipeline);
  rays::internal::OnInitPipeline(&game_device, {}, 1, &subobject, pipeline);
}

ComPtr<ID3D11Buffer> Buffer(const void* data, UINT bytes, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, data != nullptr ? &init : nullptr, &buffer)));
  return buffer;
}

ComPtr<ID3D11Texture2D> Texture(DXGI_FORMAT format, UINT width, UINT height, UINT bind, UINT slices = 1, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = slices, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, data != nullptr ? &init : nullptr, &texture)));
  return texture;
}

// The G-buffer's five targets and its depth.
struct GBuffer {
  std::array<ComPtr<ID3D11RenderTargetView>, 5> targets;
  ComPtr<ID3D11DepthStencilView> depth;

  GBuffer(UINT width, UINT height) {
    constexpr std::array<DXGI_FORMAT, 5> FORMATS = {DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16G16_FLOAT,
                                                    DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM};
    for (size_t i = 0; i < targets.size(); ++i) {
      REQUIRE(SUCCEEDED(device->CreateRenderTargetView(Texture(FORMATS[i], width, height, D3D11_BIND_RENDER_TARGET).Get(), nullptr, &targets[i])));
    }
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(Texture(DXGI_FORMAT_D24_UNORM_S8_UINT, width, height, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, &depth)));
  }

  void Bind() const {
    std::array<ID3D11RenderTargetView*, 5> views = {};
    for (size_t i = 0; i < views.size(); ++i) views[i] = targets[i].Get();
    context->OMSetRenderTargets(static_cast<UINT>(views.size()), views.data(), depth.Get());
  }
};

// A mesh of the game's: its vertex shader, layout, vertices and object constants (b0, the matrix after `bones` bones).
struct Mesh {
  uint32_t hash = 0;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> vertices;
  UINT stride = 0;
  size_t bones = 0;
  ComPtr<ID3D11Buffer> constants;

  void Place(const Matrix& matrix) const {
    std::vector<float> values((bones * 12) + 16);
    for (size_t bone = 0; bone < bones; ++bone) values[(bone * 12) + 0] = values[(bone * 12) + 5] = values[(bone * 12) + 10] = 1.f;
    for (size_t i = 0; i < 16; ++i) values[(bones * 12) + i] = static_cast<float>(matrix[i / 4][i % 4]);
    context->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);
  }
};

// What one draw left in the scene.
struct Captured {
  uint32_t vertices = 0;
  uint32_t flags = 0;
  uint32_t slice = 0;
  uint32_t unit_vertices = 0;
  double gap = 0.0;  // the largest, as a share of the corner's largest component
  double uv_gap = 0.0;  // a cut-out's largest gap to its corners' TEXCOORD0
};

// The draw of `mesh` at `matrix` as the add-on meets it (CaptureAnyDraw's two steps, its vertex shader's hash known here).
Captured Draw(const Mesh& mesh, ID3D11PixelShader* pixel_shader, const Matrix& matrix) {
  mesh.Place(matrix);
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(0, 1, mesh.vertices.GetAddressOf(), &mesh.stride, &OFFSET);
  context->IASetInputLayout(mesh.layout.Get());
  context->VSSetShader(mesh.shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, mesh.constants.GetAddressOf());
  context->PSSetShader(pixel_shader, nullptr, 0);
  auto& runtime = core::runtime;
  const uint32_t first = runtime.captured_vertices;
  const uint32_t units = runtime.unit_vertices;
  twattila::rt_scene::SceneShader shader = {.hash = mesh.hash};
  if (!rays::HOST.scene_draw(context.Get(), &shader)) return {};
  const action::DrawIndexedArguments arguments = {.index_count = INDICES, .instance_count = 1};
  action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = arguments};
  core::Capture(command, shader);
  Captured captured = {.vertices = runtime.captured_vertices - first};
  if (captured.vertices == 0) return captured;
  captured.flags = runtime.captures.back().flags;
  captured.slice = runtime.slices.back();
  captured.unit_vertices = runtime.unit_vertices - units;
  if (captured.vertices != INDICES) return captured;
  const D3D11_BUFFER_DESC read_desc = {.ByteWidth = INDICES * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> read;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, &read)));
  const D3D11_BOX range = {.left = first * 16, .top = 0, .front = 0, .right = (first + INDICES) * 16, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(read.Get(), 0, 0, 0, 0, runtime.objects.captured.Get(), 0, &range);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::array<std::array<float, 4>, INDICES> corners = {};
  std::memcpy(corners.data(), mapped.pData, sizeof(corners));
  context->Unmap(read.Get(), 0);
  const Matrix clip = Multiply(Multiply(PROJECTION, VIEW), matrix);
  for (size_t corner = 0; corner < corners.size(); ++corner) {
    const auto& position = CORNERS[INDEX_LIST[corner]];
    double gap = 0.0;
    double largest = 0.0;
    for (size_t row = 0; row < 4; ++row) {
      const double expected = (clip[row][0] * position[0]) + (clip[row][1] * position[1]) + (clip[row][2] * position[2]) + clip[row][3];
      gap = std::max(gap, std::isnan(corners[corner][row]) ? INFINITY : std::abs(expected - corners[corner][row]));
      largest = std::max(largest, std::abs(expected));
    }
    captured.gap = std::max(captured.gap, gap / largest);
  }
  if ((captured.flags & twattila::dlaa_bridge::RT_FOLIAGE) == 0u) return captured;
  const D3D11_BOX uv_range = {.left = first * 8, .top = 0, .front = 0, .right = (first + INDICES) * 8, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(read.Get(), 0, 0, 0, 0, runtime.objects.captured_uv.Get(), 0, &uv_range);
  REQUIRE(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::array<std::array<float, 2>, INDICES> uvs = {};
  std::memcpy(uvs.data(), mapped.pData, sizeof(uvs));
  context->Unmap(read.Get(), 0);
  for (size_t corner = 0; corner < uvs.size(); ++corner) {
    for (size_t axis = 0; axis < 2; ++axis) {
      captured.uv_gap = std::max(captured.uv_gap, static_cast<double>(std::abs(uvs[corner][axis] - UVS[INDEX_LIST[corner]][axis])));
    }
  }
  return captured;
}

// A new frame, the last one's captures taken by a trace: its still meshes known from then on, as Trace notes them.
void NextFrame() {
  const std::unique_lock lock(core::runtime.mutex);
  for (const auto& capture : core::runtime.captures) {
    if ((capture.flags & twattila::dlaa_bridge::RT_DYNAMIC) == 0u) core::runtime.known[capture.key] = {};
  }
  ++core::runtime.frame;
  core::runtime.captured_vertices = 0;
  core::runtime.unit_vertices = 0;
  core::runtime.captures.clear();
  core::runtime.slices.clear();
  core::runtime.captured_keys.clear();
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 2);
  const Census census = {argv[1]};
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  game_device.native = device;
  cmd_list.owner = &game_device;
  cmd_list.native = context;

  // The bridge ready, as Prepare finds it when nothing changed; the scene's host without ReShade's events.
  auto& bridge = twattila::dlaa_bridge::bridge;
  static twattila::dlaa_bridge::Shared shared = {};
  shared.ready = twattila::dlaa_bridge::READY_UP;
  bridge.started = true;
  bridge.failed = false;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
  REQUIRE(SUCCEEDED(device.As(&bridge.device)));
  REQUIRE(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.ray_tracing = true;
  bridge.upscaler = twattila::dlaa_bridge::UPSCALER_DLSS;
  bridge.fg_backend = twattila::dlaa_bridge::FG_BACKEND_DLSS;
  bridge.rt_atlas.texture = Texture(DXGI_FORMAT_R8_UNORM, twattila::dlaa_bridge::RT_ATLAS_SIZE, twattila::dlaa_bridge::RT_ATLAS_SIZE,
                                    D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, 8);
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_atlas.texture.Get(), nullptr, bridge.rt_atlas.uav.GetAddressOf())));
  bridge.rt_atlas_generation = 1;
  talesofarise::upscaling::SetUse({.ray_tracing = true, .width = WIDTH, .height = HEIGHT});
  REQUIRE(talesofarise::upscaling::PrepareBridge(device.Get()));
  divinity::upscaling::internal::state.display = {WIDTH, HEIGHT};
  twattila::rt_scene::InstallReplayedScene(rays::HOST);
  {
    const std::unique_lock lock(core::runtime.mutex);
    core::runtime.settings = {.sun_shadows = true};
    core::runtime.frame = 500;
    core::runtime.traced_frame = 0;
  }

  // The camera at b12 as the game uploads it.
  {
    std::array<float, divinity::upscaling::internal::PER_VIEW_BYTES / 4> view = {};
    const Matrix view_projection = Multiply(PROJECTION, VIEW);
    for (size_t i = 0; i < 16; ++i) {
      view[i] = static_cast<float>(VIEW[i / 4][i % 4]);
      view[16 + i] = static_cast<float>(PROJECTION[i / 4][i % 4]);
      view[32 + i] = static_cast<float>(view_projection[i / 4][i % 4]);
    }
    std::ranges::copy(std::array<float, 8>{348.15546f, 18.748796f, 306.04633f, 3.f, 200.f, 0.1f, WIDTH, HEIGHT}, view.begin() + 48);
    const auto buffer = Buffer(view.data(), sizeof(view), D3D11_BIND_CONSTANT_BUFFER);
    divinity::upscaling::internal::OnPerView(buffer.Get(), reinterpret_cast<std::byte*>(view.data()));
    context->VSSetConstantBuffers(12, 1, buffer.GetAddressOf());
  }

  const auto mesh_of = [&](uint32_t hash, std::span<const D3D11_INPUT_ELEMENT_DESC> elements, UINT stride, UINT position, size_t bones) {
    const auto code = census.Read(hash);
    REQUIRE(!code.empty() && renodx::utils::hash::ComputeCRC32(code.data(), code.size()) == hash);
    Mesh mesh = {.hash = hash, .stride = stride, .bones = bones};
    REQUIRE(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, &mesh.shader)));
    REQUIRE(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &mesh.layout)));
    Tell(reshade::api::pipeline_subobject_type::vertex_shader, code, mesh.shader.Get());
    std::vector<uint8_t> vertices(CORNERS.size() * stride);
    for (size_t i = 0; i < CORNERS.size(); ++i) {
      if (bones != 0) vertices[(i * stride) + 4] = 255;  // BLENDWEIGHT x: the first bone alone
      std::memcpy(vertices.data() + (i * stride) + position, CORNERS[i].data(), 12);
      std::memcpy(vertices.data() + (i * stride) + position + 12, UVS[i].data(), 8);
    }
    mesh.vertices = Buffer(vertices.data(), static_cast<UINT>(vertices.size()), D3D11_BIND_VERTEX_BUFFER);
    mesh.constants = Buffer(nullptr, static_cast<UINT>(((bones * 12) + 16) * 4), D3D11_BIND_CONSTANT_BUFFER);
    return mesh;
  };
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 5> RIGID_LAYOUT = {{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
  }};
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 7> SKINNED_LAYOUT = {{
      {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 4, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 52, D3D11_INPUT_PER_VERTEX_DATA, 0},
  }};
  const Mesh barrel = mesh_of(RIGID_VERTEX_SHADER, RIGID_LAYOUT, 56, 0, 0);
  const Mesh person = mesh_of(SKINNED_VERTEX_SHADER, SKINNED_LAYOUT, 64, 8, 64);
  const auto indices = Buffer(INDEX_LIST.data(), sizeof(INDEX_LIST), D3D11_BIND_INDEX_BUFFER);
  context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const auto pixel_shader_of = [&](uint32_t hash) {
    const auto code = census.Read(hash);
    REQUIRE(!code.empty() && renodx::utils::hash::ComputeCRC32(code.data(), code.size()) == hash);
    ComPtr<ID3D11PixelShader> shader;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)));
    Tell(reshade::api::pipeline_subobject_type::pixel_shader, code, shader.Get());
    return shader;
  };
  // t0 and t1 with alphas apart, new textures for every shader (a texture has one slice).
  constexpr uint8_t T0_ALPHA = 51;
  constexpr uint8_t T1_ALPHA = 204;
  const auto bind_masks = [&] {
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
    for (size_t slot = 0; slot < views.size(); ++slot) {
      const std::vector<uint32_t> texels(size_t{64} * 64, uint32_t{(slot == 0) ? T0_ALPHA : T1_ALPHA} << 24);
      const auto texture = Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 64, 64, D3D11_BIND_SHADER_RESOURCE, 1, texels.data(), 64 * 4);
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &views[slot])));
    }
    const std::array<ID3D11ShaderResourceView*, 2> bound = {views[0].Get(), views[1].Get()};
    context->PSSetShaderResources(0, 2, bound.data());
  };
  const auto slice_alpha = [&](uint32_t slice) -> int {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> read;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &read)));
    const D3D11_BOX texel = {.left = 100, .top = 200, .front = 0, .right = 101, .bottom = 201, .back = 1};
    context->CopySubresourceRegion(read.Get(), 0, 0, 0, 0, bridge.rt_atlas.texture.Get(), slice, &texel);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const int alpha = *static_cast<const uint8_t*>(mapped.pData);
    context->Unmap(read.Get(), 0);
    return alpha;
  };

  const GBuffer gbuffer(WIDTH, HEIGHT);
  gbuffer.Bind();
  const Matrix here = Placed(346.0, 2.0, 310.0, 0.3);
  const Matrix there = Placed(352.5, 2.0, 315.0, 1.7);

  // 1.
  REQUIRE(rays::WHOLE_PIXEL_SHADERS.size() == 11);
  {
    size_t whole = 0;
    for (const uint32_t hash : rays::WHOLE_PIXEL_SHADERS) {
      NextFrame();
      bind_masks();
      const auto shader = pixel_shader_of(hash);
      const Captured captured = Draw(barrel, shader.Get(), here);
      const bool good = captured.vertices == INDICES && (captured.flags & twattila::dlaa_bridge::RT_FOLIAGE) == 0u && captured.gap <= POSITION_BAR;
      if (!good) std::printf("whole %08X: %u corners, flags %X, gap %.2e\n", hash, captured.vertices, captured.flags, captured.gap);
      whole += good ? 1 : 0;
    }
    size_t trees = 0;
    for (const uint32_t hash : rays::TREE_PIXEL_SHADERS) {
      NextFrame();
      bind_masks();
      const auto shader = pixel_shader_of(hash);
      const Captured captured = Draw(barrel, shader.Get(), here);
      const int alpha = (captured.vertices != 0) ? slice_alpha(captured.slice) : -1;
      const bool good = captured.vertices == INDICES && (captured.flags & twattila::dlaa_bridge::RT_FOLIAGE) != 0u && alpha == T1_ALPHA
                        && captured.gap <= POSITION_BAR && captured.uv_gap <= POSITION_BAR;
      if (!good) {
        std::printf("tree %08X: %u corners, flags %X, mask %d, gap %.2e, UV %.2e\n", hash, captured.vertices, captured.flags, alpha, captured.gap,
                    captured.uv_gap);
      }
      trees += good ? 1 : 0;
    }
    NextFrame();
    bind_masks();
    const auto cut_out = pixel_shader_of(CUT_OUT_AT_T0);
    const Captured cut = Draw(barrel, cut_out.Get(), here);
    const int cut_alpha = (cut.vertices != 0) ? slice_alpha(cut.slice) : -1;
    const auto blood = pixel_shader_of(BLOOD);
    const Captured surface = Draw(barrel, blood.Get(), here);
    const size_t overlays_in = static_cast<size_t>(std::ranges::count_if(rays::OVERLAY_PIXEL_SHADERS, [&](uint32_t hash) {
      const auto overlay = pixel_shader_of(hash);
      return Draw(barrel, overlay.Get(), here).vertices != 0;
    }));
    const auto wall = pixel_shader_of(WALL);
    const auto tree = pixel_shader_of(rays::TREE_PIXEL_SHADERS[0]);
    const auto known = [&] {
      return (rays::internal::whole_pixel_shaders.contains(reinterpret_cast<uint64_t>(wall.Get())) ? 1 : 0)
             + (rays::internal::tree_pixel_shaders.contains(reinterpret_cast<uint64_t>(tree.Get())) ? 1 : 0);
    };
    const bool noted = known() == 2;
    for (auto* shader : {wall.Get(), tree.Get()}) rays::internal::OnDestroyPipeline(&game_device, {reinterpret_cast<uint64_t>(shader)});
    const bool let_go = known() == 0;
    std::printf("1. whole for the rays: %zu of %zu; trees by t1's alpha: %zu of %zu; CONTROLS a cut-out at t0: %u corners, mask %d (t0's %d), blood: "
                "%u corners, %zu of %zu overlays in, a wall's shader noted %d and let go %d\n",
                whole, rays::WHOLE_PIXEL_SHADERS.size(), trees, rays::TREE_PIXEL_SHADERS.size(), cut.vertices, cut_alpha, T0_ALPHA,
                surface.vertices, overlays_in, rays::OVERLAY_PIXEL_SHADERS.size(), noted, let_go);
    CHECK(whole == rays::WHOLE_PIXEL_SHADERS.size());
    CHECK(trees == rays::TREE_PIXEL_SHADERS.size());
    CHECK(cut.vertices == INDICES && (cut.flags & twattila::dlaa_bridge::RT_FOLIAGE) != 0u && cut_alpha == T0_ALPHA);
    CHECK(surface.vertices == 0 && overlays_in == 0);
    CHECK(noted && let_go);
  }

  const auto wall = pixel_shader_of(WALL);
  const auto hero = pixel_shader_of(HERO);
  bind_masks();

  // 2. and 4.
  {
    NextFrame();
    const Captured barrel_here = Draw(barrel, wall.Get(), here);
    const Captured barrel_there = Draw(barrel, wall.Get(), there);
    const Captured person_here = Draw(person, hero.Get(), here);
    const Captured person_there = Draw(person, hero.Get(), there);
    std::printf("2. two barrels of one mesh: %u + %u corners, gaps %.2e, %.2e; two people of one mesh: %u + %u, gaps %.2e, %.2e\n", barrel_here.vertices,
                barrel_there.vertices, barrel_here.gap, barrel_there.gap, person_here.vertices, person_there.vertices, person_here.gap, person_there.gap);
    for (const Captured& captured : {barrel_here, barrel_there, person_here, person_there}) {
      CHECK(captured.vertices == INDICES && captured.gap <= POSITION_BAR);
    }
    std::printf("4. corners counted as units': a barrel %u, a person %u; the characters' range row stays %d\n", barrel_here.unit_vertices,
                person_here.unit_vertices, rays::HOST.characters_dynamic);
    CHECK(barrel_here.unit_vertices == 0 && person_here.unit_vertices == INDICES);
    CHECK(rays::HOST.characters_dynamic);
  }

  // 3.
  {
    NextFrame();
    const Captured closed = Draw(barrel, wall.Get(), here);
    NextFrame();
    const Captured opened = Draw(barrel, wall.Get(), there);
    std::printf("3. a door: %u corners, a frame later at its new place %u, gap %.2e\n", closed.vertices, opened.vertices, opened.gap);
    CHECK(closed.vertices == INDICES && opened.vertices == INDICES && opened.gap <= POSITION_BAR);
  }

  // 5.
  {
    NextFrame();
    const GBuffer portrait(610, 900);
    portrait.Bind();
    const Captured figure = Draw(person, hero.Get(), here);
    const auto size = rays::HOST.render_size();
    gbuffer.Bind();
    const Captured after = Draw(person, hero.Get(), here);
    std::printf("5. a 610 x 900 portrait: %u corners, the render size %u x %u; the same draw at the display's size %u\n", figure.vertices, size[0], size[1],
                after.vertices);
    CHECK(figure.vertices == 0 && size[0] == WIDTH && size[1] == HEIGHT && after.vertices == INDICES);
  }

  std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
