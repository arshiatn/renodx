// Smooth Half-Size Particles (twattila/particle_history.hpp and its resolve), Warhammer III's composite
// (twwarhammer3/vfx_particles.hpp) and Attila's Particles at Half Resolution (twattila/particle_layer.hpp) on the GPU,
// with the addons' own shaders: built once a game, PARTICLE_TEST_WH3 against build\twwarhammer3.include, else Attila
// against build32\twattila.include. tests.exe [<Warhammer III's shader dump folder: 43606BB8's bytes>] [--time] [--sheets] [--cards]
// Both games, the resolve on a 64 x 32 layer of a 128 x 64 render (a flat wall 20 m away, the camera looking at it):
// 1. A spark flipping between two neighbouring texels every frame: both average it (over 8 frames their spread at most 25% of
//    their mean, the mean within 5% of half the spark).
// 2. A spark moving 4 texels a frame: at least 90% of it where it is, at most 5% where it was.
// 3. Smoke fixed on the wall while the camera pans 0.37 texels a frame: its edge less than half a texel from this frame's.
// 4. A 100 m camera jump, a 20 m move that takes all of it off screen, a frame left out, a restart: this frame's layer to the
//    bit (and a control without any of them: the history used).
// Warhammer III (the game's composite 43606BB8 from the dump against ours, both through vfx_particles.hpp's callbacks):
// 5. Flat depth, a first frame, a uniform half zeroth moment: ours gives the game's to 1e-5; so does Particle Edges by Depth
//    (the composite alone, the half layer as drawn).
// 6. A near box in front of smoke the game drew into the half layer behind it (its depth the farthest of each 2 x 2): the box's
//    pixels get under 1% of it, where the game's gives the pixels next to the edge half of it; away from the edge the game's.
//    Both with Smooth Half-Size Particles and with Particle Edges by Depth alone.
// 7. Rows off: the game's shader stays bound, nothing captured. The composite with a writable depth target on the depth the
//    upsample reads: the game's composite (one log line); read-only: ours.
// 12. Particles at Half Resolution: a sharp draw waits for the half layer's only if the last frame had one; where it never comes the
//     sprites stay sharp, where it stops one frame's are lost.
// Attila (particle_layer.hpp's callbacks with mock ReShade objects):
// 8. Over, premultiplied and added particles through the layer: within one R11G11B10 rounding of the blend math away from the
//    quads' edges; a subtract or destination-colour blend stays at full size (one log line), and the frame's later draws.
// 9. At 66% render scale (42 x 31 of 64 x 48): the layer's depth is the farthest of the 2 x 2 under each texel by the CPU's model, the
//    composite writes only the render's part.
// 10. The layer's camera is the game's but c30 (the layer's size); the game's state after each draw; a static scene with Smooth
//     Half-Size Particles as without (its first frame to the bit); a layer no reader takes stops the row (one log line) until
//     it goes off and on; a particle draw with an output-stage UAV bound stays at full size, and at the layer's reader such a
//     UAV is bound again after the composite with its counter kept.
// 11. Particle Resolution Half and Quarter (its layer 32 x 24, 16 x 12), smoke over the screen between a near box (0.6 m) and
//     a wall (30 m) against the game's full-size draws, away from the screen's edges: with Full-Resolution Particle Edges every pixel
//     within one R11G11B10 step (the box's outline drawn again at full size: those pixels to the bit); without, the box's
//     outline as the depth-weighted upsample leaves it (printed). The same with a second hook on the pixel shader that binds the
//     smoke's colour for the draw and takes it away in its post callback, as Smoke Light's store: the outline within the step.
//     CONTROL (must fail): the edges drawn after it is gone, as the finalize callback drew them. A draw another hook bypasses:
//     the game's state is back, nothing drawn.
// 15. VFX Brightness by the effect's picture (effect_sheets.hpp's callback and events): the lists at the pixel stage's b7 between a lit
//     particle draw's callback and its finalize, read back, are the ones the arrays were made with (H1 to H12, H14, TestSheets); H13 the
//     same beside Half and Quarter with Full-Resolution Particle Edges, whose second draw reads them too. CONTROL: taken off before it.
//     NVIDIA room: looked (RTXPT-Assets, RTXDI-Assets, NRD-Sample's, Khronos' glTF-Sample-Assets), none fits: this sorts pictures, it
//     lights nothing. --sheets: part 15 without H13 alone.
// 16 to 18: small cards (sparks, rain, far flames) at full size and the layer laid back by its true ratio, with the game's lit particle
//     shaders as the add-on builds them (vfx00, vfx01) and with every output of the game's geometry shader. NVIDIA rooms looked at:
//     OpacityMapping and Particle Upsampling (SDK 11 / GameWorks) show the method but hold no finished picture; the truth here is the
//     game's own full-size draw, to the bit.
// 16. 256 x 144, Half and Quarter, back to front a spark, big smoke, a card turned from big to small, a spark, a streak over it, a spark behind a
//     near box, a card without a picture, an alpha-crushed one. a: the pixels where a small card holds something are Full's to the bit, with
//     and without Full-Resolution Particle Edges. b: every other pixel within one R11G11B10 step. c: the marks are those pixels, none more
//     (each card drawn alone by the game's shader; the level by Microsoft's rule). d: big smoke alone: no mark, the picture as without small cards.
// 17. 221 x 125 of 336 x 190: d the layer's depth by the CPU's model; r smoke in a straight ramp within .1 render pixel of Full's place;
//     s the same smoothed, a still picture the same to the bit; e the soft edge against a slanted wall within .25.
// 18. a: a shader not in the list, no picture bound, no target for the marks: every card in the layer, the picture as without small cards.
//     b: a second particle draw in a frame: nothing of either lost, one log line. c: the game's bindings after each marking draw of 16 to 18 as before.
// --cards: 16 to 18 alone. --lit <folder>: the csos there in the place of the built ones; --wrong-slots: vfx01 asked at vfx00's slots (planted faults).
// --time: on the hardware GPU at 4K, the passes' time (median of 60 frames).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#ifdef PARTICLE_TEST_WH3
#include "src/games/twwarhammer3/vfx_particles.hpp"
#else
#include "src/games/twattila/effect_sheets.hpp"
#include "src/games/twattila/particle_layer.hpp"
#endif
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Particle history test";

using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;
using Matrix = std::array<std::array<float, 4>, 4>;  // m[row][column], column vectors: clip = m x position
namespace action = renodx::utils::command_action;
namespace frame_history = twattila::frame_history;
namespace particle_history = twattila::particle_history;
using DrawContext = action::CommandContext<action::DrawArguments>;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}
static size_t LogCount(const char* text) {
  const std::unique_lock lock(log_mutex);
  return std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11VertexShader> full_screen_vs;
static ComPtr<ID3D11PixelShader> copy_ps;

constexpr char FULL_SCREEN_VS[] = R"(
struct Out { float4 position : SV_Position; float4 colour : COLOR0; float2 uv : TEXCOORD0; };
Out main(uint id : SV_VertexID) {
  Out o;
  const float2 uv = float2((id << 1) & 2, id & 2);
  o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
  o.colour = 1;
  o.uv = uv;
  return o;
})";
constexpr char COPY_PS[] = R"(
Texture2D<float4> source : register(t0);
float4 main(float4 position : SV_Position) : SV_Target { return source.Load(int3(position.xy, 0)); })";

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("compile: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(1);
  }
  return code;
}
static ComPtr<ID3D11VertexShader> VertexShader(const char* source) {
  const auto code = Compile(source, "vs_5_0");
  ComPtr<ID3D11VertexShader> shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf())));
  return shader;
}
static ComPtr<ID3D11PixelShader> PixelShader(const char* source) {
  const auto code = Compile(source, "ps_5_0");
  ComPtr<ID3D11PixelShader> shader;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf())));
  return shader;
}

static void MakeDevice() {
  device.Reset();
  context.Reset();
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
  full_screen_vs = VertexShader(FULL_SCREEN_VS);
  copy_ps = PixelShader(COPY_PS);
}

// `shader` over `width` x `height` of `target` with `source` at t0, the state put back after.
static void DrawWith(ID3D11PixelShader* shader, ID3D11RenderTargetView* target, UINT width, UINT height, ID3D11ShaderResourceView* source) {
  const particle_history::DrawState kept(context.Get());
  context->OMSetRenderTargets(1, &target, nullptr);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
  context->OMSetDepthStencilState(nullptr, 0);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(full_screen_vs.Get(), nullptr, 0);
  context->GSSetShader(nullptr, nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, 1, &source);
  context->Draw(3, 0);
}

static D3D11_TEXTURE2D_DESC DescOf(ID3D11ShaderResourceView* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  resource.As(&texture);
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  return desc;
}

// Every texel of `view` as floats (through a copy into RGBA32F).
static std::vector<Float4> Read(ID3D11ShaderResourceView* view) {
  const D3D11_TEXTURE2D_DESC desc = DescOf(view);
  frame_history::Target target;
  REQUIRE(frame_history::MakeTarget(device.Get(), desc.Width, desc.Height, DXGI_FORMAT_R32G32B32A32_FLOAT, &target));
  DrawWith(copy_ps.Get(), target.rtv.Get(), desc.Width, desc.Height, view);
  D3D11_TEXTURE2D_DESC staging_desc = {};
  target.texture->GetDesc(&staging_desc);
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), target.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Float4> values(static_cast<size_t>(desc.Width) * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&values[static_cast<size_t>(y) * desc.Width], static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                desc.Width * sizeof(Float4));
  }
  context->Unmap(staging.Get(), 0);
  return values;
}

// A texture of `format` holding `values` (drawn from RGBA32F: the format's own rounding).
static frame_history::Target Upload(DXGI_FORMAT format, UINT width, UINT height, const std::vector<Float4>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data(), .SysMemPitch = width * static_cast<UINT>(sizeof(Float4))};
  ComPtr<ID3D11Texture2D> source;
  ComPtr<ID3D11ShaderResourceView> source_view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, source.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(source.Get(), nullptr, source_view.GetAddressOf())));
  frame_history::Target target;
  REQUIRE(frame_history::MakeTarget(device.Get(), width, height, format, &target));
  DrawWith(copy_ps.Get(), target.rtv.Get(), width, height, source_view.Get());
  return target;
}

static std::vector<Float4> Expand(const std::vector<float>& values) {
  std::vector<Float4> expanded(values.size());
  for (size_t index = 0; index < values.size(); ++index) expanded[index] = {values[index], 0.f, 0.f, 1.f};
  return expanded;
}

struct Depth {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> dsv;
  ComPtr<ID3D11ShaderResourceView> srv;
};
static Depth MakeDepth(UINT width, UINT height, const std::vector<float>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data(), .SysMemPitch = width * static_cast<UINT>(sizeof(float))};
  Depth depth;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, depth.texture.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                               .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth.texture.Get(), &dsv, depth.dsv.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(depth.texture.Get(), &srv, depth.srv.GetAddressOf())));
  return depth;
}

static ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT size) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
  return buffer;
}

// A structured buffer's UAV with a counter (the game's output-stage UAV in the tests), and its counter read back.
static ComPtr<ID3D11UnorderedAccessView> MakeCounted() {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = 64 * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                  .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf())));
  const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                 .Buffer = {.FirstElement = 0, .NumElements = 64, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
  ComPtr<ID3D11UnorderedAccessView> uav;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), &view, uav.GetAddressOf())));
  return uav;
}
static std::vector<uint8_t> ReadBuffer(ID3D11Buffer* buffer);
static uint32_t CounterOf(ID3D11UnorderedAccessView* uav) {
  const std::array<uint32_t, 4> nothing = {};
  const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = nothing.data()};
  ComPtr<ID3D11Buffer> count;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, count.GetAddressOf())));
  context->CopyStructureCount(count.Get(), 0, uav);
  const auto bytes = ReadBuffer(count.Get());
  uint32_t value = 0;
  std::memcpy(&value, bytes.data(), sizeof(value));
  return value;
}
// The output-stage UAV at `slot` now.
static ComPtr<ID3D11UnorderedAccessView> BoundOutputView(UINT slot) {
  ComPtr<ID3D11UnorderedAccessView> view;
  context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, slot, 1, view.GetAddressOf());
  return view;
}

static std::vector<uint8_t> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<uint8_t> bytes(desc.ByteWidth);
  std::memcpy(bytes.data(), mapped.pData, desc.ByteWidth);
  context->Unmap(staging.Get(), 0);
  return bytes;
}

// ---- The camera: at (x, 0, 0) looking down +z (x right, y up), 60 degrees high, near 0.5, far 2000 (depth 0 near, 1 far).
#ifdef PARTICLE_TEST_WH3
constexpr UINT CAMERA_ROWS = 48;
constexpr UINT VIEW_ROW = 2, PROJECTION_ROW = 6, VIEW_PROJECTION_ROW = 10, INV_VIEW_ROW = 18, INV_PROJECTION_ROW = 26;
constexpr UINT SCREEN_SIZE_ROW = 37, VIEWPORT_ROW = 39;
#else
constexpr UINT CAMERA_ROWS = 36;
constexpr UINT VIEW_ROW = 1, PROJECTION_ROW = 5, VIEW_PROJECTION_ROW = 9, INV_VIEW_ROW = 13, INV_PROJECTION_ROW = 17;
constexpr UINT SCREEN_SIZE_ROW = 27, VIEWPORT_ROW = 29, RENDER_TARGET_ROW = 30;
#endif
constexpr float NEAR_PLANE = 0.5f;
constexpr float FAR_PLANE = 2000.f;
constexpr float DEPTH_A = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr float DEPTH_B = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
static float TanHalf() { return std::tan(30.f * 3.14159265f / 180.f); }
static float DepthAt(float distance) { return DEPTH_A + DEPTH_B / distance; }

struct CameraSetup {
  float x = 0.f;
  float render_width = 0.f;
  float render_height = 0.f;
  float display_width = 0.f;
  float display_height = 0.f;
};

static std::vector<float> CameraValues(const CameraSetup& setup) {
  std::vector<float> values(CAMERA_ROWS * 4, 0.f);
  const float b = 1.f / TanHalf();
  const float a = b * setup.render_height / setup.render_width;
  const Matrix projection = {{{a, 0, 0, 0}, {0, b, 0, 0}, {0, 0, DEPTH_A, DEPTH_B}, {0, 0, 1, 0}}};
  const Matrix inverse_projection = {{{1 / a, 0, 0, 0}, {0, 1 / b, 0, 0}, {0, 0, 0, 1}, {0, 0, 1 / DEPTH_B, -DEPTH_A / DEPTH_B}}};
  const Matrix view = {{{1, 0, 0, -setup.x}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
  const Matrix inverse_view = {{{1, 0, 0, setup.x}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
  Matrix view_projection = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) view_projection[row][column] += projection[row][k] * view[k][column];
    }
  }
  const auto put = [&](UINT first, const Matrix& matrix) {
    for (UINT row = 0; row < 4; ++row) {
      for (UINT column = 0; column < 4; ++column) values[(first + row) * 4 + column] = matrix[row][column];
    }
  };
  values[0] = setup.x;
  put(VIEW_ROW, view);
  put(PROJECTION_ROW, projection);
  put(VIEW_PROJECTION_ROW, view_projection);
  put(INV_VIEW_ROW, inverse_view);
  put(INV_PROJECTION_ROW, inverse_projection);
  const auto size = [&](UINT row, float width, float height) {
    values[row * 4 + 0] = width;
    values[row * 4 + 1] = height;
    values[row * 4 + 2] = 1.f / width;
    values[row * 4 + 3] = 1.f / height;
  };
  size(SCREEN_SIZE_ROW, setup.display_width, setup.display_height);
  size(VIEWPORT_ROW, setup.render_width, setup.render_height);
#ifndef PARTICLE_TEST_WH3
  size(RENDER_TARGET_ROW, setup.display_width, setup.display_height);
#endif
  return values;
}

static ComPtr<ID3D11Buffer> MakeCamera(const CameraSetup& setup) {
  const auto values = CameraValues(setup);
  return MakeBuffer(values.data(), static_cast<UINT>(values.size() * sizeof(float)));
}
static void SetCamera(ID3D11Buffer* camera, const CameraSetup& setup) {
  const auto values = CameraValues(setup);
  context->UpdateSubresource(camera, 0, nullptr, values.data(), 0, 0);
}

// ---- The resolve on its own (particle_history::Resolve), a 64 x 32 layer of a 128 x 64 render.
constexpr UINT LAYER_WIDTH = 64;
constexpr UINT LAYER_HEIGHT = 32;
constexpr size_t LAYER_TEXELS = static_cast<size_t>(LAYER_WIDTH) * LAYER_HEIGHT;
struct LayerValue {
  float luminance = 0.f;
  float coverage = 0.f;
};
struct ResolveRig {
  particle_history::History history;
  ComPtr<ID3D11Buffer> camera = MakeCamera({.render_width = 128, .render_height = 64, .display_width = 128, .display_height = 64});
};
struct Resolved {
  std::vector<Float4> colour;
  std::vector<Float4> extra;
  std::vector<Float4> input;
  std::vector<Float4> input_optical_depth;
};

static Resolved ResolveFrame(ResolveRig* rig, const std::vector<LayerValue>& values, float camera_x, float wall, uint64_t frame, bool restart) {
  std::vector<Float4> colours(LAYER_TEXELS);
  std::vector<Float4> optical_depths(LAYER_TEXELS);
  for (size_t index = 0; index < LAYER_TEXELS; ++index) {
    const float luminance = values[index].luminance;
    const float coverage = values[index].coverage;
#ifdef PARTICLE_TEST_WH3
    colours[index] = {luminance, luminance, luminance, coverage};
    optical_depths[index] = {-std::log(1.f - coverage), 0.f, 0.f, 1.f};
#else
    colours[index] = {luminance, luminance, luminance, 1.f - coverage};
    optical_depths[index] = {0.f, 0.f, 0.f, 1.f};
#endif
  }
  const auto colour = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, LAYER_WIDTH, LAYER_HEIGHT, colours);
  const auto optical_depth = Upload(DXGI_FORMAT_R32_FLOAT, LAYER_WIDTH, LAYER_HEIGHT, optical_depths);
  const auto depth = Upload(DXGI_FORMAT_R32_FLOAT, LAYER_WIDTH, LAYER_HEIGHT, Expand(std::vector<float>(LAYER_TEXELS, DepthAt(wall))));
  SetCamera(rig->camera.Get(), {.x = camera_x, .render_width = 128, .render_height = 64, .display_width = 128, .display_height = 64});
#ifdef PARTICLE_TEST_WH3
  ID3D11ShaderResourceView* layer_optical_depth = optical_depth.srv.Get();
#else
  ID3D11ShaderResourceView* layer_optical_depth = nullptr;
#endif
  const auto smoothed = particle_history::Resolve(context.Get(),
                                                  {.colour = colour.srv.Get(),
                                                   .optical_depth = layer_optical_depth,
                                                   .depth = depth.srv.Get(),
                                                   .camera = rig->camera.Get(),
                                                   .viewport = {0.f, 0.f, static_cast<float>(LAYER_WIDTH), static_cast<float>(LAYER_HEIGHT), 0.f, 1.f}},
                                                  frame, restart, &rig->history);
  REQUIRE(smoothed[0] != nullptr && smoothed[1] != nullptr);
  return {Read(smoothed[0]), Read(smoothed[1]), Read(colour.srv.Get()), Read(optical_depth.srv.Get())};
}

