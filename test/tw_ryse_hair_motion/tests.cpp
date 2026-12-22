// The blended hair's motion for the upscalers (src/games/rysesonofrome/hair_motion.hpp, hair_motion.hlsli, 0x52594501), on the
// graphics card with the game's own shader bytes: its vertex shaders with last frame's place (0x3DB208A3 skinned,
// 0x26CC1544 morphed, 0xB846F855 rigid) and its two hair motion pixel shaders (0xCE8ADDAF, 0x27346B2F).
// One hair card (a texture of alpha 0, 0.3, 0.6 and 1) before a far wall, partly behind a near one; reversed depth, jitter.
// The truth is computed here in double from the matrices without jitter: the card's place under each pixel, a frame before.
// Bars, set before the first run:
// B1 the hair moves: 0x52594501's motion within 0.01 pixel + 1/1024 of its length (two roundings to 16-bit floats).
// B2 where the hair does not count (alpha under the limit, beside it, behind the near wall): motion and depth bit for bit as
//    without hair.
// B3 the upscaler's depth where it counts: the hair's own within 1e-6.
// B4 still hair while the camera moves: the camera's motion at the hair's place, B1's bar. No hair drawn this frame: every
//    output bit for bit the shader's from before (with -OldShader).
// B5 the game's own motion draw after ours: its picture bit for bit the same as without ours, also with a depth test that ours
//    would fail had it written depth; the depth buffer is the same after ours.
// B6 after ours every binding is the one from before.
// Controls: `--no-last-bones` (last frame's bones and matrices = this frame's) must fail; so must the headers and shaders that
// faults.py spoils. The game's own packed motion read as motion must miss B1's bar.
// Arguments: the folder with the game's csos, the folder with ours (0x52594501, 07, 08; old_0x52594501 if there), [--no-last-bones |
// --no-zoom | --taa-last-projection].
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/camera_zoom.hpp"
#include "src/games/rysesonofrome/hair_motion.hpp"

using Microsoft::WRL::ComPtr;

namespace {

int failures = 0;

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
      ++failures;                                              \
    }                                                          \
  } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr double NEAR_PLANE = 0.25;
constexpr double FAR_PLANE = 2000.0;
constexpr double CARD_WIDTH = 2.0;
constexpr double CARD_HEIGHT = 1.0;
constexpr double WALL_DISTANCE = 20.0;
constexpr double NEAR_WALL_DISTANCE = 1.5;     // from NEAR_WALL_LEFT to the right: over a part of the card's solid quarter
constexpr UINT NEAR_WALL_LEFT = WIDTH * 5 / 8;
constexpr std::array<float, 4> ALPHAS = {0.f, 0.3f, 0.6f, 1.f};
constexpr float THIN_HAIR_THRESHOLD = 0.4f;

using Matrix = std::array<std::array<double, 4>, 4>;  // column vectors: M * p
using Point = std::array<double, 4>;

Matrix operator*(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) result[row][column] += a[row][k] * b[k][column];
    }
  }
  return result;
}

Point operator*(const Matrix& m, const Point& p) {
  Point result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t k = 0; k < 4; ++k) result[row] += m[row][k] * p[k];
  }
  return result;
}

Matrix Identity() { return {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}; }

Matrix Move(double x, double y, double z) {
  Matrix m = Identity();
  m[0][3] = x;
  m[1][3] = y;
  m[2][3] = z;
  return m;
}

// Around a unit quaternion (x, y, z, w).
Matrix Turn(const Point& q) {
  const auto [x, y, z, w] = q;
  Matrix m = Identity();
  m[0] = {1 - (2 * ((y * y) + (z * z))), 2 * ((x * y) - (z * w)), 2 * ((x * z) + (y * w)), 0};
  m[1] = {2 * ((x * y) + (z * w)), 1 - (2 * ((x * x) + (z * z))), 2 * ((y * z) - (x * w)), 0};
  m[2] = {2 * ((x * z) - (y * w)), 2 * ((y * z) + (x * w)), 1 - (2 * ((x * x) + (y * y))), 0};
  return m;
}

Point Quaternion(double x, double y, double z, double angle) {
  const double scale = std::sin(angle / 2) / std::sqrt((x * x) + (y * y) + (z * z));
  return {x * scale, y * scale, z * scale, std::cos(angle / 2)};
}

// A bone as the game's dual quaternion: the turn, then the move.
struct Bone {
  Point turn = {0, 0, 0, 1};
  std::array<double, 3> move = {};

  [[nodiscard]] Matrix ToMatrix() const { return Move(move[0], move[1], move[2]) * Turn(turn); }

  [[nodiscard]] std::array<std::array<float, 4>, 2> ToConstants() const {
    const auto [x, y, z, w] = turn;
    const auto [a, b, c] = move;
    const std::array<double, 4> dual = {
        0.5 * ((a * w) + (b * z) - (c * y)),
        0.5 * ((b * w) + (c * x) - (a * z)),
        0.5 * ((c * w) + (a * y) - (b * x)),
        -0.5 * ((a * x) + (b * y) + (c * z)),
    };
    std::array<std::array<float, 4>, 2> constants;
    for (size_t index = 0; index < 4; ++index) {
      constants[0][index] = static_cast<float>(turn[index]);
      constants[1][index] = static_cast<float>(dual[index]);
    }
    return constants;
  }
};

// Reversed depth: 1 at the near plane, 0 at the far one; view forward is +z. `jitter`: NDC. `degrees`: the view's height.
Matrix Projection(const std::array<double, 2>& jitter, double degrees) {
  const double up = 1 / std::tan(degrees * std::numbers::pi / 360);
  Matrix m = {};
  m[0] = {up * HEIGHT / WIDTH, 0, jitter[0], 0};
  m[1] = {0, up, jitter[1], 0};
  m[2] = {0, 0, -NEAR_PLANE / (FAR_PLANE - NEAR_PLANE), NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE)};
  m[3] = {0, 0, 1, 0};
  return m;
}

struct Eye {
  std::array<double, 3> position;
  Point turn;

  // Without the position: the game's objects are camera relative.
  [[nodiscard]] Matrix ViewZero() const {
    const Matrix axes = Turn(turn);
    Matrix view = Identity();
    for (size_t row = 0; row < 3; ++row) {
      for (size_t column = 0; column < 3; ++column) view[row][column] = axes[column][row];
    }
    return view;
  }
  [[nodiscard]] Matrix View() const { return ViewZero() * Move(-position[0], -position[1], -position[2]); }
};