static void TestResolve() {
  constexpr size_t ROW = 16 * LAYER_WIDTH;
  // 1. The flipping spark.
  {
    ResolveRig rig;
    std::array<std::vector<float>, 2> seen;
    for (uint64_t frame = 0; frame < 40; ++frame) {
      std::vector<LayerValue> values(LAYER_TEXELS);
      values[ROW + 20 + (frame & 1)] = {10.f, 0.5f};
      const auto out = ResolveFrame(&rig, values, 0.f, 20.f, frame, frame == 0);
      if (frame >= 32) {
        seen[0].push_back(out.colour[ROW + 20][0]);
        seen[1].push_back(out.colour[ROW + 21][0]);
      }
    }
    for (const auto& texel : seen) {
      const float mean = std::accumulate(texel.begin(), texel.end(), 0.f) / static_cast<float>(texel.size());
      const auto [lowest, highest] = std::ranges::minmax(texel);
      std::printf("1. flipping spark: mean %.4f (half the spark 5), spread %.1f%% of it\n", mean, 100.f * (highest - lowest) / mean);
      CHECK(highest - lowest <= 0.25f * mean);
      CHECK(std::abs(mean - 5.f) <= 0.25f);
    }
  }
  // 2. The moving spark.
  {
    ResolveRig rig;
    float least_there = 1e9f;
    float most_left = 0.f;
    for (uint64_t frame = 0; frame < 13; ++frame) {
      std::vector<LayerValue> values(LAYER_TEXELS);
      const size_t x = 6 + 4 * frame;
      values[ROW + x] = {10.f, 0.5f};
      const auto out = ResolveFrame(&rig, values, 0.f, 20.f, frame, frame == 0);
      if (frame >= 2) {
        least_there = std::min(least_there, out.colour[ROW + x][0]);
        most_left = std::max(most_left, out.colour[ROW + x - 4][0]);
      }
    }
    std::printf("2. moving spark (10): at least %.4f where it is, at most %.4f where it was\n", least_there, most_left);
    CHECK(least_there >= 9.f);
    CHECK(most_left <= 0.5f);
  }
  // 3. Panning: smoke fixed on the wall, its edge where it crosses half.
  {
    ResolveRig rig;
    const float a = (1.f / TanHalf()) * 64.f / 128.f;
    const float texel_metres = 2.f * (2.f / 128.f) * 20.f / a;
    const auto crossing = [&](const std::vector<Float4>& image) {
      for (UINT x = 0; x + 1 < LAYER_WIDTH; ++x) {
        const float left = image[ROW + x][0];
        const float right = image[ROW + x + 1][0];
        if (left < 2.f && right >= 2.f) return static_cast<float>(x) + (2.f - left) / (right - left);
      }
      return -1.f;
    };
    float worst = 0.f;
    for (uint64_t frame = 0; frame < 31; ++frame) {
      const float camera_x = static_cast<float>(frame) * 0.37f * texel_metres;
      std::vector<LayerValue> values(LAYER_TEXELS);
      for (UINT y = 0; y < LAYER_HEIGHT; ++y) {
        for (UINT x = 0; x < LAYER_WIDTH; ++x) {
          const float ndc_x = static_cast<float>(2 * x + 1) / 128.f * 2.f - 1.f;
          const float world_x = ndc_x * 20.f / a + camera_x;
          const float smoke = 1.f / (1.f + std::exp(-world_x / (1.5f * texel_metres)));
          values[static_cast<size_t>(y) * LAYER_WIDTH + x] = {4.f * smoke, 0.6f * smoke};
        }
      }
      const auto out = ResolveFrame(&rig, values, camera_x, 20.f, frame, frame == 0);
      if (frame >= 10) {
        const float now = crossing(out.input);
        const float shown = crossing(out.colour);
        CHECK(now >= 0.f && shown >= 0.f);
        worst = std::max(worst, std::abs(shown - now));
      }
    }
    std::printf("3. panning smoke (0.37 texels a frame): edge at most %.3f texels from this frame's\n", worst);
    CHECK(worst < 0.5f);
  }
  // 4. This frame's layer alone, to the bit; the control keeps some of the last frames.
  {
    std::mt19937 random(11);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    std::vector<LayerValue> before(LAYER_TEXELS);
    for (auto& value : before) value = {4.f * unit(random), 0.8f * unit(random)};
    std::vector<LayerValue> after = before;
    for (auto& value : after) value.luminance *= 1.1f;
    struct Case {
      const char* name;
      float camera_x;
      float wall;
      uint64_t frame;
      bool restart;
      bool alone;
    };
    for (const Case& test : {Case{"100 m jump", 100.f, 20.f, 10, false, true}, Case{"20 m, all off screen", 20.f, 5.f, 10, false, true},
                             Case{"a frame left out", 0.f, 20.f, 11, false, true}, Case{"restart", 0.f, 20.f, 10, true, true},
                             Case{"control", 0.f, 20.f, 10, false, false}}) {
      ResolveRig rig;
      for (uint64_t frame = 0; frame < 10; ++frame) ResolveFrame(&rig, before, 0.f, test.wall, frame, frame == 0);
      const auto out = ResolveFrame(&rig, after, test.camera_x, test.wall, test.frame, test.restart);
      size_t same = 0;
      for (size_t index = 0; index < LAYER_TEXELS; ++index) {
        bool equal = std::memcmp(&out.colour[index], &out.input[index], sizeof(Float4)) == 0;
#ifdef PARTICLE_TEST_WH3
        equal = equal && out.extra[index][0] == out.input_optical_depth[index][0];
#endif
        equal = equal && out.extra[index][1] == 1.f;
        same += equal ? 1 : 0;
      }
      std::printf("4. %s: %zu of %zu texels this frame's to the bit\n", test.name, same, LAYER_TEXELS);
      CHECK(test.alone ? (same == LAYER_TEXELS) : (same < LAYER_TEXELS / 2));
    }
  }
}

#ifdef PARTICLE_TEST_WH3
// ---- Warhammer III: the composite through vfx_particles.hpp's callbacks.
namespace vfx = twwarhammer3::vfx_particles;
using IndirectContext = action::CommandContext<action::IndirectArguments>;

// 12.
static void TestHeldDraw() {
  vfx::internal::BindDevice(device.Get());
  frame_history::Target sharp_target;
  frame_history::Target half_target;
  REQUIRE(frame_history::MakeTarget(device.Get(), 128, 64, DXGI_FORMAT_R16G16B16A16_FLOAT, &sharp_target));
  REQUIRE(frame_history::MakeTarget(device.Get(), 64, 32, DXGI_FORMAT_R16G16B16A16_FLOAT, &half_target));
  constexpr std::array<uint32_t, 8> NOTHING = {};
  const D3D11_SUBRESOURCE_DATA zeros = {.pSysMem = NOTHING.data()};
  const D3D11_BUFFER_DESC params_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC arguments_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS};
  ComPtr<ID3D11Buffer> params;
  ComPtr<ID3D11Buffer> arguments_buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&params_desc, &zeros, params.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateBuffer(&arguments_desc, &zeros, arguments_buffer.GetAddressOf())));
  const action::IndirectArguments arguments = {.buffer = {reinterpret_cast<uint64_t>(arguments_buffer.Get())}, .draw_count = 1};
  vfx::internal::HeldDraw held;
  const auto draw = [&](const frame_history::Target& target) {
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    context->VSSetConstantBuffers(7, 1, params.GetAddressOf());
    return vfx::internal::HoldOrReplay(arguments, context.Get(), &held);
  };
  // Per frame: does the game draw a half layer, is the sharp draw held.
  constexpr std::array<std::pair<bool, bool>, 7> FRAMES = {{{true, false}, {true, true}, {false, true}, {false, false}, {false, false}, {true, false}, {true, true}}};
  for (size_t frame = 0; frame < FRAMES.size(); ++frame) {
    const auto& [half_layer, wanted] = FRAMES[frame];
    const bool waits = draw(sharp_target);
    std::printf("12. frame %zu, %s half layer: the sharp draw waits %d (want %d)\n", frame + 1, (half_layer ? "with a" : "without a"), waits ? 1 : 0, wanted ? 1 : 0);
    CHECK(waits == wanted);
    if (half_layer) CHECK(!draw(half_target) && !held.arguments);
  }
  context->ClearState();
}

struct CompositeInputs {
  UINT width = 64;
  UINT height = 48;
  std::vector<float> full_depth;
  std::vector<float> half_depth;
  std::vector<Float4> full_optical_depth;  // the sharp layer's with the half one's added by nearest (A759AD5D)
  std::vector<Float4> full_colour;
  std::vector<Float4> half_colour;
  std::vector<Float4> ui_full;
  std::vector<Float4> ui_half;
  std::vector<Float4> half_optical_depth;
};
// The inputs as the game's textures.
struct CompositeTextures {
  UINT width = 0;
  UINT height = 0;
  Depth full_depth;  // the game's depth buffer
  frame_history::Target half_depth;
  frame_history::Target full_optical_depth;
  frame_history::Target half_optical_depth;
  frame_history::Target full_colour;
  frame_history::Target half_colour;
  frame_history::Target ui_full;
  frame_history::Target ui_half;
};
static CompositeTextures UploadComposite(const CompositeInputs& in) {
  const UINT half_width = in.width / 2;
  const UINT half_height = in.height / 2;
  return {.width = in.width,
          .height = in.height,
          .full_depth = MakeDepth(in.width, in.height, in.full_depth),
          .half_depth = Upload(DXGI_FORMAT_R32_FLOAT, half_width, half_height, Expand(in.half_depth)),
          .full_optical_depth = Upload(DXGI_FORMAT_R32_FLOAT, in.width, in.height, in.full_optical_depth),
          .half_optical_depth = Upload(DXGI_FORMAT_R32_FLOAT, half_width, half_height, in.half_optical_depth),
          .full_colour = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, in.width, in.height, in.full_colour),
          .half_colour = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, half_width, half_height, in.half_colour),
          .ui_full = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, in.width, in.height, in.ui_full),
          .ui_half = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, half_width, half_height, in.ui_half)};
}

struct CompositeOutputs {
  std::vector<Float4> o0;
  std::vector<Float4> o1;
  bool replaced = false;
};
struct CompositeRig {
  mock::Device owner;
  mock::CommandList commands;
  ComPtr<ID3D11PixelShader> game_shader;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11DepthStencilState> no_depth;
};

struct GpuTimer;
static void Stamp(GpuTimer* timer, size_t index);

static CompositeOutputs RunComposite(CompositeRig* rig, bool smoothing, const CompositeTextures& in, bool read = true, GpuTimer* timer = nullptr,
                                     ID3D11DepthStencilView* depth_target = nullptr) {
  const UINT half_width = in.width / 2;
  const UINT half_height = in.height / 2;
  frame_history::Target o0;
  frame_history::Target o1;
  REQUIRE(frame_history::MakeTarget(device.Get(), in.width, in.height, DXGI_FORMAT_R32G32B32A32_FLOAT, &o0));
  REQUIRE(frame_history::MakeTarget(device.Get(), in.width, in.height, DXGI_FORMAT_R32G32B32A32_FLOAT, &o1));

  vfx::smoothing_row = smoothing ? 1.f : 0.f;
  vfx::OnPresent();
  // The two layers' moments draws (the sharp one's depth at full size, the half one's), then the moments' combine.
  IndirectContext moments;
  moments.cmd_list = &rig->commands;
  moments.matched_shader_hash = 0x713B947E;
  moments.arguments.draw_count = 1;
  const D3D11_VIEWPORT full_viewport = {0.f, 0.f, static_cast<float>(in.width), static_cast<float>(in.height), 0.f, 1.f};
  const D3D11_VIEWPORT half_viewport = {0.f, 0.f, static_cast<float>(half_width), static_cast<float>(half_height), 0.f, 1.f};
  for (const auto& [depth, viewport] : {std::pair{in.full_depth.srv.Get(), full_viewport}, std::pair{in.half_depth.srv.Get(), half_viewport}}) {
    context->PSSetShaderResources(4, 1, &depth);
    context->RSSetViewports(1, &viewport);
    const auto result = vfx::internal::OnParticleDraw(moments);
    CHECK(result.finalize_callback == nullptr && result.post_callback == nullptr && !result.bypass);
  }
  CHECK(vfx::internal::smoothing.layer_count == ((smoothing || vfx::edges_row != 0.f) ? 2u : 0u));
  DrawContext combine;
  combine.cmd_list = &rig->commands;
  combine.matched_shader_hash = 0xA759AD5D;
  context->PSSetShaderResources(0, 1, in.half_optical_depth.srv.GetAddressOf());
  CHECK(vfx::internal::OnMomentsCombine(combine).finalize_callback == nullptr);

  // The game's composite.
  const std::array<ID3D11RenderTargetView*, 2> targets = {o0.rtv.Get(), o1.rtv.Get()};
  context->OMSetRenderTargets(2, targets.data(), depth_target);
  context->RSSetViewports(1, &full_viewport);
  context->RSSetState(nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
  context->OMSetDepthStencilState(rig->no_depth.Get(), 0);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(full_screen_vs.Get(), nullptr, 0);
  context->PSSetShader(rig->game_shader.Get(), nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 5> views = {in.full_optical_depth.srv.Get(), in.full_colour.srv.Get(), in.half_colour.srv.Get(),
                                                          in.ui_full.srv.Get(), in.ui_half.srv.Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetSamplers(0, 1, rig->sampler.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, rig->camera.GetAddressOf());
  DrawContext composite;
  composite.cmd_list = &rig->commands;
  composite.matched_shader_hash = 0x43606BB8;
  Stamp(timer, 0);
  const auto result = vfx::internal::OnComposite(composite);
  Stamp(timer, 1);
  ComPtr<ID3D11PixelShader> bound;
  context->PSGetShader(bound.GetAddressOf(), nullptr, nullptr);
  const bool replaced = result.finalize_callback != nullptr;
  CHECK(replaced == (bound.Get() != rig->game_shader.Get()));
  context->Draw(3, 0);
  Stamp(timer, 2);
  if (result.finalize_callback != nullptr) result.finalize_callback(composite, nullptr);
  // All as the game set it.
  bound.Reset();
  context->PSGetShader(bound.GetAddressOf(), nullptr, nullptr);
  CHECK(bound.Get() == rig->game_shader.Get());
  std::array<ID3D11ShaderResourceView*, particle_history::VIEW_COUNT> ours = {};
  context->PSGetShaderResources(particle_history::VIEWS_SLOT, particle_history::VIEW_COUNT, ours.data());
  std::array<ID3D11Buffer*, particle_history::CONSTANTS_COUNT> constants = {};
  context->PSGetConstantBuffers(particle_history::CONSTANTS_SLOT, particle_history::CONSTANTS_COUNT, constants.data());
  CHECK(std::ranges::all_of(ours, [](auto* view) { return view == nullptr; }));
  CHECK(std::ranges::all_of(constants, [](auto* buffer) { return buffer == nullptr; }));
  const std::array<ID3D11ShaderResourceView*, 5> none = {};
  context->PSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
  if (!read) return {.replaced = replaced};
  return {Read(o0.srv.Get()), Read(o1.srv.Get()), replaced};
}

static CompositeRig MakeCompositeRig(const char* dump, UINT width, UINT height) {
  CompositeRig rig;
  rig.owner.native = device;
  rig.commands.owner = &rig.owner;
  rig.commands.native = context;
  std::ifstream file(std::string(dump) + "\\0x43606BB8.ps_5_0.cso", std::ios::binary);
  const std::vector<uint8_t> code{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  REQUIRE(!code.empty());
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, rig.game_shader.GetAddressOf())));
  const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, rig.sampler.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_DESC no_depth = {};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&no_depth, rig.no_depth.GetAddressOf())));
  rig.camera = MakeCamera({.render_width = static_cast<float>(width), .render_height = static_cast<float>(height),
                           .display_width = static_cast<float>(width), .display_height = static_cast<float>(height)});
  return rig;
}