struct Vertex {
  std::array<float, 3> position;
  std::array<float, 2> uv;
  std::array<float, 4> unused;
  std::array<float, 4> weights;
  std::array<uint8_t, 4> bones;
  std::array<float, 3> morph;
};

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08lx\n", what, static_cast<unsigned long>(result));
  std::exit(2);
}

// Every binding hair_motion.hpp could touch.
struct Bindings {
  std::vector<ComPtr<IUnknown>> objects;
  std::vector<uint8_t> values;

  explicit Bindings(ID3D11DeviceContext* context) {
    const auto keep = [this](IUnknown* object) { objects.emplace_back().Attach(object); };
    const auto keep_value = [this](const auto& value) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
      values.insert(values.end(), bytes, bytes + sizeof(value));
    };
    ID3D11PixelShader* pixel_shader = nullptr;
    context->PSGetShader(&pixel_shader, nullptr, nullptr);
    keep(pixel_shader);
    ID3D11VertexShader* vertex_shader = nullptr;
    context->VSGetShader(&vertex_shader, nullptr, nullptr);
    keep(vertex_shader);
    std::array<ID3D11RenderTargetView*, 8> targets = {};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(8, targets.data(), &depth);
    for (auto* target : targets) keep(target);
    keep(depth);
    ID3D11BlendState* blend = nullptr;
    std::array<float, 4> factor = {};
    UINT mask = 0;
    context->OMGetBlendState(&blend, factor.data(), &mask);
    keep(blend);
    keep_value(factor);
    keep_value(mask);
    ID3D11DepthStencilState* depth_state = nullptr;
    UINT reference = 0;
    context->OMGetDepthStencilState(&depth_state, &reference);
    keep(depth_state);
    keep_value(reference);
    std::array<ID3D11ShaderResourceView*, 16> views = {};
    context->PSGetShaderResources(0, 16, views.data());
    for (auto* view : views) keep(view);
    std::array<ID3D11Buffer*, 14> buffers = {};
    context->PSGetConstantBuffers(0, 14, buffers.data());
    for (auto* buffer : buffers) keep(buffer);
    std::array<ID3D11SamplerState*, 16> samplers = {};
    context->PSGetSamplers(0, 16, samplers.data());
    for (auto* sampler : samplers) keep(sampler);
    ID3D11RasterizerState* rasterizer = nullptr;
    context->RSGetState(&rasterizer);
    keep(rasterizer);
    std::array<D3D11_VIEWPORT, 16> viewports = {};
    UINT count = 16;
    context->RSGetViewports(&count, viewports.data());
    keep_value(viewports);
    keep_value(count);
  }

  bool operator==(const Bindings& other) const = default;
};

struct Test {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;

  ComPtr<ID3D11Buffer> Buffer(const void* data, size_t bytes, UINT bind) const {
    std::vector<uint8_t> padded((bytes + 15) & ~size_t{15}, 0);
    std::memcpy(padded.data(), data, bytes);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    ComPtr<ID3D11Buffer> buffer;
    Need(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "buffer");
    return buffer;
  }
  ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) const { return Buffer(values.data(), values.size() * sizeof(float), D3D11_BIND_CONSTANT_BUFFER); }

  ComPtr<ID3D11ShaderResourceView> Picture(const void* data, UINT width, UINT height, DXGI_FORMAT format, UINT bytes) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * bytes};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Need(device->CreateTexture2D(&desc, &initial, texture.GetAddressOf()), "picture");
    Need(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "picture view");
    return view;
  }

  struct Target {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> view;
  };
  Target RenderTarget(DXGI_FORMAT format) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Target target;
    Need(device->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()), "target");
    Need(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.view.GetAddressOf()), "target view");
    return target;
  }

  std::vector<uint8_t> Read(ID3D11Texture2D* texture, UINT bytes) const {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Need(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "staging");
    context->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<uint8_t> pixels(size_t{WIDTH} * HEIGHT * bytes);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(pixels.data() + (size_t{y} * WIDTH * bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{WIDTH} * bytes);
    }
    context->Unmap(staging.Get(), 0);
    return pixels;
  }

  ComPtr<ID3DBlob> Compile(std::string_view code, const char* target) const {
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    const HRESULT result = D3DCompile(code.data(), code.size(), target, nullptr, nullptr, "main", target, 0, 0, blob.GetAddressOf(), errors.GetAddressOf());
    if (errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    Need(result, "a shader of the test");
    return blob;
  }
};

float Half(uint16_t bits) {
  const uint32_t exponent = (bits >> 10) & 31;
  const float mantissa = static_cast<float>(bits & 1023);
  const float value = (exponent == 0) ? std::ldexp(mantissa, -24) : std::ldexp(1024.f + mantissa, static_cast<int>(exponent) - 25);
  return ((bits & 0x8000) != 0) ? -value : value;
}

template <typename Value>
Value At(const std::vector<uint8_t>& pixels, size_t index) {
  Value value;
  std::memcpy(&value, pixels.data() + (index * sizeof(Value)), sizeof(Value));
  return value;
}

void Append(std::vector<float>* values, const Matrix& m, size_t rows = 4) {
  for (size_t row = 0; row < rows; ++row) {
    for (const double value : m[row]) values->push_back(static_cast<float>(value));
  }
}

enum class Mesh { SKINNED, MORPHED, RIGID };