static CompositeInputs RandomInputs(UINT width, UINT height, float distance, uint32_t seed) {
  std::mt19937 random(seed);
  // On a 1/64 lattice: every 2- and 4-texel mean the texture filter takes at a pixel's corner is an exact fp16 value,
  // so any filter (NVIDIA's rounds bilinear R16G16B16A16_FLOAT results to about fp16) gives the exact mean. So every
  // scale below is an integer or a power of 2 (it keeps the values dyadic, the means exact in fp16): UI alpha 0.25,
  // not 0.3.
  std::uniform_int_distribution<int> steps(0, 64);
  const auto unit = [&steps](std::mt19937& engine) { return static_cast<float>(steps(engine)) / 64.f; };
  const size_t full = static_cast<size_t>(width) * height;
  const size_t half = full / 4;
  CompositeInputs in = {.width = width, .height = height};
  in.full_depth.assign(full, DepthAt(distance));
  in.half_depth.assign(half, DepthAt(distance));
  in.half_optical_depth.assign(half, {0.35f, 0.f, 0.f, 1.f});
  for (size_t index = 0; index < full; ++index) {
    in.full_optical_depth.push_back({2.f * unit(random) + 0.35f, 0.f, 0.f, 1.f});
    in.full_colour.push_back({2.f * unit(random), 2.f * unit(random), 2.f * unit(random), unit(random)});
    in.ui_full.push_back({0.5f * unit(random), 0.5f * unit(random), 0.5f * unit(random), 0.25f * unit(random)});
  }
  for (size_t index = 0; index < half; ++index) {
    in.half_colour.push_back({3.f * unit(random), 3.f * unit(random), 3.f * unit(random), unit(random)});
    in.ui_half.push_back({0.5f * unit(random), 0.5f * unit(random), 0.5f * unit(random), 0.25f * unit(random)});
  }
  return in;
}

static void TestComposite(const char* dump) {
  constexpr UINT WIDTH = 64;
  constexpr UINT HEIGHT = 48;
  auto rig = MakeCompositeRig(dump, WIDTH, HEIGHT);
  // 5. Flat depth, the first frame, a uniform half zeroth moment.
  {
    const auto in = UploadComposite(RandomInputs(WIDTH, HEIGHT, 30.f, 5));
    const auto game = RunComposite(&rig, false, in);
    const auto ours = RunComposite(&rig, true, in);
    // Particle Edges by Depth alone: the same composite over the half layer as drawn.
    vfx::edges_row = 1.f;
    const auto edges = RunComposite(&rig, false, in);
    vfx::edges_row = 0.f;
    CHECK(!game.replaced && ours.replaced && edges.replaced);
    const auto worst_of = [&game](const CompositeOutputs& outputs) {
      float worst = 0.f;
      for (size_t index = 0; index < game.o0.size(); ++index) {
        for (int channel = 0; channel < 4; ++channel) {
          for (const auto* pair : {&game.o0, &game.o1}) {
            const auto& mine = (pair == &game.o0) ? outputs.o0 : outputs.o1;
            const float expected = (*pair)[index][channel];
            worst = std::max(worst, std::abs(mine[index][channel] - expected) / std::max(std::abs(expected), 1e-3f));
          }
        }
      }
      return worst;
    };
    const float worst = worst_of(ours);
    const float worst_edges = worst_of(edges);
    std::printf("5. composite, flat depth, first frame: ours from the game's at most %.2e (relative); Particle Edges by Depth %.2e\n",
                worst, worst_edges);
    CHECK(worst <= 1e-5f && worst_edges <= 1e-5f);
  }
  // 6. A near box (10 m, pixels x >= 33, rows 8-39) in front of smoke (30 m) the game drew into the half layer behind it.
  {
    const size_t full = static_cast<size_t>(WIDTH) * HEIGHT;
    CompositeInputs in = {.width = WIDTH, .height = HEIGHT};
    in.full_depth.resize(full);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) in.full_depth[y * WIDTH + x] = DepthAt((x >= 33 && y >= 8 && y < 40) ? 10.f : 50.f);
    }
    const float far_depth = DepthAt(50.f);
    for (UINT y = 0; y < HEIGHT / 2; ++y) {
      for (UINT x = 0; x < WIDTH / 2; ++x) {
        float farthest = 0.f;
        for (UINT tap = 0; tap < 4; ++tap) farthest = std::max(farthest, in.full_depth[(2 * y + (tap >> 1)) * WIDTH + 2 * x + (tap & 1)]);
        in.half_depth.push_back(farthest);
        const bool smoke = x >= 8 && x < 28 && y >= 6 && y < 20 && farthest == far_depth;
        in.half_colour.push_back(smoke ? Float4{1.5f, 1.2f, 0.9f, 0.8f} : Float4{});
        in.half_optical_depth.push_back({smoke ? 0.6f : 0.f, 0.f, 0.f, 1.f});
      }
    }
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) in.full_optical_depth.push_back(in.half_optical_depth[(y / 2) * (WIDTH / 2) + x / 2]);
    }
    in.full_colour.assign(full, {});
    in.ui_full.assign(full, {});
    in.ui_half.assign(full / 4, {});
    const auto textures = UploadComposite(in);
    const auto game = RunComposite(&rig, false, textures);
    const auto ours = RunComposite(&rig, true, textures);
    vfx::edges_row = 1.f;
    const auto edges = RunComposite(&rig, false, textures);
    vfx::edges_row = 0.f;
    // Of a composite of ours: on the box its most light and least transmittance, away from the edge its largest difference from
    // the game's; the game's own next to the edge, and the smoke's light.
    struct BoxEdge {
      float box_light = 0.f;
      float box_transmittance = 1.f;
      float smoke_difference = 0.f;
    };
    float game_box_light = 1e9f;
    float game_box_transmittance = 0.f;
    float smoke_light = 0.f;
    const auto box_edge = [&](const CompositeOutputs& mine) {
      BoxEdge edge;
      for (UINT y = 14; y < 38; ++y) {
        for (UINT x = 18; x < 44; ++x) {
          const size_t index = y * WIDTH + x;
          if (x >= 33) {
            edge.box_light = std::max({edge.box_light, mine.o0[index][0], mine.o0[index][1], mine.o0[index][2]});
            edge.box_transmittance = std::min(edge.box_transmittance, mine.o0[index][3]);
            if (x <= 34) {
              game_box_light = std::min(game_box_light, game.o0[index][0]);
              game_box_transmittance = std::max(game_box_transmittance, game.o0[index][3]);
            }
          } else {
            smoke_light = std::max(smoke_light, game.o0[index][0]);
            for (int channel = 0; channel < 4; ++channel) {
              edge.smoke_difference = std::max(edge.smoke_difference, std::abs(mine.o0[index][channel] - game.o0[index][channel]));
            }
          }
        }
      }
      return edge;
    };
    const BoxEdge smoothed = box_edge(ours);
    const BoxEdge by_depth = box_edge(edges);
    // The smoke's share on the box: of its optical depth (0.6) and of its light.
    const float optical_share = -std::log(smoothed.box_transmittance) / 0.6f;
    const float light_share = smoothed.box_light / smoke_light;
    const float edges_optical_share = -std::log(by_depth.box_transmittance) / 0.6f;
    const float edges_light_share = by_depth.box_light / smoke_light;
    std::printf("6. box edge: on the box ours %.2f%% of the smoke's optical depth and %.2f%% of its light; the game's next to the edge "
                "lets through %.3f and lights %.3f; smoke away from the edge ours from the game's %.2e\n",
                100.f * optical_share, 100.f * light_share, game_box_transmittance, game_box_light, smoothed.smoke_difference);
    std::printf("6. Particle Edges by Depth: on the box %.2f%% of the smoke's optical depth and %.2f%% of its light; away from the edge "
                "from the game's %.2e\n",
                100.f * edges_optical_share, 100.f * edges_light_share, by_depth.smoke_difference);
    CHECK(optical_share <= 0.01f && light_share <= 0.01f);
    CHECK(edges_optical_share <= 0.01f && edges_light_share <= 0.01f);
    CHECK(game_box_transmittance <= 0.8f && game_box_light >= 0.2f);
    CHECK(smoothed.smoke_difference <= 1e-4f && by_depth.smoke_difference <= 1e-4f);
  }
  // 7. Rows off (checked in RunComposite): the game's shader stays; nothing captured.
  {
    const auto in = UploadComposite(RandomInputs(WIDTH, HEIGHT, 30.f, 7));
    const auto game = RunComposite(&rig, false, in);
    CHECK(!game.replaced && vfx::internal::smoothing.layer_count == 0 && !vfx::internal::smoothing.half_optical_depth);
    std::printf("7. rows off: the game's composite, nothing captured\n");
    // The composite's depth target on the depth buffer the upsample reads: writable, the game's composite; read-only, ours.
    const auto clash = RunComposite(&rig, true, in, false, nullptr, in.full_depth.dsv.Get());
    const auto again = RunComposite(&rig, true, in, false, nullptr, in.full_depth.dsv.Get());
    const D3D11_DEPTH_STENCIL_VIEW_DESC read_only_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                                          .Flags = D3D11_DSV_READ_ONLY_DEPTH};
    ComPtr<ID3D11DepthStencilView> read_only;
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(in.full_depth.texture.Get(), &read_only_desc, read_only.GetAddressOf())));
    const auto shared = RunComposite(&rig, true, in, false, nullptr, read_only.Get());
    const size_t clash_lines = LogCount("the composite's depth target is a depth it reads");
    std::printf("7. depth target on the depth it reads: writable %s / %s, read-only %s; %zu log line\n", clash.replaced ? "ours" : "the game's",
                again.replaced ? "ours" : "the game's", shared.replaced ? "ours" : "the game's", clash_lines);
    CHECK(!clash.replaced && !again.replaced && shared.replaced && clash_lines == 1);
  }
  CHECK(LogCount("Smooth Half-Size Particles: the first composite smoothed") == 1);
  CHECK(LogCount("Particle Edges by Depth: the first composite by depth") == 1);
}
#else
// ---- Attila: particle_layer.hpp's callbacks.
namespace layer = twattila::particle_layer;

constexpr char QUAD_VS[] = R"(
cbuffer quad : register(b2) { float4 rect; float4 colour; };
float4 main(uint id : SV_VertexID) : SV_Position { return float4(lerp(rect.xy, rect.zw, float2(id & 1, id >> 1)), 0.3, 1); })";
constexpr char QUAD_PS[] = R"(
cbuffer quad : register(b2) { float4 rect; float4 colour; };
float4 main(float4 position : SV_Position) : SV_Target { return colour; })";
// Its colour from what another hook binds for the draw (b10, Smoke Light's), black without it.
constexpr char HOOKED_PS[] = R"(
cbuffer quad : register(b2) { float4 rect; float4 colour; };
cbuffer hooked : register(b10) { float4 light; };
float4 main(float4 position : SV_Position) : SV_Target { return colour * light; })";
// Its brightness a number of the picture lists' (b7), black without them.
constexpr char LISTED_PS[] = R"(
cbuffer quad : register(b2) { float4 rect; float4 colour; };
cbuffer sheets : register(b7) { uint4 sparks[16]; uint4 haze[16]; };
float4 main(float4 position : SV_Position) : SV_Target { return colour * float4((0.25 * sparks[0].x).xxx, 1); })";
constexpr char GRADIENT_PS[] = R"(
float4 main(float4 position : SV_Position) : SV_Target { return float4(0.2 + position.x / 64, 0.5, 1.0 - position.y / 48, 1); })";

// ---- Part 15: effect_sheets.hpp, the lists of the lit particles' pictures at b7.
namespace sheets = twattila::effect_sheets;

// A lit particle pixel shader as the add-ons name it (rt_core.hpp SmokePixelShader): its hash, the slot of its texture array.
struct LitShader {
  uint32_t hash = 0;
  UINT diffuse = 4;
};
constexpr LitShader LIT_SHADER = {.hash = 0xACE33D5D};
constexpr LitShader LIT_SHADER_NO_SHADOWS = {.hash = 0xF9D9D3FB, .diffuse = 3};
static bool sliders_apart = true;

// Which slices of an array hold the sparks' sheet, which the haze's.
struct SheetOrder {
  std::vector<UINT> sparks;
  std::vector<UINT> haze;
};
constexpr UINT PICTURES = 25;
constexpr UINT PICTURE_LEVELS = 7;  // 64 x 64

// 25 pictures of noise in every level, the two sheets' five alphas in the level 16 x 16 of `order`'s; null: all zero.
static ComPtr<ID3D11Texture2D> MakePictures(const SheetOrder* order) {
  std::mt19937 noise(15);
  std::vector<std::vector<uint32_t>> texels(PICTURES * PICTURE_LEVELS);
  std::vector<D3D11_SUBRESOURCE_DATA> data(texels.size());
  for (size_t index = 0; index < texels.size(); ++index) {
    const UINT width = 64u >> (index % PICTURE_LEVELS);
    texels[index].resize(static_cast<size_t>(width) * width);
    if (order != nullptr) std::ranges::generate(texels[index], [&] { return static_cast<uint32_t>(noise()); });
    data[index] = {.pSysMem = texels[index].data(), .SysMemPitch = width * 4};
  }
  const auto place = [&](const std::vector<UINT>& slices, const std::array<std::array<uint32_t, 3>, 5>& key) {
    for (const UINT slice : slices) {
      for (const auto& [x, y, alpha] : key) {
        uint32_t& texel = texels[slice * PICTURE_LEVELS + 2][y * 16 + x];
        texel = (texel & 0x00FFFFFFu) | (alpha << 24u);
      }
    }
  };
  if (order != nullptr) {
    place(order->sparks, {{{8, 8, 65}, {12, 6, 0}, {9, 8, 76}, {8, 9, 65}, {4, 5, 0}}});
    place(order->haze, {{{3, 3, 52}, {7, 3, 0}, {4, 3, 52}, {6, 9, 0}, {12, 4, 58}}});
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = PICTURE_LEVELS, .ArraySize = PICTURES, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf())));
  return texture;
}
// The pictures from `first` on.
static ComPtr<ID3D11ShaderResourceView> PicturesView(ID3D11Texture2D* texture, UINT first = 0) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                                .Texture2DArray = {.MipLevels = PICTURE_LEVELS, .FirstArraySlice = first, .ArraySize = PICTURES - first}};
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture, &desc, view.GetAddressOf())));
  return view;
}

struct Particle {
  std::array<int, 4> rect;  // render pixels: left, top, right, bottom (exclusive)
  Float4 colour;
  D3D11_BLEND source;
  D3D11_BLEND destination;
  D3D11_BLEND_OP operation = D3D11_BLEND_OP_ADD;
  UINT8 mask = D3D11_COLOR_WRITE_ENABLE_ALL;
};

static ComPtr<ID3D11Buffer> BoundPixelConstants(UINT slot) {
  ComPtr<ID3D11Buffer> buffer;
  context->PSGetConstantBuffers(slot, 1, buffer.GetAddressOf());
  return buffer;
}

struct AttilaRig {
  mock::Device owner;
  mock::CommandList commands;
  mock::Swapchain swapchain;
  UINT display_width = 64;
  UINT display_height = 48;
  D3D11_VIEWPORT viewport = {};
  frame_history::Target light;
  Depth scene;
  std::vector<float> camera_values;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> sentinel;
  ComPtr<ID3D11Buffer> quad;
  ComPtr<ID3D11VertexShader> quad_vs;
  ComPtr<ID3D11PixelShader> quad_ps;
  ComPtr<ID3D11PixelShader> gradient_ps;
  ComPtr<ID3D11DepthStencilState> depth_test;
  ComPtr<ID3D11UnorderedAccessView> output_view;  // bound at the output stage's slot 1 with the particles when set
  // A second hook, on the pixel shader (so after the layer's): `hooked_light` at b10 for the draw, taken away in its post callback.
  // LISTS: that hook is effect_sheets.hpp's, over `pictures`; LISTS_GONE_FIRST: finalized before the layer's post callback.
  enum class Hook : uint8_t { NONE, LIGHT, LIGHT_GONE_FIRST, BYPASS, LISTS, LISTS_GONE_FIRST };
  Hook hook = Hook::NONE;
  ComPtr<ID3D11Buffer> hooked_light;
  ComPtr<ID3D11ShaderResourceView> pictures;
};

static AttilaRig MakeAttilaRig(UINT display_width, UINT display_height, UINT render_width, UINT render_height, const std::vector<float>& depth) {
  AttilaRig rig;
  rig.owner.native = device;
  rig.commands.owner = &rig.owner;
  rig.commands.native = context;
  rig.swapchain.owner = &rig.owner;
  rig.owner.back_buffer.type = reshade::api::resource_type::texture_2d;
  rig.owner.back_buffer.texture.width = display_width;
  rig.owner.back_buffer.texture.height = display_height;
  rig.display_width = display_width;
  rig.display_height = display_height;
  rig.viewport = {0.f, 0.f, static_cast<float>(render_width), static_cast<float>(render_height), 0.f, 1.f};
  REQUIRE(frame_history::MakeTarget(device.Get(), display_width, display_height, DXGI_FORMAT_R11G11B10_FLOAT, &rig.light));
  rig.scene = MakeDepth(display_width, display_height, depth);
  rig.camera_values = CameraValues({.render_width = static_cast<float>(render_width), .render_height = static_cast<float>(render_height),
                                    .display_width = static_cast<float>(display_width), .display_height = static_cast<float>(display_height)});
  rig.camera = MakeBuffer(rig.camera_values.data(), static_cast<UINT>(rig.camera_values.size() * sizeof(float)));
  const std::array<float, 8> nothing = {};
  rig.sentinel = MakeBuffer(nothing.data(), sizeof(nothing));
  rig.quad = MakeBuffer(nothing.data(), sizeof(nothing));
  rig.quad_vs = VertexShader(QUAD_VS);
  rig.quad_ps = PixelShader(QUAD_PS);
  rig.gradient_ps = PixelShader(GRADIENT_PS);
  const D3D11_DEPTH_STENCIL_DESC depth_test = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_LESS};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&depth_test, rig.depth_test.GetAddressOf())));
  return rig;
}

struct GpuTimer;
static void Stamp(GpuTimer* timer, size_t index);

// The game's state after a particle draw's callbacks, as it set it.
static void CheckGameState(const AttilaRig& rig, ID3D11BlendState* blend) {
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;
  context->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
  ComPtr<ID3D11BlendState> bound_blend;
  context->OMGetBlendState(bound_blend.GetAddressOf(), nullptr, nullptr);
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  context->RSGetViewports(&count, &viewport);
  std::array<ComPtr<ID3D11Buffer>, 4> buffers;
  context->VSGetConstantBuffers(0, 1, buffers[0].GetAddressOf());
  context->GSGetConstantBuffers(0, 1, buffers[1].GetAddressOf());
  context->PSGetConstantBuffers(0, 1, buffers[2].GetAddressOf());
  context->PSGetConstantBuffers(particle_history::CONSTANTS_SLOT, 1, buffers[3].GetAddressOf());
  CHECK(target.Get() == rig.light.rtv.Get() && depth.Get() == rig.scene.dsv.Get() && bound_blend.Get() == blend);
  CHECK(BoundOutputView(1).Get() == rig.output_view.Get());
  CHECK(count == 1 && std::memcmp(&viewport, &rig.viewport, sizeof(viewport)) == 0);
  CHECK(buffers[0].Get() == rig.camera.Get() && buffers[1].Get() == rig.camera.Get() && buffers[2].Get() == rig.camera.Get()
        && buffers[3].Get() == rig.sentinel.Get());
}

// The particles as the game draws them (each through particle_layer.hpp's callback): whether each went into the layer.
static std::vector<bool> DrawParticles(AttilaRig* rig, std::span<const Particle> particles, GpuTimer* timer = nullptr) {
  std::vector<bool> layered;
  for (const Particle& particle : particles) {
    D3D11_BLEND_DESC blend_desc = {};
    blend_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = particle.source, .DestBlend = particle.destination, .BlendOp = particle.operation,
                                  .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                  .RenderTargetWriteMask = particle.mask};
    ComPtr<ID3D11BlendState> blend;
    REQUIRE(SUCCEEDED(device->CreateBlendState(&blend_desc, blend.GetAddressOf())));
    const float width = rig->viewport.Width;
    const float height = rig->viewport.Height;
    const std::array<float, 8> quad = {static_cast<float>(particle.rect[0]) / width * 2.f - 1.f, 1.f - static_cast<float>(particle.rect[1]) / height * 2.f,
                                       static_cast<float>(particle.rect[2]) / width * 2.f - 1.f, 1.f - static_cast<float>(particle.rect[3]) / height * 2.f,
                                       particle.colour[0], particle.colour[1], particle.colour[2], particle.colour[3]};
    context->UpdateSubresource(rig->quad.Get(), 0, nullptr, quad.data(), 0, 0);
    const UINT keep_count = UINT_MAX;
    context->OMSetRenderTargetsAndUnorderedAccessViews(1, rig->light.rtv.GetAddressOf(), rig->scene.dsv.Get(), 1, rig->output_view ? 1 : 0,
                                                       rig->output_view.GetAddressOf(), &keep_count);
    context->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFFu);
    context->OMSetDepthStencilState(rig->depth_test.Get(), 0);
    context->RSSetViewports(1, &rig->viewport);
    context->RSSetState(nullptr);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context->VSSetShader(rig->quad_vs.Get(), nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->PSSetShader(rig->quad_ps.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, rig->camera.GetAddressOf());
    context->GSSetConstantBuffers(0, 1, rig->camera.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, rig->camera.GetAddressOf());
    context->VSSetConstantBuffers(2, 1, rig->quad.GetAddressOf());
    context->PSSetConstantBuffers(2, 1, rig->quad.GetAddressOf());
    context->PSSetConstantBuffers(particle_history::CONSTANTS_SLOT, 1, rig->sentinel.GetAddressOf());
    DrawContext command;
    command.cmd_list = &rig->commands;
    command.matched_shader_hash = 0xA7F257B5;
    command.arguments = {.vertex_count = 4, .instance_count = 1};
    if (layered.empty()) Stamp(timer, 0);
    const auto result = layer::internal::OnParticleDraw(command);
    if (layered.empty()) Stamp(timer, 1);
    // command_action.hpp: every post callback in the hooks' order, then the finalize callbacks; a bypass: finalize alone.
    ID3D11Buffer* const no_buffer = nullptr;
    if (rig->hooked_light) context->PSSetConstantBuffers(10, 1, rig->hooked_light.GetAddressOf());
    action::CallbackResult<DrawContext> lists = {};
    if (rig->hook == AttilaRig::Hook::LISTS || rig->hook == AttilaRig::Hook::LISTS_GONE_FIRST) {
      context->PSSetShaderResources(LIT_SHADER.diffuse, 1, rig->pictures.GetAddressOf());
      command.callback_data = &LIT_SHADER;
      lists = sheets::internal::OnParticleDraw.operator()<LitShader>(command);
      CHECK(lists.finalize_callback != nullptr);
    }
    if (rig->hook != AttilaRig::Hook::BYPASS) {
      context->Draw(4, 0);
      if (rig->hook == AttilaRig::Hook::LIGHT_GONE_FIRST) context->PSSetConstantBuffers(10, 1, &no_buffer);
      if (rig->hook == AttilaRig::Hook::LISTS_GONE_FIRST) lists.finalize_callback(command, nullptr);
      if (result.post_callback != nullptr) result.post_callback(command, nullptr);
    }
    context->PSSetConstantBuffers(10, 1, &no_buffer);
    if (lists.finalize_callback != nullptr) lists.finalize_callback(command, nullptr);
    if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
    layered.push_back(result.finalize_callback != nullptr);
    CheckGameState(*rig, blend.Get());
  }
  Stamp(timer, 2);
  return layered;
}

// A frame: the present before it, the scene's light (a gradient over the display), the particles (`draw`), the light buffer's next
// reader (`reader`); the light buffer after it.
static std::vector<Float4> FrameOf(AttilaRig* rig, const std::function<void()>& draw, bool reader = true, bool read = true, GpuTimer* timer = nullptr) {
  layer::Update(&rig->swapchain);
  DrawWith(rig->gradient_ps.Get(), rig->light.rtv.Get(), rig->display_width, rig->display_height, nullptr);
  draw();
  if (reader) {
    DrawContext command;
    command.cmd_list = &rig->commands;
    command.matched_shader_hash = 0x781681E4;
    CHECK(layer::internal::OnLayerReader(command).finalize_callback == nullptr);
  }
  Stamp(timer, 3);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return read ? Read(rig->light.srv.Get()) : std::vector<Float4>{};
}
static std::vector<Float4> AttilaFrame(AttilaRig* rig, std::span<const Particle> particles, bool reader = true, std::vector<bool>* layered = nullptr,
                                       bool read = true, GpuTimer* timer = nullptr) {
  const auto draw = [&] {
    const auto drawn = DrawParticles(rig, particles, timer);
    if (layered != nullptr) *layered = drawn;
  };
  return FrameOf(rig, draw, reader, read, timer);
}

// The open or last layer's depth against the CPU's model: each texel the farthest of the `scale` x `scale` render pixels from the
// first whose centre lies in it. Exact ones, others within float rounding of the farthest, all.
static std::array<size_t, 3> LayerDepthRight(const std::vector<float>& depth, int stride, int width, int height, int scale) {
  const auto layer_depth = Read(layer::internal::runtime.objects.depth_view.Get());
  const int layer_width = (width + scale - 1) / scale;
  const int layer_height = (height + scale - 1) / scale;
  const int layer_stride = (stride + scale - 1) / scale;
  const float b = 1.f / TanHalf();
  const float a = b * static_cast<float>(height) / static_cast<float>(width);
  std::array<size_t, 3> right = {0, 0, static_cast<size_t>(layer_width) * layer_height};
  for (int y = 0; y < layer_height; ++y) {
    for (int x = 0; x < layer_width; ++x) {
      const int first_x = static_cast<int>(std::floor(static_cast<double>(x) * width / layer_width + 0.5));
      const int first_y = static_cast<int>(std::floor(static_cast<double>(y) * height / layer_height + 0.5));
      const int last_x = static_cast<int>(std::floor(static_cast<double>(x + 1) * width / layer_width + 0.5)) - 1;
      const int last_y = static_cast<int>(std::floor(static_cast<double>(y + 1) * height / layer_height + 0.5)) - 1;
      const float made = layer_depth[static_cast<size_t>(y) * layer_stride + x][0];
      float farthest = -1.f;
      float chosen = 0.f;
      float made_distance = -1.f;
      for (int tap = 0; tap < scale * scale; ++tap) {
        const int px = std::min(first_x + tap % scale, last_x);
        const int py = std::min(first_y + tap / scale, last_y);
        const float d = depth[static_cast<size_t>(py) * stride + px];
        const float w = d / DEPTH_B - DEPTH_A / DEPTH_B;
        const float across = ((static_cast<float>(px) + 0.5f) * (1.f / static_cast<float>(width)) * 2.f - 1.f) / a / w;
        const float down = (1.f - (static_cast<float>(py) + 0.5f) * (1.f / static_cast<float>(height)) * 2.f) / b / w;
        const float distance = std::sqrt(across * across + down * down + 1.f / (w * w));
        if (d == made) made_distance = std::max(made_distance, distance);
        if (!(distance <= farthest)) {
          farthest = distance;
          chosen = d;
        }
      }
      if (made == chosen) {
        ++right[0];
      } else if (std::abs(made_distance - farthest) <= 1e-5f * farthest) {
        ++right[1];
      }
    }
  }
  return right;
}