struct Case {
  const char* name;
  Mesh mesh;
  size_t shader;  // hair_motion.hpp's SHADERS
  bool hair_moves;
  bool camera_moves;
  float alpha_test;   // the second pixel shader's PBAlphaTest.w
  float thin_threshold;  // the first one's
  double degrees = 60;       // the camera's view
  double last_degrees = 60;  // last frame's: another one is a zoom
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: ryse_hair_motion.exe <the game's csos> <our csos> [--no-last-bones | --no-zoom | --taa-last-projection]\n");
    return 2;
  }
  const std::filesystem::path game_folder = argv[1];
  const std::filesystem::path our_folder = argv[2];
  const std::string_view fault = (argc > 3 ? argv[3] : "");
  const bool no_last_bones = fault == "--no-last-bones";
  const bool no_zoom = fault == "--no-zoom";  // the upscalers' motion as before camera_zoom.hpp
  const bool taa_last_projection = fault == "--taa-last-projection";
  const auto game_code = [&](std::string_view name) {
    auto code = ReadFile(game_folder / name);
    if (code.empty()) {
      std::printf("missing: the game's %.*s\n", static_cast<int>(name.size()), name.data());
      std::exit(2);
    }
    return code;
  };
  const auto prepare_code = ReadFile(our_folder / "0x52594501.cso");
  const std::array<std::vector<char>, 2> hair_codes = {ReadFile(our_folder / "0x52594507.cso"), ReadFile(our_folder / "0x52594508.cso")};
  const auto old_code = ReadFile(our_folder / "old_0x52594501.cso");
  if (prepare_code.empty() || hair_codes[0].empty() || hair_codes[1].empty()) {
    std::printf("missing: our csos\n");
    return 2;
  }
  const auto bytes_of = [](const std::vector<char>& code) { return std::span(reinterpret_cast<const uint8_t*>(code.data()), code.size()); };

  Test test;
  Need(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, test.device.GetAddressOf(),
                         nullptr, test.context.GetAddressOf()),
       "device");
  auto* device = test.device.Get();
  auto* context = test.context.Get();

  // The game's shaders and their vertices.
  const std::array<std::vector<char>, 3> vertex_codes = {game_code("0x3DB208A3.vs_5_0.cso"), game_code("0x26CC1544.vs_5_0.cso"),
                                                         game_code("0xB846F855.vs_5_0.cso")};
  std::array<ComPtr<ID3D11VertexShader>, 3> vertex_shaders;
  std::array<ComPtr<ID3D11InputLayout>, 3> layouts;
  const auto element = [](const char* semantic, UINT index, DXGI_FORMAT format, size_t offset) {
    return D3D11_INPUT_ELEMENT_DESC{.SemanticName = semantic, .SemanticIndex = index, .Format = format, .AlignedByteOffset = static_cast<UINT>(offset),
                                    .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA};
  };
  const std::array<D3D11_INPUT_ELEMENT_DESC, 8> elements = {{
      element("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(Vertex, position)),
      element("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, offsetof(Vertex, uv)),
      element("COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, unused)),
      element("TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, unused)),
      element("BINORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, unused)),
      element("BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, weights)),
      element("BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, offsetof(Vertex, bones)),
      element("POSITION", 3, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(Vertex, morph)),
  }};
  for (size_t index = 0; index < vertex_codes.size(); ++index) {
    const auto& code = vertex_codes[index];
    Need(device->CreateVertexShader(code.data(), code.size(), nullptr, vertex_shaders[index].GetAddressOf()), "the game's vs");
    Need(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), layouts[index].GetAddressOf()), "input layout");
  }
  std::array<ComPtr<ID3D11PixelShader>, 2> game_pixel_shaders;
  for (size_t index = 0; index < 2; ++index) {
    const auto code = game_code((index == 0) ? "0xCE8ADDAF.ps_5_0.cso" : "0x27346B2F.ps_5_0.cso");
    Need(device->CreatePixelShader(code.data(), code.size(), nullptr, game_pixel_shaders[index].GetAddressOf()), "the game's ps");
  }
  ComPtr<ID3D11PixelShader> prepare_shader;
  Need(device->CreatePixelShader(prepare_code.data(), prepare_code.size(), nullptr, prepare_shader.GetAddressOf()), "0x52594501");
  ComPtr<ID3D11PixelShader> old_shader;
  if (!old_code.empty()) Need(device->CreatePixelShader(old_code.data(), old_code.size(), nullptr, old_shader.GetAddressOf()), "the old 0x52594501");

  // The walls' depth, and the pass over the whole picture with the game's inputs (uv, view ray to the far plane).
  const auto wall_vs = test.Compile("cbuffer C : register(b0) { float4 box; float4 z; };\n"
                                    "float4 main(uint id : SV_VertexID) : SV_Position {\n"
                                    "  return float4(lerp(box.xy, box.zw, float2(id & 1, id >> 1)), z.x, 1.f);\n}\n",
                                    "vs_5_0");
  const auto taa_vs = test.Compile("cbuffer C : register(b0) { row_major float4x4 rays; };\n"
                                   "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 uv : TEXCOORD0, out float4 ray : TEXCOORD1) {\n"
                                   "  const float2 at = float2((id << 1) & 2, id & 2);\n"
                                   "  position = float4(at * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);\n"
                                   "  uv = float4(at, at);\n  ray = mul(rays, float4(position.xy, 1.f, 0.f));\n}\n",
                                   "vs_5_0");
  ComPtr<ID3D11VertexShader> wall_shader;
  ComPtr<ID3D11VertexShader> taa_shader;
  Need(device->CreateVertexShader(wall_vs->GetBufferPointer(), wall_vs->GetBufferSize(), nullptr, wall_shader.GetAddressOf()), "wall vs");
  Need(device->CreateVertexShader(taa_vs->GetBufferPointer(), taa_vs->GetBufferSize(), nullptr, taa_shader.GetAddressOf()), "whole picture vs");

  const auto pixel_count = size_t{WIDTH} * HEIGHT;
  const auto wall_at = [](UINT x) { return (x >= NEAR_WALL_LEFT) ? NEAR_WALL_DISTANCE : WALL_DISTANCE; };
  std::vector<float> linear_depth(pixel_count);
  for (size_t index = 0; index < pixel_count; ++index) linear_depth[index] = static_cast<float>(wall_at(static_cast<UINT>(index % WIDTH)) / FAR_PLANE);
  const auto linear_depth_view = test.Picture(linear_depth.data(), WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 4);
  const std::vector<uint32_t> nothing(pixel_count, 0);
  const auto still_view = test.Picture(nothing.data(), WIDTH, HEIGHT, DXGI_FORMAT_R16G16_UNORM, 4);
  constexpr UINT OBJECT_ROWS = 200;  // from the top: a moving object with the game's packed motion (a zoom's cases)
  const std::vector<uint32_t> grey(pixel_count, 0xFF808080);
  const auto color_view = test.Picture(grey.data(), WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, 4);
  std::array<std::array<float, 4>, 4> hair_texels = {};
  for (size_t index = 0; index < 4; ++index) hair_texels[index] = {0.5f, 0.5f, 0.5f, ALPHAS[index]};
  const auto hair_view = test.Picture(hair_texels.data(), 4, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16);

  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth_view;
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  const D3D11_DEPTH_STENCIL_VIEW_DESC depth_view_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  Need(device->CreateTexture2D(&depth_desc, nullptr, depth_texture.GetAddressOf()), "depth");
  Need(device->CreateDepthStencilView(depth_texture.Get(), &depth_view_desc, depth_view.GetAddressOf()), "depth view");
  const auto depth_state = [&](D3D11_COMPARISON_FUNC compare, bool write) {
    CD3D11_DEPTH_STENCIL_DESC desc(D3D11_DEFAULT);
    desc.DepthFunc = compare;
    desc.DepthWriteMask = (write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO);
    ComPtr<ID3D11DepthStencilState> state;
    Need(device->CreateDepthStencilState(&desc, state.GetAddressOf()), "depth state");
    return state;
  };
  const auto walls_state = depth_state(D3D11_COMPARISON_ALWAYS, true);
  const auto read_state = depth_state(D3D11_COMPARISON_GREATER_EQUAL, false);
  const auto strict_state = depth_state(D3D11_COMPARISON_GREATER, true);
  CD3D11_RASTERIZER_DESC rasterizer_desc(D3D11_DEFAULT);
  rasterizer_desc.CullMode = D3D11_CULL_NONE;
  ComPtr<ID3D11RasterizerState> rasterizer;
  Need(device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf()), "rasterizer");
  CD3D11_BLEND_DESC blend_desc(D3D11_DEFAULT);
  blend_desc.RenderTarget[0].BlendEnable = TRUE;
  blend_desc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
  blend_desc.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
  ComPtr<ID3D11BlendState> blend;
  Need(device->CreateBlendState(&blend_desc, blend.GetAddressOf()), "blend");
  CD3D11_SAMPLER_DESC sampler_desc(D3D11_DEFAULT);
  sampler_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  ComPtr<ID3D11SamplerState> sampler;
  Need(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "sampler");

  const auto game_target = test.RenderTarget(DXGI_FORMAT_R16G16B16A16_FLOAT);
  // Motion Vector Precision: 16 and 32 bits.
  const auto depth_output = test.RenderTarget(DXGI_FORMAT_R32_FLOAT);
  const std::array<Test::Target, 2> motion_outputs = {test.RenderTarget(DXGI_FORMAT_R16G16_FLOAT), test.RenderTarget(DXGI_FORMAT_R32G32_FLOAT)};
  const auto color_output = test.RenderTarget(DXGI_FORMAT_R16G16B16A16_FLOAT);
  struct Prepared {
    std::vector<uint8_t> depth;
    std::vector<std::array<float, 2>> motion;  // pixels
    std::vector<uint8_t> color;

    bool operator==(const Prepared&) const = default;
  };

  // The card: 16 x 8 cells, its texture's four alphas side by side. Every vertex hangs on the same two bones.
  constexpr std::array<double, 3> MORPH = {0.03, -0.02, 0.05};
  std::vector<Vertex> vertices;
  std::vector<uint16_t> indices;
  for (int row = 0; row <= 8; ++row) {
    for (int column = 0; column <= 16; ++column) {
      const float u = static_cast<float>(column) / 16.f;
      const float v = static_cast<float>(row) / 8.f;
      vertices.push_back({
          .position = {static_cast<float>((u - 0.5) * CARD_WIDTH), static_cast<float>((v - 0.5) * CARD_HEIGHT), 0.f},
          .uv = {u, v},
          .unused = {1.f, 0.f, 0.f, 1.f},
          .weights = {0.75f, 0.25f, 0.f, 0.f},
          .bones = {5, 9, 0, 0},
          .morph = {static_cast<float>(MORPH[0]), static_cast<float>(MORPH[1]), static_cast<float>(MORPH[2])},
      });
      if (row == 8 || column == 16) continue;
      const auto at = static_cast<uint16_t>((row * 17) + column);
      for (const int offset : {0, 1, 17, 17, 1, 18}) indices.push_back(static_cast<uint16_t>(at + offset));
    }
  }
  const auto vertex_buffer = test.Buffer(vertices.data(), vertices.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER);
  const auto index_buffer = test.Buffer(indices.data(), indices.size() * sizeof(uint16_t), D3D11_BIND_INDEX_BUFFER);

  rysesonofrome::hair_motion::HairMotion hair;
  const std::array<std::span<const uint8_t>, 2> hair_spans = {bytes_of(hair_codes[0]), bytes_of(hair_codes[1])};
  uint64_t frame = 100;

  constexpr double ZOOM = 10.0 / 30;  // 55 -> 45 degrees in half a second, a frame of 60 a second
  constexpr std::array<Case, 11> CASES = {{
      {"skinned, thin hair, all moves", Mesh::SKINNED, 0, true, true, 0.f, THIN_HAIR_THRESHOLD},
      {"skinned, alpha test, hair moves", Mesh::SKINNED, 1, true, false, 0.02f, 0.f},
      {"morphed, thin hair without a threshold", Mesh::MORPHED, 0, true, true, 0.f, 0.f},
      {"morphed, alpha test 0.8", Mesh::MORPHED, 1, true, false, 0.8f, 0.f},
      {"rigid, thin hair", Mesh::RIGID, 0, true, false, 0.f, THIN_HAIR_THRESHOLD},
      {"rigid, alpha test, all moves", Mesh::RIGID, 1, true, true, 0.02f, 0.f},
      {"skinned, still hair, camera moves", Mesh::SKINNED, 0, false, true, 0.f, THIN_HAIR_THRESHOLD},
      {"rigid, still hair, camera moves", Mesh::RIGID, 1, false, true, 0.02f, 0.f},
      {"rigid, nothing moves", Mesh::RIGID, 0, false, false, 0.f, THIN_HAIR_THRESHOLD},
      {"skinned, thin hair, all moves, the camera zooms in", Mesh::SKINNED, 0, true, true, 0.f, THIN_HAIR_THRESHOLD, 50, 50 + ZOOM},
      {"rigid, nothing moves, the camera zooms out", Mesh::RIGID, 1, false, false, 0.02f, 0.f, 50, 50 - ZOOM},
  }};

  for (const auto& test_case : CASES) {
    ++frame;
    std::printf("-- %s\n", test_case.name);
    // This frame and the last: the camera (with its own jitter each), the object, the bones, the morph.
    const std::array<double, 2> jitter = {0.37 * 2 / WIDTH, -0.21 * 2 / HEIGHT};
    const std::array<double, 2> last_jitter = {-0.44 * 2 / WIDTH, 0.12 * 2 / HEIGHT};
    const Eye eye = {.position = {812.25, -431.5, 52.75}, .turn = Quaternion(0.2, 1, 0.1, 0.4)};
    Eye last_eye = eye;
    if (test_case.camera_moves) {
      last_eye.position = {812.21, -431.47, 52.70};
      last_eye.turn = Quaternion(0.21, 1, 0.09, 0.391);
    }
    // The card 3 m ahead, turned.
    const Matrix to_world = Move(eye.position[0], eye.position[1], eye.position[2]) * Turn(eye.turn);
    const Matrix object = to_world * Move(0.1, -0.05, 3.0) * Turn(Quaternion(0.3, 1, 0.2, 0.5));
    Matrix last_object = object;
    std::array<Bone, 2> bones = {{{.turn = Quaternion(1, 0.4, 0.1, 0.3), .move = {0.05, 0.02, -0.04}}, {.turn = Quaternion(1, 0.4, 0.1, 0.3), .move = {0.05, 0.02, -0.04}}}};
    std::array<Bone, 2> last_bones = bones;
    if (test_case.hair_moves) {
      last_object = to_world * Move(0.07, -0.04, 3.06) * Turn(Quaternion(0.3, 1, 0.25, 0.47));
      last_bones = {{{.turn = Quaternion(1, 0.35, 0.1, 0.24), .move = {0.02, 0.05, -0.01}}, {.turn = Quaternion(1, 0.35, 0.1, 0.24), .move = {0.02, 0.05, -0.01}}}};
    }
    const Matrix local = (test_case.mesh == Mesh::SKINNED) ? bones[0].ToMatrix() : Identity();
    Matrix last_local = (test_case.mesh == Mesh::SKINNED) ? last_bones[0].ToMatrix() : Identity();
    if (test_case.mesh == Mesh::MORPHED) last_local = Move(MORPH[0], MORPH[1], MORPH[2]);

    // Without jitter: the card's (across, up, 1) -> this frame's clip x, y, w, and last frame's.
    const Matrix now_clip = Projection({0, 0}, test_case.degrees) * eye.View() * object * local;
    const Matrix last_clip = Projection({0, 0}, test_case.last_degrees) * last_eye.View() * last_object * last_local;
    const auto plane = [](const Matrix& m) {
      std::array<std::array<double, 3>, 3> h;
      constexpr std::array<size_t, 3> ROWS = {0, 1, 3};
      for (size_t row = 0; row < 3; ++row) h[row] = {m[ROWS[row]][0], m[ROWS[row]][1], m[ROWS[row]][3]};
      return h;
    };
    const auto now_plane = plane(now_clip);
    std::array<std::array<double, 3>, 3> back = {};
    double determinant = 0;
    for (size_t row = 0; row < 3; ++row) {
      for (size_t column = 0; column < 3; ++column) {
        back[column][row] = (now_plane[(row + 1) % 3][(column + 1) % 3] * now_plane[(row + 2) % 3][(column + 2) % 3])
                            - (now_plane[(row + 1) % 3][(column + 2) % 3] * now_plane[(row + 2) % 3][(column + 1) % 3]);
      }
    }
    for (size_t column = 0; column < 3; ++column) determinant += now_plane[0][column] * back[column][0];

    // The game's constants.
    std::vector<float> batch(4, 0.f);
    Append(&batch, Projection(jitter, test_case.degrees));  // mProjection: this frame's, over last frame's view (as the engine fills it)
    std::vector<float> instance;
    Matrix relative = Move(-eye.position[0], -eye.position[1], -eye.position[2]) * object;
    Append(&instance, relative, 3);
    instance.resize(16, 0.f);
    Append(&instance, no_last_bones ? (eye.View() * object) : (last_eye.View() * last_object), 3);
    std::vector<float> per_frame(40, 0.f);
    Append(&per_frame, Projection(jitter, test_case.degrees) * eye.ViewZero());
    per_frame.resize(84, 0.f);
    per_frame.insert(per_frame.end(), {1.f, 1.f, 0.f, 0.f});
    const auto bone_buffer = [&](const std::array<Bone, 2>& pair) {
      std::vector<float> values(size_t{1536} * 4, 0.f);
      for (size_t index = 0; index < 2; ++index) {
        const auto constants = pair[index].ToConstants();
        std::memcpy(values.data() + (vertices[0].bones[index] * size_t{8}), constants.data(), sizeof(constants));
      }
      return test.Constants(values);
    };
    const std::array<ComPtr<ID3D11Buffer>, 5> vertex_constants = {test.Constants(batch), test.Constants(instance), test.Constants(per_frame), bone_buffer(bones),
                                                                 bone_buffer(no_last_bones ? bones : last_bones)};
    // MotionBlurParams at 60 frames a second and 4K.
    const std::array<float, 4> blur = {2.4f, 2.4f, 0.1471f, 0.01062f};
    const std::array<float, 4> opacity = {0.f, 0.f, 0.f, 1.f};
    std::vector<float> pixel_batch;
    if (test_case.shader == 1) pixel_batch.insert(pixel_batch.end(), {0.f, 0.f, 0.f, test_case.alpha_test});
    pixel_batch.insert(pixel_batch.end(), blur.begin(), blur.end());
    pixel_batch.insert(pixel_batch.end(), opacity.begin(), opacity.end());
    std::vector<float> material(44, 0.f);
    material[25] = 1.f;  // the alpha's factor
    material[40] = test_case.thin_threshold;
    const auto pixel_batch_buffer = test.Constants(pixel_batch);
    const auto material_buffer = test.Constants(material);

    const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    const auto draw_walls = [&] {
      context->ClearState();
      context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.f, 0);
      context->OMSetRenderTargets(0, nullptr, depth_view.Get());
      context->OMSetDepthStencilState(walls_state.Get(), 0);
      context->RSSetState(rasterizer.Get());
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
      context->VSSetShader(wall_shader.Get(), nullptr, 0);
      for (const bool near_wall : {false, true}) {
        const Point clip = Projection({0, 0}, test_case.degrees) * Point{0, 0, near_wall ? NEAR_WALL_DISTANCE : WALL_DISTANCE, 1};
        const auto constants = test.Constants({near_wall ? (2.f * NEAR_WALL_LEFT / WIDTH) - 1.f : -1.f, -1.f, 1.f, 1.f, static_cast<float>(clip[2] / clip[3]), 0.f, 0.f, 0.f});
        context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->Draw(4, 0);
      }
    };
    // The game's bindings for its motion draw of the hair.
    const auto bind_game = [&](ID3D11DepthStencilState* state) {
      context->ClearState();
      const UINT stride = sizeof(Vertex);
      const UINT offset = 0;
      const auto mesh = static_cast<size_t>(test_case.mesh);
      context->IASetInputLayout(layouts[mesh].Get());
      context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &offset);
      context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shaders[mesh].Get(), nullptr, 0);
      for (UINT index = 0; index < 5; ++index) {
        constexpr std::array<UINT, 5> SLOTS = {0, 1, 2, 9, 10};
        context->VSSetConstantBuffers(SLOTS[index], 1, vertex_constants[index].GetAddressOf());
      }
      context->RSSetState(rasterizer.Get());
      context->RSSetViewports(1, &viewport);
      context->PSSetShader(game_pixel_shaders[test_case.shader].Get(), nullptr, 0);
      context->PSSetConstantBuffers(0, 1, pixel_batch_buffer.GetAddressOf());
      context->PSSetConstantBuffers(3, 1, material_buffer.GetAddressOf());
      context->PSSetShaderResources(0, 1, hair_view.GetAddressOf());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->OMSetRenderTargets(1, game_target.view.GetAddressOf(), depth_view.Get());
      constexpr std::array<float, 4> FACTOR = {0.25f, 0.5f, 0.75f, 1.f};
      context->OMSetBlendState(blend.Get(), FACTOR.data(), 0x7FFFFFFF);
      context->OMSetDepthStencilState(state, 3);
    };
    const auto draw_card = [&] { context->DrawIndexed(static_cast<UINT>(indices.size()), 0, 0); };
    constexpr std::array<float, 4> GAME_CLEAR = {0.25f, 0.5f, 0.125f, 1.f};

    // B5: the game's draw alone, then after ours, with each depth test.
    std::vector<uint8_t> game_picture;
    for (auto* state : {strict_state.Get(), read_state.Get()}) {
      std::array<std::vector<uint8_t>, 2> pictures;
      std::array<std::vector<uint8_t>, 2> depths;
      for (const bool ours : {false, true}) {
        draw_walls();
        bind_game(state);
        context->ClearRenderTargetView(game_target.view.Get(), GAME_CLEAR.data());
        if (ours) {
          const Bindings before(context);
          const auto depth_before = test.Read(depth_texture.Get(), 4);
          const auto missed = rysesonofrome::hair_motion::DrawHair(context, &hair, hair_spans, test_case.shader, frame, draw_card);
          if (!missed.empty()) std::printf("left out: %.*s\n", static_cast<int>(missed.size()), missed.data());
          CHECK(missed.empty());
          CHECK(before == Bindings(context));                                 // B6
          CHECK(depth_before == test.Read(depth_texture.Get(), 4));           // B5
        }
        draw_card();
        pictures[ours ? 1 : 0] = test.Read(game_target.texture.Get(), 8);
        depths[ours ? 1 : 0] = test.Read(depth_texture.Get(), 4);
      }
      CHECK(pictures[0] == pictures[1]);
      CHECK(depths[0] == depths[1]);
      game_picture = pictures[0];
    }

    // 0x52594501 with the hair, without it, and the shader from before.
    const auto uv_rows = [](const Matrix& clip) {
      Matrix rows = {};
      for (size_t column = 0; column < 4; ++column) {
        rows[0][column] = (0.5 * clip[0][column]) + (0.5 * clip[3][column]);
        rows[1][column] = (-0.5 * clip[1][column]) + (0.5 * clip[3][column]);
        rows[3][column] = clip[3][column];
      }
      return rows;
    };
    // The game's TAA too: last frame's view with this frame's projection. Built here as its code does it (read, not captured from
    // a zoom), so the zoom's bar proves the shader, not the game.
    const Matrix last_uv = uv_rows(Projection(last_jitter, taa_last_projection ? test_case.last_degrees : test_case.degrees) * last_eye.View());
    const Matrix now_view_projection = Projection(jitter, test_case.degrees) * eye.View();
    const Matrix now_uv = uv_rows(now_view_projection);
    std::vector<float> taa_batch;
    for (size_t column = 0; column < 4; ++column) {
      for (size_t row = 0; row < 4; ++row) taa_batch.push_back(static_cast<float>(last_uv[row][column]));
    }
    for (const double value : eye.position) taa_batch.push_back(static_cast<float>(value));
    taa_batch.insert(taa_batch.end(), {0.f, static_cast<float>(NEAR_PLANE), static_cast<float>(FAR_PLANE), 0.f, 0.f});
    const auto taa_batch_buffer = test.Constants(taa_batch);
    // NDC -> the ray to the far plane: the view's axes over the projection's scales, the jitter taken out.
    Matrix rays = {};
    {
      const Matrix projection = Projection(jitter, test_case.degrees);
      const Matrix axes = Turn(eye.turn);
      for (size_t row = 0; row < 3; ++row) {
        rays[row][0] = FAR_PLANE * axes[row][0] / projection[0][0];
        rays[row][1] = FAR_PLANE * axes[row][1] / projection[1][1];
        rays[row][2] = FAR_PLANE * (axes[row][2] - (jitter[0] * axes[row][0] / projection[0][0]) - (jitter[1] * axes[row][1] / projection[1][1]));
      }
    }
    std::vector<float> ray_values;
    Append(&ray_values, rays);
    const auto ray_buffer = test.Constants(ray_values);
    // The walls' motion at a pixel, `degrees`: last frame's view. `shift`: added to last frame's place (an object's own motion).
    const auto wall_motion = [&](UINT x, UINT y, double degrees, const std::array<double, 2>& shift) {
      const std::array<double, 2> ndc = {((x + 0.5) * 2 / WIDTH) - 1 - jitter[0], 1 - ((y + 0.5) * 2 / HEIGHT) - jitter[1]};
      const Matrix projection = Projection({0, 0}, test_case.degrees);
      const double distance = wall_at(x);
      const Point world = to_world * Point{ndc[0] * distance / projection[0][0] + shift[0], ndc[1] * distance / projection[1][1] + shift[1], distance, 1};
      const Point last = Projection({0, 0}, degrees) * last_eye.View() * world;
      return std::array<double, 2>{((last[0] / last[3]) - ndc[0]) * WIDTH / 2, -((last[1] / last[3]) - ndc[1]) * HEIGHT / 2};
    };
    const bool zooms = test_case.degrees != test_case.last_degrees;
    constexpr std::array<double, 2> OBJECT_SHIFT = {0.1, -0.05};
    auto object_view = still_view;
    if (zooms) {
      // The game's: with this frame's projection, uv, its square root around 0.498.
      std::vector<std::array<uint16_t, 2>> packed(pixel_count);
      for (UINT y = 0; y < OBJECT_ROWS; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const auto motion = wall_motion(x, y, test_case.degrees, OBJECT_SHIFT);
          for (size_t axis = 0; axis < 2; ++axis) {
            const double uv = motion[axis] / ((axis == 0) ? WIDTH : HEIGHT);
            packed[(size_t{y} * WIDTH) + x][axis] = static_cast<uint16_t>(std::lround(65535 * (0.498039216 + (std::copysign(std::sqrt(std::abs(uv)), uv) / 2))));
          }
        }
      }
      object_view = test.Picture(packed.data(), WIDTH, HEIGHT, DXGI_FORMAT_R16G16_UNORM, 4);
    }
    // As graphics.hpp keeps the two cameras: without jitter.
    const auto kept = [](const Matrix& m) {
      std::array<float, 16> values;
      for (size_t index = 0; index < 16; ++index) values[index] = static_cast<float>(m[index / 4][index % 4]);
      return values;
    };
    const std::array<float, 2> zoom = no_zoom ? std::array{1.f, 1.f}
                                              : rysesonofrome::CameraZoom(kept(Projection({0, 0}, test_case.last_degrees) * last_eye.View()),
                                                                          kept(Projection({0, 0}, test_case.degrees) * eye.View()));
    if (!zooms) std::printf("zoom %.9f %.9f\n", zoom[0], zoom[1]);
    const auto prepare = [&](ID3D11PixelShader* shader, bool with_hair, const std::array<float, 2>& camera_zoom, bool precise) {
      std::vector<float> constants = {std::bit_cast<float>(1u), std::bit_cast<float>(1u), std::bit_cast<float>(1u), std::bit_cast<float>(with_hair ? 1u : 0u)};
      for (const size_t row : {size_t{0}, size_t{1}, size_t{3}}) {
        for (const double value : now_uv[row]) constants.push_back(static_cast<float>(value));
      }
      for (const double value : now_view_projection[2]) constants.push_back(static_cast<float>(value));
      constants.insert(constants.end(), {camera_zoom[0], camera_zoom[1], 0.f, 0.f});
      const auto pass_buffer = test.Constants(constants);
      context->ClearState();
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(taa_shader.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, ray_buffer.GetAddressOf());
      context->RSSetState(rasterizer.Get());
      context->RSSetViewports(1, &viewport);
      context->PSSetShader(shader, nullptr, 0);
      context->PSSetConstantBuffers(0, 1, taa_batch_buffer.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, pass_buffer.GetAddressOf());
      const std::array<ID3D11ShaderResourceView*, 3> views = {linear_depth_view.Get(), object_view.Get(), color_view.Get()};
      context->PSSetShaderResources(2, 3, views.data());
      if (with_hair) {
        const std::array<ID3D11ShaderResourceView*, 2> hair_views = {hair.motion.srv.Get(), hair.depth.srv.Get()};
        context->PSSetShaderResources(8, 2, hair_views.data());
      }
      const std::array<ID3D11RenderTargetView*, 3> targets = {depth_output.view.Get(), motion_outputs[precise ? 1 : 0].view.Get(), color_output.view.Get()};
      context->OMSetRenderTargets(3, targets.data(), nullptr);
      context->Draw(3, 0);
      Prepared prepared = {.depth = test.Read(depth_output.texture.Get(), 4), .motion = std::vector<std::array<float, 2>>(pixel_count),
                           .color = test.Read(color_output.texture.Get(), 8)};
      const auto motion = test.Read(motion_outputs[precise ? 1 : 0].texture.Get(), precise ? 8 : 4);
      for (size_t index = 0; index < pixel_count; ++index) {
        if (precise) {
          prepared.motion[index] = At<std::array<float, 2>>(motion, index);
        } else {
          const auto halves = At<std::array<uint16_t, 2>>(motion, index);
          prepared.motion[index] = {Half(halves[0]), Half(halves[1])};
        }
      }
      return prepared;
    };
    const auto with = prepare(prepare_shader.Get(), true, zoom, true);
    const auto with_16_bits = prepare(prepare_shader.Get(), true, zoom, false);
    const auto without = prepare(prepare_shader.Get(), false, zoom, true);
    CHECK(with.color == without.color);
    if (old_shader) {  // B4, second half
      const auto old = prepare(old_shader.Get(), false, {}, true);
      const auto without = prepare(prepare_shader.Get(), false, {1.f, 1.f}, true);
      size_t depths = 0;
      size_t motions = 0;
      double depth_off = 0;
      double motion_off = 0;
      for (size_t index = 0; index < pixel_count; ++index) {
        depths += ((At<uint32_t>(old.depth, index) != At<uint32_t>(without.depth, index)) ? 1 : 0);
        motions += ((old.motion[index] != without.motion[index]) ? 1 : 0);
        depth_off = std::max(depth_off, std::abs(static_cast<double>(At<float>(old.depth, index)) - At<float>(without.depth, index)));
        for (size_t axis = 0; axis < 2; ++axis) {
          motion_off = std::max(motion_off, std::abs(static_cast<double>(old.motion[index][axis]) - without.motion[index][axis]));
        }
      }
      std::printf("against the shader from before: %zu depths (%.3g), %zu motions (%.3g pixels)\n", depths, depth_off, motions, motion_off);
      CHECK(without == old);
    }

    const float limit = (test_case.shader == 0) ? ((test_case.thin_threshold > 0.f) ? test_case.thin_threshold : 0.5f) : std::max(test_case.alpha_test, 0.5f);
    size_t counted = 0;
    size_t hidden = 0;
    size_t under = 0;
    size_t changed_outside = 0;
    size_t over_bar = 0;
    size_t game_over_bar = 0;
    std::array<size_t, 2> scene_over = {};  // with a zoom: the walls, the object
    std::array<double, 2> scene_worst = {};
    double worst = 0;
    double worst_16_bits = 0;
    size_t over_bar_16_bits = 0;
    double worst_depth = 0;
    double longest = 0;
    for (size_t index = 0; index < pixel_count; ++index) {
      const auto x = static_cast<UINT>(index % WIDTH);
      const auto y = static_cast<UINT>(index / WIDTH);
      // The pixel's centre in NDC without this frame's jitter, then the card's place there.
      const std::array<double, 3> ndc = {((x + 0.5) * 2 / WIDTH) - 1 - jitter[0], 1 - ((y + 0.5) * 2 / HEIGHT) - jitter[1], 1};
      std::array<double, 3> on_card = {};
      for (size_t row = 0; row < 3; ++row) {
        for (size_t k = 0; k < 3; ++k) on_card[row] += back[row][k] * ndc[k] / determinant;
      }
      const double across = on_card[0] / on_card[2];
      const double up = on_card[1] / on_card[2];
      const double u = (across / CARD_WIDTH) + 0.5;
      const double v = (up / CARD_HEIGHT) + 0.5;
      constexpr double EDGE = 1e-3;  // pixels this near an edge of the card or of an alpha are not judged
      if (const bool on_object = y < OBJECT_ROWS; zooms && (x % 7) == 0) {
        const auto truth = wall_motion(x, y, test_case.last_degrees, on_object ? OBJECT_SHIFT : std::array{0.0, 0.0});
        const double miss = std::hypot(without.motion[index][0] - truth[0], without.motion[index][1] - truth[1]);
        scene_worst[on_object ? 1 : 0] = std::max(scene_worst[on_object ? 1 : 0], miss);
        scene_over[on_object ? 1 : 0] += ((miss > 0.1) ? 1 : 0);
      }
      const bool beside = on_card[2] <= 0 || u < -EDGE || u > 1 + EDGE || v < -EDGE || v > 1 + EDGE;
      const bool inside = on_card[2] > 0 && u > EDGE && u < 1 - EDGE && v > EDGE && v < 1 - EDGE;
      if (!beside && !inside) continue;
      if (inside && std::abs((u * 4) - std::round(u * 4)) < 4 * EDGE) continue;
      const Point place = {across, up, 0, 1};
      const Point now = now_clip * place;
      const bool behind = inside && now[3] > wall_at(x);
      const bool counts = inside && !behind && ALPHAS[static_cast<size_t>(u * 4)] >= limit;
      if (!counts) {
        hidden += (behind ? 1 : 0);
        under += ((inside && !behind) ? 1 : 0);
        changed_outside += ((At<uint32_t>(with.depth, index) != At<uint32_t>(without.depth, index) || with.motion[index] != without.motion[index]) ? 1 : 0);
        continue;
      }
      ++counted;
      const Point last = last_clip * place;
      const std::array<double, 2> truth = {((last[0] / last[3]) - (now[0] / now[3])) * WIDTH / 2, -((last[1] / last[3]) - (now[1] / now[3])) * HEIGHT / 2};
      const double length = std::hypot(truth[0], truth[1]);
      longest = std::max(longest, length);
      const double miss = std::hypot(with.motion[index][0] - truth[0], with.motion[index][1] - truth[1]);
      worst = std::max(worst, miss);
      over_bar += ((miss > 0.01 + (length / 8192)) ? 1 : 0);
      const double bar = 0.01 + (length / 1024);
      const double miss_16_bits = std::hypot(with_16_bits.motion[index][0] - truth[0], with_16_bits.motion[index][1] - truth[1]);
      worst_16_bits = std::max(worst_16_bits, miss_16_bits);
      over_bar_16_bits += ((miss_16_bits > bar) ? 1 : 0);
      worst_depth = std::max(worst_depth, std::abs(At<float>(with.depth, index) - (now[2] / now[3])));
      // The control: the game's packed motion taken for motion.
      const auto packed = At<std::array<uint16_t, 4>>(game_picture, index);
      std::array<double, 2> game_motion = {};
      for (size_t axis = 0; axis < 2; ++axis) {
        const double value = (Half(packed[axis]) - 0.498039216) * 2;
        game_motion[axis] = value * std::abs(value) * ((axis == 0) ? WIDTH : HEIGHT);
      }
      game_over_bar += ((std::hypot(game_motion[0] - truth[0], game_motion[1] - truth[1]) > bar) ? 1 : 0);
    }
    std::printf("hair counts on %zu pixels, under the limit %zu, behind the near wall %zu; longest motion %.2f pixels\n", counted, under, hidden, longest);
    std::printf("motion: worst %.5f pixels off, %zu over the bar, in 16 bits %.5f, %zu; depth: worst %.3g; changed where hair does not count: %zu\n", worst, over_bar, worst_16_bits, over_bar_16_bits, worst_depth,
                changed_outside);
    CHECK(counted > 50000);
    CHECK(under > 50000);
    CHECK(hidden > 5000);
    CHECK(over_bar == 0);
    CHECK(over_bar_16_bits == 0);
    CHECK(worst_depth <= 1e-6);
    CHECK(changed_outside == 0);
    if (zooms) {
      std::printf("zoom %.6f: walls worst %.4f pixels off, %zu over the bar; object worst %.4f, %zu over\n", zoom[0], scene_worst[0], scene_over[0],
                  scene_worst[1], scene_over[1]);
      CHECK(scene_over[0] == 0);
      CHECK(scene_over[1] == 0);
    }
    if (test_case.hair_moves) {
      std::printf("CONTROL the game's packed motion read as motion: %zu of %zu over the bar\n", game_over_bar, counted);
      CHECK(longest > 5);
      CHECK(game_over_bar * 10 > counted * 9);
    }
  }
  std::printf("%s: %d failure(s)\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