static void TestLayer() {
  const std::array<Particle, 4> particles = {{
      {{8, 8, 56, 40}, {1.0f, 0.4f, 0.1f, 0.5f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA},
      {{16, 4, 48, 44}, {0.3f, 0.3f, 0.6f, 0.7f}, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, 0x7},
      {{4, 12, 60, 36}, {2.0f, 1.0f, 0.5f, 0.25f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 0x7},
      {{20, 16, 44, 32}, {0.5f, 0.2f, 0.1f, 0.0f}, D3D11_BLEND_ONE, D3D11_BLEND_ONE},
  }};
  // 8. Through the layer against the blend math.
  {
    auto rig = MakeAttilaRig(64, 48, 64, 48, std::vector<float>(64 * 48, DepthAt(30.f)));
    layer::half_resolution_row = 0.f;
    const auto scene = AttilaFrame(&rig, {});
    const auto direct = AttilaFrame(&rig, particles);
    layer::half_resolution_row = 1.f;
    std::vector<bool> layered;
    const auto through_layer = AttilaFrame(&rig, particles, true, &layered);
    CHECK(std::ranges::all_of(layered, [](bool value) { return value; }));
    // 10. The layer's camera: the game's but c30 (32 x 24).
    {
      const auto bytes = ReadBuffer(layer::internal::runtime.objects.camera.Get());
      std::vector<float> copy(bytes.size() / sizeof(float));
      std::memcpy(copy.data(), bytes.data(), bytes.size());
      auto expected = rig.camera_values;
      expected[120] = 32.f;
      expected[121] = 24.f;
      expected[122] = 1.f / 32.f;
      expected[123] = 1.f / 24.f;
      CHECK(copy == expected);
      std::printf("10. the layer's camera: the game's but c30 (%g x %g)\n", copy[120], copy[121]);
    }
    const auto near_edge = [&](int x, int y) {
      return std::ranges::any_of(particles, [&](const Particle& particle) {
        const auto& r = particle.rect;
        return x == r[0] - 1 || x == r[0] || x == r[2] - 1 || x == r[2] || y == r[1] - 1 || y == r[1] || y == r[3] - 1 || y == r[3];
      });
    };
    constexpr std::array<float, 3> STEP = {1.f / 64.f, 1.f / 64.f, 1.f / 32.f};  // R11G11B10's mantissas
    float worst_layer = 0.f;
    float worst_direct = 0.f;
    size_t compared = 0;
    for (int y = 0; y < 48; ++y) {
      for (int x = 0; x < 64; ++x) {
        if (near_edge(x, y)) continue;
        const size_t index = static_cast<size_t>(y) * 64 + x;
        Float4 light = scene[index];
        for (const Particle& particle : particles) {
          const auto& r = particle.rect;
          if (x < r[0] || x >= r[2] || y < r[1] || y >= r[3]) continue;
          const float a = particle.colour[3];
          for (int channel = 0; channel < 3; ++channel) {
            const float source = particle.colour[channel] * ((particle.source == D3D11_BLEND_SRC_ALPHA) ? a : 1.f);
            light[channel] = source + light[channel] * ((particle.destination == D3D11_BLEND_INV_SRC_ALPHA) ? 1.f - a : 1.f);
          }
        }
        for (int channel = 0; channel < 3; ++channel) {
          const float allowed = STEP[channel] * std::max(light[channel], 0.05f);
          worst_layer = std::max(worst_layer, std::abs(through_layer[index][channel] - light[channel]) / allowed);
          worst_direct = std::max(worst_direct, std::abs(direct[index][channel] - light[channel]) / allowed);
        }
        ++compared;
      }
    }
    std::printf("8. blends through the layer: %zu pixels away from the edges, at most %.2f R11G11B10 steps from the blend math "
                "(the game's direct draws %.2f)\n", compared, worst_layer, worst_direct);
    CHECK(worst_layer <= 1.f);
    // 10. A static scene with Smooth Half-Size Particles: the first frame as without to the bit, then within a step.
    layer::smoothing_row = 1.f;
    const auto first = AttilaFrame(&rig, particles);
    CHECK(std::memcmp(first.data(), through_layer.data(), first.size() * sizeof(Float4)) == 0);
    float worst_static = 0.f;
    for (int frame = 0; frame < 4; ++frame) {
      const auto again = AttilaFrame(&rig, particles);
      for (size_t index = 0; index < again.size(); ++index) {
        for (int channel = 0; channel < 3; ++channel) {
          worst_static = std::max(worst_static, std::abs(again[index][channel] - through_layer[index][channel])
                                                    / (STEP[channel] * std::max(through_layer[index][channel], 0.05f)));
        }
      }
    }
    std::printf("10. static scene smoothed: first frame to the bit, the next 4 at most %.2f steps from without\n", worst_static);
    CHECK(worst_static <= 1.f);
    layer::smoothing_row = 0.f;
    // 8. Refused blends: full size, and the frame's later particles too; one log line.
    const std::array<Particle, 2> subtract_first = {{
        {{8, 8, 56, 40}, {1.0f, 0.4f, 0.1f, 0.5f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT},
        particles[0],
    }};
    AttilaFrame(&rig, subtract_first, true, &layered);
    CHECK(!layered[0] && !layered[1]);
    const std::array<Particle, 1> destination_colour = {{{{8, 8, 56, 40}, {1.0f, 0.4f, 0.1f, 0.5f}, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_ZERO}}};
    AttilaFrame(&rig, destination_colour, true, &layered);
    CHECK(!layered[0]);
    AttilaFrame(&rig, std::span(particles).first(1), true, &layered);
    CHECK(layered[0]);
    CHECK(LogCount("a particle blend it can't take") == 1);
    std::printf("8. subtract and destination-colour blends at full size (and the frame's later ones), one log line\n");
    // 10. An output-stage UAV with the particles: full size, the UAV and its counter as the game bound them.
    rig.output_view = MakeCounted();
    {
      const UINT seven = 7;
      context->OMSetRenderTargetsAndUnorderedAccessViews(1, rig.light.rtv.GetAddressOf(), nullptr, 1, 1, rig.output_view.GetAddressOf(), &seven);
    }
    AttilaFrame(&rig, particles, true, &layered);
    const bool uav_draws_full = std::ranges::none_of(layered, [](bool value) { return value; });
    CHECK(uav_draws_full);
    CHECK(LogCount("MSAA, a scissor or UAVs") == 1);
    const uint32_t count_after_draws = CounterOf(rig.output_view.Get());
    CHECK(count_after_draws == 7);
    // At the reader: the game's target at slot 0 and the UAV at slot 1 bound again after the composite (the layer's passes under
    // DrawState), its counter kept.
    const auto reader_view = rig.output_view;
    rig.output_view.Reset();
    frame_history::Target reader_target;
    REQUIRE(frame_history::MakeTarget(device.Get(), 32, 24, DXGI_FORMAT_R16G16B16A16_FLOAT, &reader_target));
    size_t reader_kept = 0;
    for (const float smoothing : {0.f, 1.f}) {
      layer::smoothing_row = smoothing;
      layer::Update(&rig.swapchain);
      DrawWith(rig.gradient_ps.Get(), rig.light.rtv.Get(), rig.display_width, rig.display_height, nullptr);
      const auto drawn = DrawParticles(&rig, std::span(particles).first(1));
      CHECK(drawn[0]);
      const UINT keep_count = UINT_MAX;
      context->OMSetRenderTargetsAndUnorderedAccessViews(1, reader_target.rtv.GetAddressOf(), nullptr, 1, 1, reader_view.GetAddressOf(), &keep_count);
      DrawContext reader;
      reader.cmd_list = &rig.commands;
      reader.matched_shader_hash = 0x781681E4;
      layer::internal::OnLayerReader(reader);
      ComPtr<ID3D11RenderTargetView> target;
      context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
      const bool kept = target.Get() == reader_target.rtv.Get() && BoundOutputView(1).Get() == reader_view.Get() && CounterOf(reader_view.Get()) == 7;
      CHECK(kept);
      reader_kept += kept ? 1 : 0;
      CHECK(layer::internal::runtime.closed_frame == layer::internal::runtime.frame);
      context->OMSetRenderTargets(0, nullptr, nullptr);
    }
    layer::smoothing_row = 0.f;
    std::printf("10. an output-stage UAV: particles with it at full size (%s), counter %u; at the reader target and UAV bound again, "
                "counter kept (%zu of 2, smoothing off / on)\n", uav_draws_full ? "all" : "NOT all", count_after_draws, reader_kept);
    // 10. No reader: stopped at the next present (one log line), until the row goes off and on.
    AttilaFrame(&rig, particles, false, &layered);
    CHECK(layered[0]);
    AttilaFrame(&rig, particles, true, &layered);
    CHECK(!layered[0] && layer::internal::runtime.stopped);
    AttilaFrame(&rig, particles, true, &layered);
    CHECK(!layered[0]);
    layer::half_resolution_row = 0.f;
    AttilaFrame(&rig, {});
    layer::half_resolution_row = 1.f;
    AttilaFrame(&rig, particles, true, &layered);
    CHECK(layered[0]);
    CHECK(LogCount("nothing read the light buffer after the particles") == 1);
    std::printf("10. a layer no reader took: stopped (one log line) until the row went off and on\n");
    CHECK(LogCount("Particles at Half Resolution: the first layer") == 1);
    layer::half_resolution_row = 0.f;
    AttilaFrame(&rig, {});
  }
  // 9. At 66% (42 x 31 of 64 x 48): the layer's depth by the CPU's model, nothing written outside the render.
  {
    std::mt19937 random(9);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    std::vector<float> depth(64 * 48);
    for (auto& value : depth) value = 0.95f + 0.0495f * unit(random);
    frame_history::render_width = 42;
    frame_history::render_height = 31;
    auto rig = MakeAttilaRig(64, 48, 42, 31, depth);
    const std::array<Particle, 1> cover = {{{{0, 0, 42, 31}, {1.0f, 0.5f, 0.25f, 0.5f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA}}};
    layer::half_resolution_row = 1.f;
    const auto scene = AttilaFrame(&rig, {});
    std::vector<bool> layered;
    const auto after = AttilaFrame(&rig, cover, true, &layered);
    CHECK(layered[0]);
    const D3D11_VIEWPORT& layer_viewport = layer::internal::runtime.layer_viewport;
    CHECK(layer_viewport.Width == 21.f && layer_viewport.Height == 16.f);
    const auto [exact, ties, texels] = LayerDepthRight(depth, 64, 42, 31, 2);
    size_t outside_changed = 0;
    size_t inside_changed = 0;
    for (int y = 0; y < 48; ++y) {
      for (int x = 0; x < 64; ++x) {
        const size_t index = static_cast<size_t>(y) * 64 + x;
        const bool same = std::memcmp(&scene[index], &after[index], sizeof(Float4)) == 0;
        if (x >= 42 || y >= 31) {
          outside_changed += same ? 0 : 1;
        } else {
          inside_changed += same ? 0 : 1;
        }
      }
    }
    std::printf("9. 66%%: layer depth %zu of 336 texels the CPU's farthest (%zu float ties); light changed in %zu of 1302 render pixels, "
                "%zu outside\n", exact, ties, inside_changed, outside_changed);
    CHECK(texels == 21 * 16 && exact + ties == texels);
    CHECK(outside_changed == 0 && inside_changed == 42 * 31);
    layer::half_resolution_row = 0.f;
    AttilaFrame(&rig, {});
    frame_history::render_width = 0;
    frame_history::render_height = 0;
  }
  // 11. Half and Quarter, a near box in front of the smoke: with and without Full-Resolution Particle Edges.
  for (const float resolution : {1.f, 2.f}) {
    const int scale = (resolution >= 2.f) ? 4 : 2;
    // Render pixels: left, top, right, bottom (exclusive). The left and top on a layer texel's edge at both sizes: beside those the
    // pixels drawn again are the wall's, where the smoke shows. (From 22, 14 Quarter drew only the box's own again: no smoke there,
    // so the CONTROL below had nothing to lose.)
    constexpr std::array<int, 4> BOX = {24, 16, 43, 34};
    // Smoke over the whole screen, an added glow on it.
    const std::array<Particle, 2> smoke = {{
        {{0, 0, 64, 48}, {0.8f, 0.6f, 0.4f, 0.6f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA},
        {{0, 0, 64, 48}, {1.0f, 0.5f, 0.2f, 0.3f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 0x7},
    }};
    std::vector<float> depth(64 * 48, DepthAt(30.f));
    for (int y = BOX[1]; y < BOX[3]; ++y) {
      for (int x = BOX[0]; x < BOX[2]; ++x) depth[static_cast<size_t>(y) * 64 + x] = DepthAt(0.6f);
    }
    auto rig = MakeAttilaRig(64, 48, 64, 48, depth);
    layer::half_resolution_row = 0.f;
    const auto direct = AttilaFrame(&rig, smoke);
    layer::half_resolution_row = resolution;
    layer::edges_row = 0.f;
    std::vector<bool> layered;
    const auto without = AttilaFrame(&rig, smoke, true, &layered);
    CHECK(std::ranges::all_of(layered, [](bool value) { return value; }));
    layer::edges_row = 1.f;
    const auto with = AttilaFrame(&rig, smoke, true, &layered);
    CHECK(std::ranges::all_of(layered, [](bool value) { return value; }));
    const D3D11_VIEWPORT& layer_viewport = layer::internal::runtime.layer_viewport;
    CHECK(layer_viewport.Width == static_cast<float>(64 / scale) && layer_viewport.Height == static_cast<float>(48 / scale));
    CHECK(layer::internal::runtime.objects.edges_target != nullptr);
    const auto near_quad_edge = [&](int x, int y) {
      return std::ranges::any_of(smoke, [&](const Particle& particle) {
        const auto& r = particle.rect;
        const bool across_x = (std::abs(x - r[0]) < scale || std::abs(x - r[2]) < scale) && y > r[1] - scale && y < r[3] + scale;
        const bool across_y = (std::abs(y - r[1]) < scale || std::abs(y - r[3]) < scale) && x > r[0] - scale && x < r[2] + scale;
        return across_x || across_y;
      });
    };
    const auto near_box_edge = [&](int x, int y) {
      const bool inside_band = x > BOX[0] - scale && x < BOX[2] + scale && y > BOX[1] - scale && y < BOX[3] + scale;
      const bool deep_inside = x >= BOX[0] + scale && x < BOX[2] - scale && y >= BOX[1] + scale && y < BOX[3] - scale;
      return inside_band && !deep_inside;
    };
    constexpr std::array<float, 3> STEP = {1.f / 64.f, 1.f / 64.f, 1.f / 32.f};
    float worst_with = 0.f;
    float worst_without_outline = 0.f;
    size_t outline_exact = 0;
    size_t outline = 0;
    size_t compared = 0;
    for (int y = 0; y < 48; ++y) {
      for (int x = 0; x < 64; ++x) {
        if (near_quad_edge(x, y)) continue;
        const size_t index = static_cast<size_t>(y) * 64 + x;
        for (int channel = 0; channel < 3; ++channel) {
          const float allowed = STEP[channel] * std::max(direct[index][channel], 0.05f);
          worst_with = std::max(worst_with, std::abs(with[index][channel] - direct[index][channel]) / allowed);
          if (near_box_edge(x, y)) {
            worst_without_outline = std::max(worst_without_outline, std::abs(without[index][channel] - direct[index][channel]) / allowed);
          }
        }
        if (near_box_edge(x, y)) {
          ++outline;
          outline_exact += (std::memcmp(&with[index], &direct[index], sizeof(Float4)) == 0) ? 1 : 0;
        }
        ++compared;
      }
    }
    std::printf("11. %s (%d x %d layer), smoke behind a near box: with Full-Resolution Particle Edges %zu pixels at most %.2f steps from the "
                "game's full-size draws (%zu of %zu outline pixels to the bit); without, the outline at most %.2f steps\n",
                (scale == 2) ? "Half" : "Quarter", 64 / scale, 48 / scale, compared, worst_with, outline_exact, outline, worst_without_outline);
    CHECK(worst_with <= 1.f);
    // The second hook: what the game's full-size draws give with it, and the layer's outline.
    constexpr std::array<float, 4> HOOKED_LIGHT = {0.5f, 0.75f, 1.f, 1.f};
    rig.hooked_light = MakeBuffer(HOOKED_LIGHT.data(), sizeof(HOOKED_LIGHT));
    rig.quad_ps = PixelShader(HOOKED_PS);
    const auto frame_with = [&](AttilaRig::Hook hook, float row) {
      layer::half_resolution_row = row;
      rig.hook = hook;
      return AttilaFrame(&rig, smoke);
    };
    const auto lit_direct = frame_with(AttilaRig::Hook::LIGHT, 0.f);
    const auto unlike = [&](const std::vector<Float4>& picture, const std::vector<Float4>& reference) {
      size_t apart = 0;
      for (int y = 0; y < 48; ++y) {
        for (int x = 0; x < 64; ++x) {
          const size_t index = static_cast<size_t>(y) * 64 + x;
          if (near_quad_edge(x, y) || !near_box_edge(x, y)) continue;
          for (int channel = 0; channel < 3; ++channel) {
            if (std::abs(picture[index][channel] - reference[index][channel]) > STEP[channel] * std::max(reference[index][channel], 0.05f)) {
              ++apart;
              break;
            }
          }
        }
      }
      return apart;
    };
    const size_t lit_apart = unlike(frame_with(AttilaRig::Hook::LIGHT, resolution), lit_direct);
    const size_t gone_apart = unlike(frame_with(AttilaRig::Hook::LIGHT_GONE_FIRST, resolution), lit_direct);
    std::printf("11. a second hook's light: %zu of %zu outline pixels apart from the game's full-size draws; CONTROL, gone before the edges: %zu\n", lit_apart, outline,
                gone_apart);
    CHECK(lit_apart == 0);
    CHECK(gone_apart > 0);
    // 15. H13: the picture lists in the light's place.
    {
      sheets::internal::sliders_differ = [] { return sliders_apart; };
      const auto hooked_ps = rig.quad_ps;
      const SheetOrder order = {.sparks = {1}, .haze = {7}};
      rig.pictures = PicturesView(MakePictures(&order).Get());
      rig.quad_ps = PixelShader(LISTED_PS);
      const auto listed_direct = frame_with(AttilaRig::Hook::LISTS, 0.f);
      const size_t listed_apart = unlike(frame_with(AttilaRig::Hook::LISTS, resolution), listed_direct);
      const size_t lists_gone_apart = unlike(frame_with(AttilaRig::Hook::LISTS_GONE_FIRST, resolution), listed_direct);
      const bool listed = listed_apart == 0 && lists_gone_apart > 0 && !BoundPixelConstants(7);
      std::printf("15. H13 %s: the picture lists reach the edges' second draw: %zu of %zu outline pixels apart; CONTROL, off before it: %zu\n",
                  (listed ? "right" : "WRONG"), listed_apart, outline, lists_gone_apart);
      CHECK(listed);
      rig.quad_ps = hooked_ps;
    }
    const auto bypassed = frame_with(AttilaRig::Hook::BYPASS, resolution);
    rig.hook = AttilaRig::Hook::NONE;
    layer::half_resolution_row = 0.f;
    const auto nothing = AttilaFrame(&rig, {});
    const bool none_drawn = std::memcmp(bypassed.data(), nothing.data(), nothing.size() * sizeof(Float4)) == 0;
    std::printf("11. every draw bypassed: the light %s\n", none_drawn ? "as without particles" : "CHANGED");
    CHECK(none_drawn);
    layer::half_resolution_row = 0.f;
    AttilaFrame(&rig, {});
  }
}
struct FinishedList : mock::CommandList {
  ComPtr<ID3D11CommandList> list;
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(list.Get()); }
};
struct OtherApiDevice : mock::Device {
  reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d12; }
};

// 15 (the head of this file).
static void TestSheets() {
  sheets::internal::sliders_differ = [] { return sliders_apart; };
  mock::Device owner;
  owner.native = device;
  mock::CommandList commands;
  commands.owner = &owner;
  commands.native = context;
  // Every array of the test lives to its end: no new one at an old address, but where a row wants that.
  std::vector<ComPtr<ID3D11Texture2D>> kept;
  const auto keep = [&](const SheetOrder* order) {
    kept.push_back(MakePictures(order));
    return kept.back().Get();
  };
  const auto say = [](int row, bool ok, const char* text) {
    std::printf("15. H%d %s: %s\n", row, (ok ? "right" : "WRONG"), text);
    if (!ok) ++failures;
  };
  const auto start = [&](const LitShader& shader, ID3D11ShaderResourceView* pictures, DrawContext* command) {
    context->PSSetShaderResources(shader.diffuse, 1, &pictures);
    command->cmd_list = &commands;
    command->matched_shader_hash = shader.hash;
    command->callback_data = &shader;
    command->arguments = {.vertex_count = 4, .instance_count = 1};
    return sheets::internal::OnParticleDraw.operator()<LitShader>(*command);
  };
  const auto finish = [](const action::CallbackResult<DrawContext>& result, DrawContext* command, bool drawn = true) {
    if (drawn && result.post_callback != nullptr) result.post_callback(*command, result.post_data);
    if (result.finalize_callback != nullptr) result.finalize_callback(*command, result.post_data);
  };
  // The 512 bytes at b7 are `order`'s lists, seen from slice `first`.
  const auto holds = [](const SheetOrder& order, UINT first = 0) {
    const auto bound = BoundPixelConstants(7);
    if (!bound) return false;
    std::array<uint32_t, 128> wanted = {};
    for (const UINT slice : order.sparks) {
      if (slice >= first) wanted[(slice - first) / 32] |= 1u << ((slice - first) % 32);
    }
    for (const UINT slice : order.haze) {
      if (slice >= first) wanted[64 + (slice - first) / 32] |= 1u << ((slice - first) % 32);
    }
    const auto bytes = ReadBuffer(bound.Get());
    return bytes.size() == sizeof(wanted) && std::memcmp(bytes.data(), wanted.data(), sizeof(wanted)) == 0;
  };
  // One draw: whether the lists were right between the callback and its finalize.
  const auto draw_right = [&](ID3D11ShaderResourceView* pictures, const SheetOrder& order, UINT first = 0, const LitShader& shader = LIT_SHADER) {
    DrawContext command;
    const auto result = start(shader, pictures, &command);
    const bool right = holds(order, first);
    finish(result, &command);
    return right;
  };
  const SheetOrder nothing;
  const SheetOrder battle = {.sparks = {1}, .haze = {7}};
  const SheetOrder campaign = {.sparks = {1}, .haze = {10}};
  const uint32_t& answers = sheets::internal::state.answers;
  draw_right(PicturesView(keep(&campaign)).Get(), campaign);  // the first draw on a device makes the lists' buffers, which counts too

  // H1. Asked once; sliders equal: never, b7 as it was.
  {
    const auto view = PicturesView(keep(&battle));
    const uint32_t before = answers;
    const bool first = draw_right(view.Get(), battle);
    const bool once = answers == before + 1;
    const bool second = draw_right(view.Get(), battle);
    const bool not_again = answers == before + 1;
    const auto other = PicturesView(keep(&campaign));
    const std::array<float, 4> values = {};
    const auto own = MakeBuffer(values.data(), sizeof(values));
    context->PSSetConstantBuffers(7, 1, own.GetAddressOf());
    sliders_apart = false;
    DrawContext command;
    const auto result = start(LIT_SHADER, other.Get(), &command);
    const bool untouched = BoundPixelConstants(7) == own && result.finalize_callback == nullptr && answers == before + 1;
    finish(result, &command);
    sliders_apart = true;
    ID3D11Buffer* const none = nullptr;
    context->PSSetConstantBuffers(7, 1, &none);
    say(1, first && once && second && not_again && untouched, "an array is asked once; equal sliders ask nothing and leave b7 alone");
  }
  // H2. Pictures that come after the first draw, by a copy and by an update.
  {
    bool ok = true;
    const auto source = keep(&campaign);
    for (const bool copied : {true, false}) {
      auto* const pictures = keep(nullptr);
      const auto view = PicturesView(pictures);
      const bool empty = draw_right(view.Get(), nothing);
      if (copied) {
        sheets::internal::OnCopyTexture(&commands, {}, 0, nullptr, {reinterpret_cast<uint64_t>(pictures)}, 0, nullptr, {});
        context->CopyResource(pictures, source);
      } else {
        sheets::internal::OnUpdateTexture(&owner, {}, {reinterpret_cast<uint64_t>(pictures)}, 0, nullptr);
        context->CopyResource(pictures, source);
      }
      const uint32_t before = answers;
      ok = ok && empty && draw_right(view.Get(), campaign) && answers == before + 1 && draw_right(view.Get(), campaign) && answers == before + 1;
    }
    say(2, ok, "pictures written after the first draw are asked again, once");
  }
  // H3. The same by a deferred context, whose list is recorded before the first draw and run after it.
  {
    bool ok = true;
    auto* const source = keep(&campaign);
    for (const bool copied : {true, false}) {
      auto* const pictures = keep(nullptr);
      const auto view = PicturesView(pictures);
      mock::CommandList deferred;
      deferred.owner = &owner;
      REQUIRE(SUCCEEDED(device->CreateDeferredContext(0, deferred.native.GetAddressOf())));
      FinishedList finished;
      finished.owner = &owner;
      if (copied) {
        sheets::internal::OnCopyTexture(&deferred, {}, 0, nullptr, {reinterpret_cast<uint64_t>(pictures)}, 0, nullptr, {});
      } else {
        sheets::internal::OnUpdateTextureCommand(&deferred, {}, {reinterpret_cast<uint64_t>(pictures)}, 0, nullptr);
      }
      deferred.native->CopyResource(pictures, source);
      REQUIRE(SUCCEEDED(deferred.native->FinishCommandList(FALSE, finished.list.GetAddressOf())));
      sheets::internal::OnExecuteList(&finished, &deferred);
      ok = ok && draw_right(view.Get(), nothing);
      sheets::internal::OnExecuteList(&commands, &finished);
      context->ExecuteCommandList(finished.list.Get(), TRUE);
      ok = ok && draw_right(view.Get(), campaign) && sheets::internal::list_writes.resources.empty();
    }
    say(3, ok, "a deferred context's copy and its update count when their list runs");
  }
  // H4. Another array, the first again; one freed and a new one in its place.
  {
    const auto first = PicturesView(keep(&battle));
    const auto second = PicturesView(keep(&campaign));
    bool ok = draw_right(first.Get(), battle) && draw_right(second.Get(), campaign) && draw_right(first.Get(), battle);
    const void* address = nullptr;
    {
      const auto freed = MakePictures(&campaign);
      address = freed.Get();
      ok = ok && draw_right(PicturesView(freed.Get()).Get(), campaign);
    }
    ID3D11ShaderResourceView* const none = nullptr;
    context->PSSetShaderResources(LIT_SHADER.diffuse, 1, &none);
    context->Flush();
    const auto anew = MakePictures(&battle);
    const bool same_place = anew.Get() == address;
    ok = ok && draw_right(PicturesView(anew.Get()).Get(), battle);
    context->PSSetShaderResources(LIT_SHADER.diffuse, 1, &none);
    say(4, ok, same_place ? "each array its own lists, a new one at a freed one's address too" : "each array its own lists (the new one came to another address)");
  }
  // H5. A write into another texture.
  {
    const auto view = PicturesView(keep(&battle));
    auto* const other = keep(nullptr);
    const bool first = draw_right(view.Get(), battle);
    const uint32_t before = answers;
    sheets::internal::OnCopyTexture(&commands, {}, 0, nullptr, {reinterpret_cast<uint64_t>(other)}, 0, nullptr, {});
    sheets::internal::OnUpdateTexture(&owner, {}, {reinterpret_cast<uint64_t>(other)}, 0, nullptr);
    say(5, first && draw_right(view.Get(), battle) && answers == before, "a write into another texture asks nothing");
  }
  // H6. The game's compute stage, predicate and pixel views; asked under a predicate that skips. An order no row before has: the lists
  // left in the buffer are wrong.
  {
    const SheetOrder own_order = {.sparks = {5}, .haze = {11}};
    const auto view = PicturesView(keep(&own_order));
    const auto game_view = PicturesView(keep(&battle));
    const auto code = Compile("AppendStructuredBuffer<uint> o : register(u0); [numthreads(1, 1, 1)] void main() { o.Append(1); }", "cs_5_0");
    ComPtr<ID3D11ComputeShader> game_shader;
    REQUIRE(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, game_shader.GetAddressOf())));
    const D3D11_BUFFER_DESC counted_desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
    ComPtr<ID3D11Buffer> counted;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&counted_desc, nullptr, counted.GetAddressOf())));
    const D3D11_UNORDERED_ACCESS_VIEW_DESC counted_view_desc = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                                .Buffer = {.NumElements = 16, .Flags = D3D11_BUFFER_UAV_FLAG_APPEND}};
    ComPtr<ID3D11UnorderedAccessView> counted_view;
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(counted.Get(), &counted_view_desc, counted_view.GetAddressOf())));
    const UINT count = 5;
    context->CSSetShader(game_shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, game_view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, counted_view.GetAddressOf(), &count);
    // Nothing drawn in it: false, and what comes under it at FALSE is skipped.
    const D3D11_QUERY_DESC predicate_desc = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
    ComPtr<ID3D11Predicate> predicate;
    REQUIRE(SUCCEEDED(device->CreatePredicate(&predicate_desc, predicate.GetAddressOf())));
    context->Begin(predicate.Get());
    context->End(predicate.Get());
    BOOL drawn = TRUE;
    while (context->GetData(predicate.Get(), &drawn, sizeof(drawn), 0) != S_OK) {}
    context->SetPredication(predicate.Get(), FALSE);
    DrawContext command;
    const auto result = start(LIT_SHADER, view.Get(), &command);
    ComPtr<ID3D11Predicate> bound_predicate;
    BOOL value = TRUE;
    context->GetPredication(bound_predicate.GetAddressOf(), &value);
    // CONTROL: this one is skipped.
    const std::array<float, 4> ones = {1.f, 1.f, 1.f, 1.f}, zeros = {};
    const auto from = MakeBuffer(ones.data(), sizeof(ones)), into = MakeBuffer(zeros.data(), sizeof(zeros));
    context->CopyResource(into.Get(), from.Get());
    context->SetPredication(nullptr, FALSE);
    const auto copied = ReadBuffer(into.Get());
    const bool skips = std::memcmp(copied.data(), zeros.data(), sizeof(zeros)) == 0;
    const bool right = holds(own_order);
    ComPtr<ID3D11ComputeShader> bound_shader;
    ComPtr<ID3D11ShaderResourceView> bound_view, bound_pictures;
    ComPtr<ID3D11UnorderedAccessView> bound_output;
    context->CSGetShader(bound_shader.GetAddressOf(), nullptr, nullptr);
    context->CSGetShaderResources(0, 1, bound_view.GetAddressOf());
    context->CSGetUnorderedAccessViews(0, 1, bound_output.GetAddressOf());
    context->PSGetShaderResources(LIT_SHADER.diffuse, 1, bound_pictures.GetAddressOf());
    const bool state_kept = bound_predicate == predicate && value == FALSE && bound_shader == game_shader && bound_view == game_view
                            && bound_output == counted_view && bound_pictures == view && CounterOf(counted_view.Get()) == count;
    finish(result, &command);
    CHECK(skips);
    say(6, right && state_kept, "under a predicate that skips; the game's compute stage, counter, predicate and views as they were");
    context->CSSetShader(nullptr, nullptr, 0);
  }
  // H7. The builds without the game's shadow map: t3, a normal map at t4.
  {
    const SheetOrder own_order = {.sparks = {2}, .haze = {14}};
    const auto view = PicturesView(keep(&own_order));
    const auto normals = PicturesView(keep(nullptr));
    context->PSSetShaderResources(4, 1, normals.GetAddressOf());
    say(7, draw_right(view.Get(), own_order, 0, LIT_SHADER_NO_SHADOWS), "the builds without a shadow map have their pictures at t3");
  }
  // H8. A second view of an array, from slice 2 on.
  {
    const SheetOrder own_order = {.sparks = {6}, .haze = {9}};
    auto* const pictures = keep(&own_order);
    const auto whole = PicturesView(pictures);
    const auto later = PicturesView(pictures, 2);
    const bool first = draw_right(whole.Get(), own_order);
    const bool second = draw_right(later.Get(), own_order, 2);
    say(8, first && second && draw_right(whole.Get(), own_order), "the slices count from each view's first");
  }
  // H9. The other slots of the pixel stage that are ours: the rows of the traced surfaces stand at b11.
  {
    constexpr std::array<UINT, 5> SLOTS = {8, 9, 10, 11, 13};
    std::array<ComPtr<ID3D11Buffer>, SLOTS.size()> own;
    for (size_t index = 0; index < SLOTS.size(); ++index) {
      const std::array<float, 4> values = {static_cast<float>(index)};
      own[index] = MakeBuffer(values.data(), sizeof(values));
      context->PSSetConstantBuffers(SLOTS[index], 1, own[index].GetAddressOf());
    }
    const auto view = PicturesView(keep(&battle));
    bool ok = true;
    for (int draw = 0; draw < 2; ++draw) {
      DrawContext command;
      const auto result = start(LIT_SHADER, view.Get(), &command);
      for (size_t index = 0; index < SLOTS.size(); ++index) ok = ok && BoundPixelConstants(SLOTS[index]) == own[index];
      finish(result, &command);
      for (size_t index = 0; index < SLOTS.size(); ++index) ok = ok && BoundPixelConstants(SLOTS[index]) == own[index];
    }
    ID3D11Buffer* const none = nullptr;
    for (const UINT slot : SLOTS) context->PSSetConstantBuffers(slot, 1, &none);
    say(9, ok, "b8 to b11 and b13 as they were, two draws");
  }
  // H10. Another API's command list.
  {
    OtherApiDevice other_owner;
    mock::CommandList other;
    other.owner = &other_owner;
    REQUIRE(SUCCEEDED(device->CreateDeferredContext(0, other.native.GetAddressOf())));
    sheets::internal::OnCopyResource(&other, {}, {1u});
    say(10, sheets::internal::list_writes.resources.empty(), "another API's writes are not kept");
    sheets::internal::list_writes.resources.clear();
  }
  // H11, H12. b7 is empty after every draw, also behind a post callback, and after a draw that a later hook leaves out.
  {
    const auto view = PicturesView(keep(&campaign));
    bool ok = true;
    for (int draw = 0; draw < 2; ++draw) {  // the first asks, the second not
      DrawContext command;
      const auto result = start(LIT_SHADER, view.Get(), &command);
      ok = ok && BoundPixelConstants(7);
      finish(result, &command);
      ok = ok && !BoundPixelConstants(7);
    }
    say(11, ok, "b7 is empty after each draw");
    DrawContext command;
    const auto result = start(LIT_SHADER, view.Get(), &command);
    const bool held = BoundPixelConstants(7) != nullptr;
    finish(result, &command, false);
    say(12, held && !BoundPixelConstants(7), "b7 is empty after a draw that a later hook left out");
  }
  // H14. The game's device goes: nothing of it stays, and a view asked before is asked again.
  {
    auto* const pictures = keep(&campaign);
    const auto view = PicturesView(pictures);
    const bool first = draw_right(view.Get(), campaign);
    sheets::internal::list_writes.resources[&commands] = {pictures};
    const uint32_t before = answers;
    sheets::OnDestroyDevice(&owner);
    const bool gone = !sheets::internal::state.device && !sheets::internal::state.constants && sheets::internal::read_array.load() == nullptr
                      && sheets::internal::list_writes.resources.empty();
    const bool again = draw_right(view.Get(), campaign);
    say(14, first && gone && again && answers == before + 2, "after the device went nothing of it is kept, and the next draw asks again");
  }
  context->ClearState();
}

// ---- 16 to 18: small cards at full size and the layer's true ratio, with the game's own lit particle shaders as the add-on builds them.
// A card as the game's geometry shader makes it, its outputs in that shader's order.
constexpr char CARD_SHADERS[] = R"(
struct Card { float4 corners[4]; float4 colours[4]; float4 cell; uint emitter; float age; float random; float mix; };
struct Corner {
  float4 position : SV_POSITION0; float4 colour : COLOR0; nointerpolation uint4 emitter : TEXCOORD0; float2 uv : TEXCOORD1; float2 local : LOCAL_POS0;
  float4 world : TEXCOORD2; float4 radii : TEXCOORD3; float4 axis : TEXCOORD4; float3 random : TEXCOORD5; float3 next_cell : TEXCOORD6;
};
#ifdef VERTEX
StructuredBuffer<Card> cards : register(t0);
cbuffer render : register(b2) { float2 size; float2 depth_rows; };
static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};
Corner main(uint id : SV_VertexID) {
  const Card card = cards[id / 6];
  const uint corner = CORNERS[id % 6];
  const float4 at = card.corners[corner];  // render pixels, metres, w
  const float2 local = float2(corner & 1, corner >> 1);
  Corner o;
  o.position = float4((at.xy / size * 2 - 1) * float2(1, -1), depth_rows.x + depth_rows.y / at.z, 1) * at.w;
  o.colour = card.colours[corner];
  o.emitter = card.emitter;
  o.uv = lerp(card.cell.xy, card.cell.zw, local);
  o.local = local;
  o.world = float4(0, 0, at.z, card.age);
  o.radii = 0;
  o.axis = 0;
  o.random = card.random;
  o.next_cell = float3(o.uv, card.mix);
  return o;
}
#else
// The level Microsoft's rule asks for: log2(texels of the 1024 x 1024 picture) - log2(pixels), by D3D's rule for its choice of a mip.
float4 main(Corner i) : SV_Target {
  const float2 across = ddx(i.uv) * 1024;
  const float2 down = ddy(i.uv) * 1024;
  return 0.5 * log2(max(dot(across, across), dot(down, down)));
}
#endif)";

constexpr UINT SHEET_SIZE = 1024;  // 8 x 8 cells of 128
constexpr UINT EMITTERS = 512;
enum Emitter : uint32_t { SMOKE, SPARK, PLAIN, CRUSHED, SOFT };
struct Card {
  std::array<Float4, 4> corners;  // render pixels, metres, w; left top, right top, left bottom, right bottom
  std::array<Float4, 4> colours;
  Float4 cell = {0.f, 0.f, 0.125f, 0.125f};
  uint32_t emitter = SMOKE;
  float age = 0.15f;
  float random = 0.37f;
  float mix = 0.f;
};
static Card MakeCard(const Float4& rect, float metres, const Float4& colour, Emitter emitter) {
  return {.corners = {{{rect[0], rect[1], metres, 1.f}, {rect[2], rect[1], metres, 1.f}, {rect[0], rect[3], metres, 1.f}, {rect[2], rect[3], metres, 1.f}}},
          .colours = {{colour, colour, colour, colour}},
          .emitter = emitter};
}

// The two texts of the lit particles: where each has its pictures, its constants and its depth sampler.
struct LitBuild {
  const char* name;
  uint32_t hash;
  UINT diffuse;
  UINT constants;
  UINT depth_sampler;
  std::span<const uint8_t> code;
};
static std::string lit_folder;  // --lit <folder>: the csos there in the place of the built ones (a planted fault's)
static bool wrong_slots = false;  // --wrong-slots, a planted fault: vfx01's pictures and constants asked for at vfx00's slots

static std::vector<uint8_t> LitCode(const char* name, std::span<const uint8_t> built) {
  std::ifstream file(lit_folder + "/" + name + ".cso", std::ios::binary);
  if (lit_folder.empty() || !file) return {built.begin(), built.end()};
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

struct CardRig {
  AttilaRig rig;
  LitBuild build = {};
  ComPtr<ID3D11VertexShader> card_vs;
  ComPtr<ID3D11PixelShader> level_ps;
  ComPtr<ID3D11PixelShader> lit_ps;
  ComPtr<ID3D11ShaderResourceView> sheet;    // slice 0 one colour, slice 1 a disc in every cell
  ComPtr<ID3D11ShaderResourceView> normals;  // where the game has its normal maps
  ComPtr<ID3D11SamplerState> linear;
  ComPtr<ID3D11SamplerState> other_sampler;
  ComPtr<ID3D11Buffer> render;     // the vertex shader's b2
  ComPtr<ID3D11Buffer> ones;       // the add-on's settings (b13), all 1
  ComPtr<ID3D11Buffer> behaviours;
  ComPtr<ID3D11Buffer> emitter_constants;
  ComPtr<ID3D11BlendState> blend;  // premultiplied
  uint32_t bound_hash = 0;         // the pixel shader the pipeline state names
  bool pictures_bound = true;
};

static std::vector<uint8_t> small_code;
static std::array<layer::PixelShaderSlots, 2> lit_slots;
// The layer's options, taken with the next frame the row is on (its objects are made anew).
static void UseSmallCards(bool on) {
  auto& runtime = layer::internal::runtime;
  small_code = LitCode("particle_small", __particle_small);
  lit_slots = {{{.hash = 0xACE33D5D, .diffuse = 4, .constants = 6}, {.hash = 0xF5379F78, .diffuse = 3, .constants = 5}}};
  if (wrong_slots) lit_slots[1] = {.hash = 0xF5379F78, .diffuse = 4, .constants = 6};
  runtime.pictures = on ? std::span<const layer::PixelShaderSlots>(lit_slots) : std::span<const layer::PixelShaderSlots>();
  runtime.small_shader = on ? std::span<const uint8_t>(small_code) : std::span<const uint8_t>();
  runtime.objects = {};
}

static CardRig MakeCardRig(const LitBuild& build, UINT display_width, UINT display_height, UINT render_width, UINT render_height, const std::vector<float>& depth) {
  CardRig cards = {.rig = MakeAttilaRig(display_width, display_height, render_width, render_height, depth), .build = build, .bound_hash = build.hash};
  // The game's depth is bound read-only with the particles, its soft edges read it.
  const D3D11_DEPTH_STENCIL_VIEW_DESC read_only = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D, .Flags = D3D11_DSV_READ_ONLY_DEPTH};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(cards.rig.scene.texture.Get(), &read_only, cards.rig.scene.dsv.ReleaseAndGetAddressOf())));
  cards.card_vs = VertexShader((std::string("#define VERTEX\n") + CARD_SHADERS).c_str());
  cards.level_ps = PixelShader(CARD_SHADERS);
  const auto code = LitCode(build.name, build.code);
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, cards.lit_ps.GetAddressOf())));

  const D3D11_TEXTURE2D_DESC sheet_desc = {.Width = SHEET_SIZE, .Height = SHEET_SIZE, .MipLevels = 0, .ArraySize = 2, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                           .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS};
  ComPtr<ID3D11Texture2D> sheet;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&sheet_desc, nullptr, sheet.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(sheet.Get(), nullptr, cards.sheet.GetAddressOf())));
  std::vector<uint32_t> texels(static_cast<size_t>(SHEET_SIZE) * SHEET_SIZE, 0xE6CCCCCCu);
  context->UpdateSubresource(sheet.Get(), 0, nullptr, texels.data(), SHEET_SIZE * 4, 0);
  for (UINT y = 0; y < SHEET_SIZE; ++y) {
    for (UINT x = 0; x < SHEET_SIZE; ++x) {
      const float across = (static_cast<float>(x % 128) + 0.5f) / 128.f - 0.5f;
      const float down = (static_cast<float>(y % 128) + 0.5f) / 128.f - 0.5f;
      const float disc = std::clamp((0.45f - std::sqrt(across * across + down * down)) * 10.f, 0.f, 1.f);
      const auto colour = static_cast<uint32_t>(disc * 255.f);
      texels[static_cast<size_t>(y) * SHEET_SIZE + x] = colour * 0x00010101u | (static_cast<uint32_t>(disc * 153.f) << 24u);
    }
  }
  context->UpdateSubresource(sheet.Get(), D3D11CalcSubresource(0, 1, 11), nullptr, texels.data(), SHEET_SIZE * 4, 0);
  context->GenerateMips(cards.sheet.Get());
  cards.normals = PicturesView(MakePictures(nullptr).Get());

  D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, cards.linear.GetAddressOf())));
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, cards.other_sampler.GetAddressOf())));

  const std::array<float, 4> render = {static_cast<float>(render_width), static_cast<float>(render_height), DEPTH_A, DEPTH_B};
  cards.render = MakeBuffer(render.data(), sizeof(render));
  const std::vector<float> ones(1024, 1.f);
  cards.ones = MakeBuffer(ones.data(), static_cast<UINT>(ones.size() * sizeof(float)));
  std::vector<std::array<uint32_t, 4>> behaviours(EMITTERS);
  behaviours[SMOKE] = {0x20000u, 0u};
  behaviours[SPARK] = {0x20000u, 1u};
  behaviours[CRUSHED] = {0x420000u, 1u};
  behaviours[SOFT] = {0x820000u, 0u};
  cards.behaviours = MakeBuffer(behaviours.data(), EMITTERS * 16);
  std::vector<Float4> constants(EMITTERS * 7);
  constants[2560 + CRUSHED] = {1.f, 0.1f, 0.3f, 0.2f};
  constants[3072 + SOFT] = {40.f, 0.f, 0.f, 0.f};
  cards.emitter_constants = MakeBuffer(constants.data(), EMITTERS * 7 * 16);

  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD,
                           .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = 0x7};
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend, cards.blend.GetAddressOf())));
  return cards;
}

// The state of the game's lit particle draw of `cards`, all of them in one draw; the vertices.
static UINT SetCards(CardRig* cards, std::span<const Card> drawn, ID3D11RenderTargetView* target, ID3D11BlendState* blend) {
  const AttilaRig& rig = cards->rig;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(drawn.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                  .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(Card)};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = drawn.data()};
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, view.GetAddressOf())));
  context->OMSetRenderTargets(1, &target, rig.scene.dsv.Get());
  context->OMSetBlendState(blend, nullptr, 0xFFFFFFFFu);
  context->OMSetDepthStencilState(rig.depth_test.Get(), 0);
  context->RSSetViewports(1, &rig.viewport);
  context->RSSetState(nullptr);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(cards->card_vs.Get(), nullptr, 0);
  context->GSSetShader(nullptr, nullptr, 0);
  context->PSSetShader(cards->lit_ps.Get(), nullptr, 0);
  context->VSSetShaderResources(0, 1, view.GetAddressOf());
  context->VSSetConstantBuffers(0, 1, rig.camera.GetAddressOf());
  context->GSSetConstantBuffers(0, 1, rig.camera.GetAddressOf());
  context->VSSetConstantBuffers(2, 1, cards->render.GetAddressOf());
  // The pixel stage: every slot the two texts read, the add-on's own of the marking pass by objects of nobody's.
  std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants = {};
  constants[0] = rig.camera.Get();
  constants[6] = cards->ones.Get();
  constants[cards->build.constants - 1] = cards->behaviours.Get();
  constants[cards->build.constants] = cards->emitter_constants.Get();
  constants[particle_history::CONSTANTS_SLOT] = rig.sentinel.Get();
  constants[particle_history::CONSTANTS_SLOT + 1] = rig.quad.Get();
  constants[particle_history::CONSTANTS_SLOT + 2] = rig.quad.Get();
  constants[13] = cards->ones.Get();
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  std::array<ID3D11ShaderResourceView*, particle_history::KEPT_VIEWS> views = {};
  views[1] = rig.scene.srv.Get();
  views[cards->build.diffuse] = cards->pictures_bound ? cards->sheet.Get() : nullptr;
  views[cards->build.diffuse + 1] = cards->normals.Get();
  views[particle_history::VIEWS_SLOT] = cards->normals.Get();
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers;
  samplers.fill(cards->linear.Get());
  samplers[particle_history::SAMPLER_SLOT] = cards->other_sampler.Get();
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  return static_cast<UINT>(drawn.size() * 6);
}

// The lit particle draw of `drawn` through the layer's callback: whether the marking left every binding the draw needs as it was.
static bool bindings_kept = true;  // row 18c: over every card draw of the run

static void DrawCards(CardRig* cards, std::span<const Card> drawn) {
  static renodx::utils::state::internal::CommandListState<reshade::api::device_api::d3d11> bound;
  static renodx::utils::pipeline::PipelineInfo writer;
  writer.shader_details.assign(1, {.shader_hash = cards->bound_hash, .stage = reshade::api::pipeline_stage::pixel_shader});
  bound.snapshot.bound_pipeline_infos[renodx::utils::pipeline::GetShaderStageIndex(reshade::api::pipeline_stage::pixel_shader)] = &writer;
  const UINT vertices = SetCards(cards, drawn, cards->rig.light.rtv.Get(), cards->blend.Get());
  DrawContext command = {.cmd_list = &cards->rig.commands,
                         .arguments = {.vertex_count = vertices, .instance_count = 1},
                         .matched_shader_hash = 0xA7F257B5,
                         .bound_state_cache = &bound.handle};
  const auto result = layer::internal::OnParticleDraw(command);
  ComPtr<ID3D11PixelShader> pixel_shader;
  context->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11ShaderResourceView> view;
  context->PSGetShaderResources(particle_history::VIEWS_SLOT, 1, view.GetAddressOf());
  ComPtr<ID3D11SamplerState> sampler;
  context->PSGetSamplers(particle_history::SAMPLER_SLOT, 1, sampler.GetAddressOf());
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT reference = 1;
  context->OMGetDepthStencilState(depth_state.GetAddressOf(), &reference);
  bindings_kept = bindings_kept && pixel_shader == cards->lit_ps && view == cards->normals && sampler == cards->other_sampler
                  && depth_state == cards->rig.depth_test && reference == 0
                  && BoundPixelConstants(particle_history::CONSTANTS_SLOT + 1) == cards->rig.quad
                  && BoundPixelConstants(particle_history::CONSTANTS_SLOT + 2) == cards->rig.quad;
  context->Draw(vertices, 0);
  if (result.post_callback != nullptr) result.post_callback(command, nullptr);
  if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
  CheckGameState(cards->rig, cards->blend.Get());
}

static std::vector<Float4> CardFrame(CardRig* cards, float resolution, std::span<const Card> drawn, std::span<const Card> later = {}) {
  layer::half_resolution_row = resolution;
  return FrameOf(&cards->rig, [&] {
    DrawCards(cards, drawn);
    if (!later.empty()) DrawCards(cards, later);
  });
}

// The last frame's stencil of the pixels at full size.
static std::vector<uint8_t> ReadMarks() {
  ComPtr<ID3D11Resource> resource;
  layer::internal::runtime.objects.edges_target->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(resource.As(&texture)));
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  REQUIRE(desc.Format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<uint8_t> marks(static_cast<size_t>(desc.Width) * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    for (UINT x = 0; x < desc.Width; ++x) {
      marks[static_cast<size_t>(y) * desc.Width + x] = static_cast<const uint8_t*>(mapped.pData)[static_cast<size_t>(y) * mapped.RowPitch + x * 8 + 4];
    }
  }
  context->Unmap(staging.Get(), 0);
  return marks;
}

// One card alone at full size, the game's own shader and depth test: the pixels where it holds something (the shader kept them), and
// the level its picture is read at there.
struct Alone {
  std::vector<uint8_t> drawn;
  std::vector<float> level;
};
static Alone DrawAlone(CardRig* cards, const Card& card) {
  constexpr float UNTOUCHED[4] = {-9.f, -9.f, -9.f, -9.f};
  Alone alone;
  frame_history::Target target;
  REQUIRE(frame_history::MakeTarget(device.Get(), cards->rig.display_width, cards->rig.display_height, DXGI_FORMAT_R32G32B32A32_FLOAT, &target));
  for (const bool level : {false, true}) {
    context->ClearRenderTargetView(target.rtv.Get(), UNTOUCHED);
    const UINT vertices = SetCards(cards, {&card, 1}, target.rtv.Get(), nullptr);
    if (level) context->PSSetShader(cards->level_ps.Get(), nullptr, 0);
    context->Draw(vertices, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    for (const Float4& pixel : Read(target.srv.Get())) {
      if (level) {
        alone.level.push_back(pixel[0]);
      } else {
        alone.drawn.push_back(pixel[3] == UNTOUCHED[3] ? 0 : 1);
      }
    }
  }
  return alone;
}

constexpr std::array<const char*, 2> STEP_NAMES = {"Half", "Quarter"};
static void Say(const char* row, bool right, const std::string& text) {
  std::printf("%s %s: %s\n", row, right ? "right" : "WRONG", text.c_str());
  if (!right) ++failures;
}

static void TestSmallCards(const LitBuild& build) {
  constexpr UINT WIDTH = 256;
  constexpr UINT HEIGHT = 144;
  constexpr std::array<UINT, 4> BOX = {24, 96, 43, 114};
  std::vector<float> depth(static_cast<size_t>(WIDTH) * HEIGHT, DepthAt(30.f));
  for (UINT y = BOX[1]; y < BOX[3]; ++y) {
    for (UINT x = BOX[0]; x < BOX[2]; ++x) depth[static_cast<size_t>(y) * WIDTH + x] = DepthAt(0.6f);
  }
  layer::half_resolution_row = 0.f;
  UseSmallCards(true);
  auto cards = MakeCardRig(build, WIDTH, HEIGHT, WIDTH, HEIGHT, depth);
  for (const float resolution : {1.f, 2.f}) {
    const int scale = resolution == 1.f ? 2 : 4;
    const float limit = resolution == 1.f ? 2.f : 1.f;  // ATN's
    const float size = resolution == 1.f ? 1.f : 2.f;
    // A card turned away from the camera: its picture's level from limit - 1 at the left to limit + 1 at the right.
    Card tilted = MakeCard({182.f - 32.f * size, 0.f, 182.f + 32.f * size, 0.f}, 8.f, {0.6f, 0.2f, 0.4f, 0.5f}, SMOKE);
    for (size_t corner = 0; corner < 4; ++corner) {
      const bool right = (corner & 1) != 0;
      tilted.corners[corner][1] = 72.f + ((corner & 2) != 0 ? 1.f : -1.f) * (right ? 8.f : 32.f) * size;
      tilted.corners[corner][3] = right ? 4.f : 1.f;
    }
    Card spark = MakeCard({92.f, 80.f, 102.f, 90.f}, 5.f, {4.f, 2.f, 0.5f, 1.f}, SPARK);
    spark.mix = 0.5f;
    // Back to front.
    const std::array<Card, 8> drawn = {
        MakeCard({60.f, 60.f, 63.f, 63.f}, 12.f, {6.f, 3.f, 1.f, 1.f}, SPARK),        // a spark behind the smoke
        MakeCard({-22.f, -78.f, 278.f, 222.f}, 10.f, {0.7f, 0.6f, 0.5f, 0.6f}, SMOKE),  // the big smoke, over the whole picture
        tilted,
        spark,                                                                        // in front of the smoke
        MakeCard({96.25f, 65.f, 97.75f, 105.f}, 4.f, {1.f, 1.5f, 2.f, 1.f}, SMOKE),    // a streak of rain over it
        MakeCard({28.f, 100.f, 36.f, 108.f}, 3.f, {5.f, 5.f, 5.f, 1.f}, SPARK),        // behind the box
        MakeCard({80.f, 30.f, 85.f, 35.f}, 5.f, {1.f, 0.2f, 0.1f, 0.4f}, PLAIN),       // without a picture
        MakeCard({20.f, 20.f, 32.f, 32.f}, 5.f, {2.f, 2.f, 1.f, 1.f}, CRUSHED),
    };
    std::vector<uint8_t> sharp(depth.size());
    std::vector<uint8_t> tilted_edge(depth.size());
    size_t tilted_small = 0;
    size_t tilted_big = 0;
    for (size_t index = 0; index < drawn.size(); ++index) {
      const Alone alone = DrawAlone(&cards, drawn[index]);
      for (size_t pixel = 0; pixel < sharp.size(); ++pixel) {
        const bool is_small = alone.drawn[pixel] != 0 && (drawn[index].emitter == PLAIN || alone.level[pixel] > limit);
        if (is_small) sharp[pixel] = 1;
        if (index != 2) continue;
        (is_small ? tilted_small : tilted_big) += alone.drawn[pixel];
        const int x = static_cast<int>(pixel % WIDTH);
        const int y = static_cast<int>(pixel / WIDTH);
        for (int around = 0; around < 9; ++around) {
          const int px = std::clamp(x + (around % 3 - 1) * 2 * scale, 0, static_cast<int>(WIDTH) - 1);
          const int py = std::clamp(y + (around / 3 - 1) * 2 * scale, 0, static_cast<int>(HEIGHT) - 1);
          if (alone.drawn[static_cast<size_t>(py) * WIDTH + px] != alone.drawn[pixel]) tilted_edge[pixel] = 1;
        }
      }
    }
    const auto wanted = static_cast<size_t>(std::ranges::count(sharp, 1));
    CHECK(tilted_small > 100 && tilted_big > 100);
    const auto full = CardFrame(&cards, 0.f, drawn);
    std::array<size_t, 2> small_apart = {};
    float worst = 0.f;
    size_t compared = 0;
    size_t missing = 0;
    size_t extra = 0;
    for (const bool edges : {false, true}) {
      layer::edges_row = edges ? 1.f : 0.f;
      const auto picture = CardFrame(&cards, resolution, drawn);
      if (!edges) {
        const auto marks = ReadMarks();
        for (size_t pixel = 0; pixel < sharp.size(); ++pixel) {
          missing += (sharp[pixel] == 1 && marks[pixel] != 1) ? 1 : 0;
          extra += (sharp[pixel] == 0 && marks[pixel] != 0) ? 1 : 0;
        }
      }
      for (size_t pixel = 0; pixel < sharp.size(); ++pixel) {
        if (sharp[pixel] == 1) {
          small_apart[edges ? 1 : 0] += std::memcmp(&picture[pixel], &full[pixel], sizeof(Float4)) == 0 ? 0 : 1;
        } else if (edges && tilted_edge[pixel] == 0) {
          constexpr std::array<float, 3> STEP = {1.f / 64.f, 1.f / 64.f, 1.f / 32.f};  // R11G11B10's mantissas
          for (int channel = 0; channel < 3; ++channel) {
            const float apart = std::abs(picture[pixel][channel] - full[pixel][channel]) / (STEP[channel] * std::max(full[pixel][channel], 0.05f));
            worst = std::isfinite(apart) ? std::max(worst, apart) : 1e9f;
          }
          ++compared;
        }
      }
    }
    const std::string where = std::string(build.name) + " " + STEP_NAMES[scale / 4] + ", ";
    Say("16a", small_apart[0] == 0 && small_apart[1] == 0,
        where + std::to_string(wanted) + " pixels of small cards, " + std::to_string(small_apart[0]) + " / " + std::to_string(small_apart[1])
            + " of them not Full's to the bit (edges off / on)");
    Say("16b", worst <= 1.f && compared > 0, where + "the other " + std::to_string(compared) + " pixels at most " + std::to_string(worst) + " R11G11B10 steps from Full");
    Say("16c", missing == 0 && extra == 0, where + "marks: " + std::to_string(missing) + " missing, " + std::to_string(extra) + " too many");
    // The big smoke alone: as without small cards at all.
    layer::edges_row = 0.f;
    const auto alone = CardFrame(&cards, resolution, {&drawn[1], 1});
    const auto marks = ReadMarks();
    layer::half_resolution_row = 0.f;
    UseSmallCards(false);
    const auto without = CardFrame(&cards, resolution, {&drawn[1], 1});
    const bool same = std::memcmp(alone.data(), without.data(), alone.size() * sizeof(Float4)) == 0;
    Say("16d", same && std::ranges::count(marks, 0) == static_cast<ptrdiff_t>(marks.size()), where + "big smoke alone: no mark, the picture as without small cards");
    layer::edges_row = 1.f;
    layer::half_resolution_row = 0.f;
    UseSmallCards(true);
    CardFrame(&cards, 0.f, drawn);
  }
}

// An odd render (221 x 125 of a display of 336 x 190) under a layer of whole texels: 1.991 x 1.984 render pixels a texel at Half,
// 3.946 x 3.906 at Quarter.
static void TestTrueRatio(const LitBuild& build) {
  constexpr UINT DISPLAY_WIDTH = 336;
  constexpr UINT DISPLAY_HEIGHT = 190;
  constexpr int WIDTH = 221;
  constexpr int HEIGHT = 125;
  frame_history::render_width = WIDTH;
  frame_history::render_height = HEIGHT;
  constexpr size_t PIXELS = static_cast<size_t>(DISPLAY_WIDTH) * DISPLAY_HEIGHT;
  // How far the smoke lies from where Full has it, in render pixels: the light is a straight ramp along `axis`.
  const auto shift = [&](const std::vector<Float4>& picture, const std::vector<Float4>& full, int axis, int border) {
    float worst = 0.f;
    int sloped = 0;
    for (int y = border; y < HEIGHT - border; ++y) {
      for (int x = border; x < WIDTH - border; ++x) {
        const size_t index = static_cast<size_t>(y) * DISPLAY_WIDTH + x;
        const size_t step = axis == 0 ? 1 : DISPLAY_WIDTH;
        const float slope = 0.5f * (full[index + step][0] - full[index - step][0]);
        const float apart = std::abs(picture[index][0] - full[index][0]);
        if (!std::isfinite(apart)) return 1e9f;
        sloped += (slope != 0.f) ? 1 : 0;
        if (apart > 0.f) worst = std::max(worst, apart / std::abs(slope));
      }
    }
    if (4 * sloped > (WIDTH - 2 * border) * (HEIGHT - 2 * border)) return worst;
    std::printf("17. only %d pixels have a slope: nothing to compare\n", sloped);
    return 1e9f;
  };
  const auto black_rig = [&](const std::vector<float>& depth) {
    auto cards = MakeCardRig(build, DISPLAY_WIDTH, DISPLAY_HEIGHT, WIDTH, HEIGHT, depth);
    cards.rig.gradient_ps = PixelShader("float4 main() : SV_Target { return float4(0, 0, 0, 1); }");
    REQUIRE(frame_history::MakeTarget(device.Get(), DISPLAY_WIDTH, DISPLAY_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, &cards.rig.light));
    return cards;
  };
  for (const float resolution : {1.f, 2.f}) {
    const int scale = resolution == 1.f ? 2 : 4;
    const std::string where = std::string(build.name) + " " + STEP_NAMES[scale / 4] + ", ";
    layer::half_resolution_row = 0.f;
    UseSmallCards(true);
    // The layer's depth, a random scene's.
    {
      std::mt19937 random(17);
      std::uniform_real_distribution<float> unit(0.95f, 0.9995f);
      std::vector<float> depth(PIXELS);
      std::ranges::generate(depth, [&] { return unit(random); });
      auto cards = black_rig(depth);
      const Card cover = MakeCard({0.f, 0.f, WIDTH, HEIGHT}, 5.f, {0.7f, 0.6f, 0.5f, 0.6f}, SMOKE);
      CardFrame(&cards, resolution, {&cover, 1});
      const auto [exact, ties, texels] = LayerDepthRight(depth, DISPLAY_WIDTH, WIDTH, HEIGHT, scale);
      Say("17d", exact + ties == texels, where + std::to_string(exact) + " of " + std::to_string(texels) + " depth texels the CPU's farthest (" + std::to_string(ties) + " float ties)");
    }
    // A flat wall, the smoke's colour a ramp from left to right, then from top to bottom; also smoothed, five still frames.
    {
      auto cards = black_rig(std::vector<float>(PIXELS, DepthAt(30.f)));
      for (const int axis : {0, 1}) {
        Card ramp = MakeCard({0.f, 0.f, WIDTH, HEIGHT}, 10.f, {}, SMOKE);
        for (size_t corner = 0; corner < 4; ++corner) {
          const bool end = (axis == 0 ? (corner & 1) : (corner & 2)) != 0;
          const float value = end ? 1.f : -1.f;
          ramp.colours[corner] = {value, value, value, 0.5f};
        }
        const auto full = CardFrame(&cards, 0.f, {&ramp, 1});
        const float plain = shift(CardFrame(&cards, resolution, {&ramp, 1}), full, axis, 2 * scale);
        layer::smoothing_row = 1.f;
        const auto first = CardFrame(&cards, resolution, {&ramp, 1});
        const float smoothed = shift(first, full, axis, 2 * scale);
        size_t moved = 0;
        for (int frame = 0; frame < 4; ++frame) {
          const auto again = CardFrame(&cards, resolution, {&ramp, 1});
          for (size_t pixel = 0; pixel < PIXELS; ++pixel) moved += std::memcmp(&again[pixel], &first[pixel], sizeof(Float4)) == 0 ? 0 : 1;
        }
        layer::smoothing_row = 0.f;
        const std::string ramp_name = where + (axis == 0 ? "left to right" : "top to bottom");
        Say("17r", plain <= 0.1f, ramp_name + ": at most " + std::to_string(plain) + " render pixels from Full's place");
        Say("17s", smoothed <= 0.1f && moved == 0,
            ramp_name + ", smoothed: at most " + std::to_string(smoothed) + ", " + std::to_string(moved) + " pixels changed in four still frames");
      }
    }
    // The soft edge: a wall that runs away to the right, the smoke fading by its distance to it.
    {
      std::vector<float> depth(PIXELS);
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        depth[pixel] = DepthAt(14.f + 36.f * (static_cast<float>(pixel % DISPLAY_WIDTH) + 0.5f) / static_cast<float>(WIDTH));
      }
      auto cards = black_rig(depth);
      const Card soft = MakeCard({0.f, 0.f, WIDTH, HEIGHT}, 10.f, {1.f, 1.f, 1.f, 0.5f}, SOFT);
      const auto full = CardFrame(&cards, 0.f, {&soft, 1});
      const float moved = shift(CardFrame(&cards, resolution, {&soft, 1}), full, 0, 2 * scale);
      Say("17e", moved <= 0.25f, where + "soft edge: at most " + std::to_string(moved) + " render pixels from Full's place");
    }
  }
  layer::half_resolution_row = 0.f;
  frame_history::render_width = 0;
  frame_history::render_height = 0;
}

// Small cards stay in the layer wherever their marks can't be made, and a second draw loses none of the first's.
static void TestSmallCardsWiring(const LitBuild& build) {
  constexpr UINT WIDTH = 128;
  constexpr UINT HEIGHT = 96;
  auto& runtime = layer::internal::runtime;
  const std::array<Card, 2> drawn = {MakeCard({-22.f, -78.f, 278.f, 222.f}, 10.f, {0.7f, 0.6f, 0.5f, 0.6f}, SMOKE),
                                     MakeCard({40.f, 40.f, 46.f, 46.f}, 5.f, {4.f, 2.f, 0.5f, 1.f}, SPARK)};
  auto cards = MakeCardRig(build, WIDTH, HEIGHT, WIDTH, HEIGHT, std::vector<float>(static_cast<size_t>(WIDTH) * HEIGHT, DepthAt(30.f)));
  const auto level = [&] { return runtime.objects.history.uploaded.small_level; };
  layer::half_resolution_row = 0.f;
  UseSmallCards(false);
  const auto today = CardFrame(&cards, 1.f, drawn);
  layer::half_resolution_row = 0.f;
  UseSmallCards(true);
  const auto marked = CardFrame(&cards, 1.f, drawn);
  bool right = level() < NO_SMALL_CARDS && std::memcmp(marked.data(), today.data(), today.size() * sizeof(Float4)) != 0;
  const auto as_today = [&](const char* name) {
    const auto picture = CardFrame(&cards, 1.f, drawn);
    const bool same = level() == NO_SMALL_CARDS && std::memcmp(picture.data(), today.data(), today.size() * sizeof(Float4)) == 0;
    if (!same) std::printf("18a. %s: small level %g, or another picture than before\n", name, level());
    right = right && same;
  };
  cards.bound_hash = 0x12345678;
  as_today("a pixel shader not in the list");
  cards.bound_hash = build.hash;
  runtime.objects.edges_target.Reset();
  runtime.objects.edges_again.Failed(runtime.frame);
  layer::edges_row = 0.f;
  layer::half_resolution_row = 1.f;
  as_today("no target for the marks");
  layer::edges_row = 1.f;
  runtime.objects.edges_again = {};
  // Nothing bound where the pictures are: no card shows, and none is left out.
  cards.pictures_bound = false;
  CardFrame(&cards, 1.f, drawn);
  right = right && level() == NO_SMALL_CARDS;
  cards.pictures_bound = true;
  Say("18a", right, std::string(build.name) + ": another shader, no pictures, no target: every card in the layer, the picture as before");

  // A second draw: a small card of one colour that no mark is under, 12 pixels wide.
  const Card later = MakeCard({80.f, 60.f, 92.f, 72.f}, 5.f, {2.f, 1.f, 3.f, 0.5f}, SMOKE);
  const auto full = CardFrame(&cards, 0.f, drawn, {&later, 1});
  const auto both = CardFrame(&cards, 1.f, drawn, {&later, 1});
  CardFrame(&cards, 1.f, drawn, {&later, 1});
  const size_t middle = static_cast<size_t>(66) * WIDTH + 86;
  const size_t in_spark = static_cast<size_t>(43) * WIDTH + 43;
  const bool there = std::abs(both[middle][0] - full[middle][0]) <= full[middle][0] / 64.f;
  const bool first_there = std::memcmp(&both[in_spark], &full[in_spark], sizeof(Float4)) == 0;
  const size_t lines = LogCount("a second particle draw in a frame");
  Say("18b", there && first_there && lines == 1,
      std::string(build.name) + ": two draws: the second's small card " + std::to_string(both[middle][0]) + " (Full " + std::to_string(full[middle][0])
          + "), the first's spark " + (first_there ? "Full's" : "not Full's") + ", " + std::to_string(lines) + " log line");
  layer::half_resolution_row = 0.f;
  CardFrame(&cards, 0.f, drawn);
}

static void TestCards() {
  const std::array<LitBuild, 2> builds = {{{"0xACE33D5D", 0xACE33D5D, 4, 6, 3, __0xACE33D5D}, {"0xF5379F78", 0xF5379F78, 3, 5, 2, __0xF5379F78}}};
  for (const LitBuild& build : builds) TestSmallCards(build);
  TestTrueRatio(builds[0]);
  TestSmallCardsWiring(builds[0]);
  Say("18c", bindings_kept, "the game's shader, view, sampler, depth state and constants as they were at every card draw");
  layer::half_resolution_row = 0.f;
  UseSmallCards(false);
  context->ClearState();
}

#endif

// ---- --time: the passes on the hardware GPU at 4K (timestamps around them; median of 60 frames).
struct GpuTimer {
  ComPtr<ID3D11Query> disjoint;
  std::array<ComPtr<ID3D11Query>, 4> stamps;
  std::array<bool, 4> used = {};
  GpuTimer() {
    const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
    REQUIRE(SUCCEEDED(device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf())));
    const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
    for (auto& stamp : stamps) REQUIRE(SUCCEEDED(device->CreateQuery(&stamp_desc, stamp.GetAddressOf())));
  }
  void Begin() {
    used = {};
    context->Begin(disjoint.Get());
  }
  // Milliseconds from stamp 0 to each stamp (negative: not stamped), or none when the clock jumped.
  std::array<double, 4> End() {
    context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) != S_OK) {}
    std::array<double, 4> times = {-1.0, -1.0, -1.0, -1.0};
    if (clock.Disjoint) return times;
    std::array<UINT64, 4> ticks = {};
    for (size_t index = 0; index < stamps.size(); ++index) {
      if (!used[index]) continue;
      while (context->GetData(stamps[index].Get(), &ticks[index], sizeof(UINT64), 0) != S_OK) {}
      times[index] = static_cast<double>(ticks[index] - ticks[0]) * 1000.0 / static_cast<double>(clock.Frequency);
    }
    return times;
  }
};
static void Stamp(GpuTimer* timer, size_t index) {
  if (timer == nullptr) return;
  context->End(timer->stamps[index].Get());
  timer->used[index] = true;
}
static double Median(std::vector<double> values) {
  std::ranges::sort(values);
  return values.empty() ? 0.0 : values[values.size() / 2];
}

static void TimePasses(const char* dump) {
  MakeDevice();
  GpuTimer timer;
  constexpr int FRAMES = 60;
#ifdef PARTICLE_TEST_WH3
  auto rig = MakeCompositeRig(dump, 3840, 2160);
  const auto in = UploadComposite(RandomInputs(3840, 2160, 30.f, 3));
  for (const bool smoothing : {false, true}) {
    std::vector<double> resolve;
    std::vector<double> composite;
    for (int frame = 0; frame < FRAMES + 5; ++frame) {
      timer.Begin();
      RunComposite(&rig, smoothing, in, false, &timer);
      const auto times = timer.End();
      if (frame >= 5 && times[2] >= 0.0) {
        resolve.push_back(times[1]);
        composite.push_back(times[2] - times[1]);
      }
    }
    std::printf("time, 4K (half layer 1920 x 1080), %s: resolve %.3f ms, composite %.3f ms\n", smoothing ? "smoothed" : "the game's",
                Median(resolve), Median(composite));
  }
#else
  (void)dump;
  // A flat wall, and one with a near post every 32 pixels (4 wide: the outlines' worst case for Full-Resolution Particle Edges).
  std::vector<float> posts(3840 * 2160, DepthAt(30.f));
  for (size_t index = 0; index < posts.size(); ++index) {
    if ((index % 3840) % 32 < 4) posts[index] = DepthAt(0.6f);
  }
  for (const bool with_posts : {false, true}) {
  auto rig = MakeAttilaRig(3840, 2160, 3840, 2160, with_posts ? posts : std::vector<float>(3840 * 2160, DepthAt(30.f)));
  std::vector<Particle> smoke(100, Particle{{0, 0, 3840, 2160}, {0.5f, 0.45f, 0.4f, 0.05f}, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA});
  struct Mode {
    float resolution;
    float smoothing;
    float edges;
    const char* name;
  };
  for (const Mode& mode : {Mode{0.f, 0.f, 1.f, "full size"}, Mode{1.f, 0.f, 0.f, "half size"}, Mode{1.f, 0.f, 1.f, "half size, edges"},
                           Mode{1.f, 1.f, 1.f, "half size smoothed, edges"}, Mode{2.f, 0.f, 0.f, "quarter size"},
                           Mode{2.f, 0.f, 1.f, "quarter size, edges"}}) {
    if (!with_posts && mode.resolution == 0.f) continue;
    layer::half_resolution_row = mode.resolution;
    layer::smoothing_row = mode.smoothing;
    layer::edges_row = mode.edges;
    std::vector<double> open;
    std::vector<double> draws;
    std::vector<double> close;
    for (int frame = 0; frame < FRAMES + 5; ++frame) {
      timer.Begin();
      AttilaFrame(&rig, smoke, true, nullptr, false, &timer);
      const auto times = timer.End();
      if (frame >= 5 && times[3] >= 0.0) {
        open.push_back(times[1]);
        draws.push_back(times[2] - times[1]);
        close.push_back(times[3] - times[2]);
      }
    }
    std::printf("time, 4K, 100 full-screen particles, %s, %s: layer opened %.3f ms, particles %.3f ms, layer in %.3f ms\n",
                with_posts ? "a post every 32 pixels" : "a flat wall", mode.name, Median(open), Median(draws), Median(close));
  }
  layer::half_resolution_row = 0.f;
  layer::smoothing_row = 0.f;
  layer::edges_row = 1.f;
  AttilaFrame(&rig, {}, true, nullptr, false);
  }
#endif
}

int main(int argc, char** argv) {
  const char* dump = nullptr;
  bool time = false;
  bool sheets_alone = false;
  bool cards_alone = false;
  for (int index = 1; index < argc; ++index) {
    if (std::strcmp(argv[index], "--time") == 0) {
      time = true;
    } else if (std::strcmp(argv[index], "--sheets") == 0) {
      sheets_alone = true;
    } else if (std::strcmp(argv[index], "--cards") == 0) {
      cards_alone = true;
#ifndef PARTICLE_TEST_WH3
    } else if (std::strcmp(argv[index], "--lit") == 0 && index + 1 < argc) {
      lit_folder = argv[++index];
    } else if (std::strcmp(argv[index], "--wrong-slots") == 0) {
      wrong_slots = true;
#endif
    } else {
      dump = argv[index];
    }
  }
  MakeDevice();
#ifdef PARTICLE_TEST_WH3
  std::printf("Warhammer III\n");
  REQUIRE(dump != nullptr);
#else
  std::printf("Attila\n");
#endif
  if (!sheets_alone && !cards_alone) TestResolve();
#ifdef PARTICLE_TEST_WH3
  TestComposite(dump);
  TestHeldDraw();
#else
  if (!sheets_alone && !cards_alone) TestLayer();
  if (!cards_alone) TestSheets();
  if (!sheets_alone) TestCards();
#endif
  if (time) TimePasses(dump);
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
