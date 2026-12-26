// Ryse's Specular Anti-Aliasing (specular_aa.hpp) and Contact Shadows (contact_shadows.hpp) on the graphics card, by the add-on's
// own calls, on made G-buffers. Bars, set before the first run:
//   specular  the gloss left in every pixel of a noisy picture with steps in depth, an odd size: within 3 / 65535 of NVIDIA's lines
//             (dxvk-remix gbuffer_psr_prepare.comp.slang:66-111), written out here in double, on Ryse's alpha^2;
//             without a depth the game's texture stays bound;
//   contact   a card standing on a plane, the sun at 45 degrees from each side, a little before and behind the camera: the
//             shadow on the ground ends where two of Bend's samples still meet the card (half of the four it takes the mean of),
//             within 1 pixel, begins where the card's own pixels end, within 1 pixel, and has no gap; none on the sunny side; only
//             the sun's channel written; without a sun in the light list no group of Bend's is started;
//   softness  Sun Shadow Softness in a sun mask's built shader, a straight shadow edge under a sun 10 degrees across: without Ray
//             Reconstruction the same bits in every frame; under it another picture each frame, whose mean over 64 frames is, at
//             every column, within 0.02 of the disk's 4096 points worked out here; the add-on feeds the frame under Ray
//             Reconstruction alone (its source).
// Controls: planted faults in the shaders' text (the formula's and the wiring's), each over its bar.
// Argument: the repository (the shaders' text for the faults; the forms themselves are the add-on's built bytes).
#include <windows.h>

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

#include <embed/0xE9264ADE.h>

#include "src/games/rysesonofrome/contact_shadows.hpp"
#include "src/games/rysesonofrome/shared.h"
#include "src/games/rysesonofrome/specular_aa.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "Ryse forms test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

namespace {

namespace contact_shadows = rysesonofrome::contact_shadows;
namespace specular_aa = rysesonofrome::specular_aa;

int failures = 0;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::filesystem::path shaders;

void Judge(bool good, const std::string& line) {
  std::printf("%s  %s\n", good ? "ok  " : "FAIL", line.c_str());
  if (!good) ++failures;
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08X\n", what, static_cast<unsigned>(result));
  std::exit(2);
}

// A compute shader of the add-on with a planted fault: `from` in its text is `to`.
ComPtr<ID3D11ComputeShader> Planted(const char* name, std::string_view from, std::string_view to) {
  const std::filesystem::path path = shaders / name;
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  const size_t place = text.find(from);
  if (place == std::string::npos) {
    std::printf("the planted fault's text is not there: %s\n", std::string(from).c_str());
    std::exit(2);
  }
  text.replace(place, from.size(), to);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.string().c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed");
    std::exit(2);
  }
  ComPtr<ID3D11ComputeShader> shader;
  Need(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), name);
  return shader;
}

template <typename T>
ComPtr<ID3D11ShaderResourceView> Input(UINT width, UINT height, DXGI_FORMAT format, const std::vector<T>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = static_cast<UINT>(width * sizeof(T))};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Need(device->CreateTexture2D(&desc, &data, &texture), "input");
  Need(device->CreateShaderResourceView(texture.Get(), nullptr, &view), "input view");
  return view;
}

// The first slice's texels.
template <typename T>
std::vector<T> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc;
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Need(device->CreateTexture2D(&desc, nullptr, &staging), "staging");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  std::vector<T> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::copy_n(reinterpret_cast<const T*>(static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch)), desc.Width,
                texels.begin() + static_cast<ptrdiff_t>(size_t{y} * desc.Width));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

using Texel8 = std::array<uint8_t, 4>;
using Texel16 = std::array<uint16_t, 4>;
using Double3 = std::array<double, 3>;

// Specular Anti-Aliasing's input and NVIDIA's result for it.
struct Surfaces {
  static constexpr UINT WIDTH = 65;
  static constexpr UINT HEIGHT = 63;
  std::vector<Texel8> normals = std::vector<Texel8>(size_t{WIDTH} * HEIGHT);
  std::vector<Texel8> specular = std::vector<Texel8>(size_t{WIDTH} * HEIGHT);
  std::vector<float> depth = std::vector<float>(size_t{WIDTH} * HEIGHT);

  Surfaces() {
    uint32_t seed = 4242u;
    const auto random = [&seed](uint32_t values) {
      seed = (seed * 1664525u) + 1013904223u;
      return (seed >> 8u) % values;
    };
    for (size_t i = 0; i < depth.size(); ++i) {
      // Normals around one direction, near together to far apart; steps in depth of 0, 2, 4.9, 5.1 and 100 %.
      const uint32_t spread = 1u + (static_cast<uint32_t>(i / WIDTH) * 2u);
      for (size_t axis = 0; axis < 3; ++axis) normals[i][axis] = static_cast<uint8_t>((axis == 1 ? 118u : 60u) + random(spread));
      specular[i] = {static_cast<uint8_t>(random(256)), static_cast<uint8_t>(random(256)), 128, 128};
      constexpr std::array<float, 5> STEPS = {1.f, 1.02f, 1.049f, 1.051f, 2.f};
      depth[i] = 0.01f * STEPS[random(5)];
    }
  }

  [[nodiscard]] Double3 Normal(size_t i) const {
    Double3 normal;
    double square = 0.0;
    for (size_t axis = 0; axis < 3; ++axis) {
      normal[axis] = (normals[i][axis] / 255.0 * 2.0) - 1.0;
      square += normal[axis] * normal[axis];
    }
    for (double& value : normal) value /= std::sqrt(square);
    return normal;
  }

  // NVIDIA's lines 79 to 128, then Ryse's gloss for the alpha^2.
  [[nodiscard]] double Gloss(uint32_t x, uint32_t y) const {
    const size_t own = (size_t{y} * WIDTH) + x;
    const double view_z = depth[own];
    double normal_difference_squared_sum = 0.0;
    constexpr std::array<std::array<uint32_t, 2>, 2> NEIGHBOR_MASKS = {{{1, 0}, {0, 1}}};
    for (const auto& mask : NEIGHBOR_MASKS) {
      const uint32_t neighbor_x = x ^ mask[0];
      const uint32_t neighbor_y = y ^ mask[1];
      if (neighbor_x >= WIDTH || neighbor_y >= HEIGHT) continue;
      const size_t neighbor = (size_t{neighbor_y} * WIDTH) + neighbor_x;
      if (std::abs(depth[neighbor] - view_z) > 0.05 * std::abs(view_z)) continue;
      const Double3 here = Normal(own);
      const Double3 there = Normal(neighbor);
      for (size_t axis = 0; axis < 3; ++axis) normal_difference_squared_sum += (there[axis] - here[axis]) * (there[axis] - here[axis]);
    }
    const double variance = 0.25 * normal_difference_squared_sum;
    const double kernel_roughness_squared = std::min(2.0 * variance, 0.18);
    const double gloss = specular[own][0] / 255.0;
    const double alpha_squared = std::min(std::pow(1.0 - (0.7 * gloss), 12.0) + kernel_roughness_squared, 1.0);
    return std::min(gloss, std::clamp((1.0 - std::pow(alpha_squared, 1.0 / 12.0)) / 0.7, 0.0, 1.0));
  }
};

// The largest distance of a pixel's gloss from NVIDIA's, in steps of the 16-bit texture; the other channels' too.
double SpecularError(const Surfaces& surfaces, const ComPtr<ID3D11ComputeShader>& planted) {
  const std::array<ComPtr<ID3D11ShaderResourceView>, 3> inputs = {
      Input(Surfaces::WIDTH, Surfaces::HEIGHT, DXGI_FORMAT_R32_FLOAT, surfaces.depth),
      Input(Surfaces::WIDTH, Surfaces::HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, surfaces.normals),
      Input(Surfaces::WIDTH, Surfaces::HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, surfaces.specular),
  };
  context->ClearState();
  for (UINT slot = 0; slot < 3; ++slot) context->CSSetShaderResources(slot, 1, inputs[slot].GetAddressOf());
  auto& objects = specular_aa::internal::objects;
  const ComPtr<ID3D11ComputeShader> own = objects.filter;
  if (planted) objects.filter = planted;
  specular_aa::Bind(context.Get());
  if (planted) objects.filter = own;
  ComPtr<ID3D11ShaderResourceView> bound;
  context->CSGetShaderResources(specular_aa::internal::SPECULAR_SLOT, 1, &bound);
  if (bound != objects.filtered_srv) return 1e9;
  const std::vector<Texel16> result = Read<Texel16>(objects.filtered.Get());
  specular_aa::Restore(context.Get());
  double worst = 0.0;
  for (uint32_t y = 0; y < Surfaces::HEIGHT; ++y) {
    for (uint32_t x = 0; x < Surfaces::WIDTH; ++x) {
      const size_t i = (size_t{y} * Surfaces::WIDTH) + x;
      worst = std::max(worst, std::abs(result[i][0] - (65535.0 * surfaces.Gloss(x, y))));
      for (size_t channel = 1; channel < 4; ++channel) worst = std::max(worst, std::abs(result[i][channel] - (257.0 * surfaces.specular[i][channel])));
    }
  }
  return worst;
}

// Contact Shadows' scene: a camera looking along +z, 4 m over a plane; a card facing it at 10 m, 0.05 m wide, 0.5 m high.
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr float FAR_METRES = 1000.f;
constexpr float TAN_HALF_HEIGHT = 0.5f;
constexpr float FOCAL = HEIGHT / 2.f / TAN_HALF_HEIGHT;  // pixels
constexpr float EYE = 4.f;
constexpr float CARD = 10.f;
constexpr float CARD_WIDTH = 0.05f;
constexpr float CARD_HEIGHT = 0.5f;

// Between one and two of the four samples Bend's shadow is the mean of.
constexpr uint8_t SHADOWED = 96;

struct ShadowEnds {
  float first = 0.f;  // the shadow's pixels' ends beside the card, from the card's nearer edge away from the sun
  float last = 0.f;
  float expected = 0.f;
  float card = 0.f;   // where the card's own pixels end
  UINT dark = 0;      // shadowed pixels between the ends
  UINT sunny = 0;     // shadowed pixels on the sun's side
  bool others = false;  // another channel written
};

// The groups the last list asks for (contact_setup's arguments).
uint32_t ListedGroups() {
  ID3D11Buffer* arguments = contact_shadows::internal::objects.arguments.Get();
  D3D11_BUFFER_DESC desc;
  arguments->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> staging;
  Need(device->CreateBuffer(&desc, nullptr, &staging), "arguments");
  context->CopyResource(staging.Get(), arguments);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  const auto* counts = static_cast<const uint32_t*>(mapped.pData);
  uint32_t groups = 0;
  for (UINT i = 0; i < contact_shadows::internal::DISPATCH_COUNT; ++i) groups += counts[i * 3] * counts[(i * 3) + 1] * counts[(i * 3) + 2];
  context->Unmap(staging.Get(), 0);
  return groups;
}

// Along the row of ground whose depth is nearest 0.022 m behind the card. `side` 1: the sun on the left, -1: on the right.
// `light_type`: the one listed light's (8 a sun).
ShadowEnds CardShadow(float side, float toward, uint32_t light_type = 8u) {
  std::vector<float> depth(size_t{WIDTH} * HEIGHT, 1.f);
  UINT row = 0;
  float nearest = 1e9f;
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float down = (static_cast<float>(y) + 0.5f - (HEIGHT / 2.f)) / FOCAL;
    const float ground = (down > 0.f) ? EYE / down : FAR_METRES;
    if (std::abs(ground - CARD - 0.022f) < nearest) {
      nearest = std::abs(ground - CARD - 0.022f);
      row = y;
    }
    const float over_ground = EYE - (down * CARD);  // of the card's plane
    for (UINT x = 0; x < WIDTH; ++x) {
      const float across = (static_cast<float>(x) + 0.5f - (WIDTH / 2.f)) / FOCAL * CARD;
      const bool card = std::abs(across) < CARD_WIDTH / 2.f && over_ground > 0.f && over_ground < CARD_HEIGHT;
      depth[(size_t{y} * WIDTH) + x] = std::min((card ? CARD : ground) / FAR_METRES, 1.f);
    }
  }
  const auto depth_view = Input(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, depth);
  constexpr float TOP = FAR_METRES * TAN_HALF_HEIGHT;
  constexpr float RIGHT = TOP * WIDTH / HEIGHT;
  const std::array<float, 32> batch = {-RIGHT, TOP, FAR_METRES, 0.f, -RIGHT, -TOP, FAR_METRES, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f,
                                       -side, 1.f, toward, 0.f, 1.f, 1.f, 1.f, 0.f, RIGHT, TOP, FAR_METRES, 0.f, WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT};
  const D3D11_BUFFER_DESC batch_desc = {.ByteWidth = sizeof(batch), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA batch_data = {.pSysMem = batch.data()};
  ComPtr<ID3D11Buffer> batch_buffer;
  Need(device->CreateBuffer(&batch_desc, &batch_data, &batch_buffer), "camera");
  // 0x52C5E001's TiledLightShadeInfo, 256 bytes: the sun (type 8) in the second channel of slice 0.
  std::array<uint32_t, 64> light = {light_type};
  light[61] = 0x3F800000u;
  const D3D11_BUFFER_DESC list_desc = {.ByteWidth = sizeof(light), .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(light)};
  const D3D11_SUBRESOURCE_DATA list_data = {.pSysMem = light.data()};
  ComPtr<ID3D11Buffer> list;
  ComPtr<ID3D11ShaderResourceView> list_view;
  Need(device->CreateBuffer(&list_desc, &list_data, &list), "lights");
  Need(device->CreateShaderResourceView(list.Get(), nullptr, &list_view), "lights' view");
  const D3D11_TEXTURE2D_DESC mask_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 2, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                          .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> mask;
  ComPtr<ID3D11ShaderResourceView> mask_view;
  const std::vector<Texel8> unshadowed(size_t{WIDTH} * HEIGHT);
  const D3D11_SUBRESOURCE_DATA slice = {.pSysMem = unshadowed.data(), .SysMemPitch = WIDTH * sizeof(Texel8)};
  const std::array<D3D11_SUBRESOURCE_DATA, 2> mask_data = {slice, slice};
  Need(device->CreateTexture2D(&mask_desc, mask_data.data(), &mask), "mask");
  Need(device->CreateShaderResourceView(mask.Get(), nullptr, &mask_view), "mask view");
  context->ClearState();
  context->CSSetShaderResources(0, 1, depth_view.GetAddressOf());
  context->CSSetShaderResources(4, 1, mask_view.GetAddressOf());
  context->CSSetShaderResources(32, 1, list_view.GetAddressOf());
  context->CSSetConstantBuffers(0, 1, batch_buffer.GetAddressOf());
  contact_shadows::Apply(context.Get(), {}, nullptr, nullptr, false, false);
  const std::vector<Texel8> texels = Read<Texel8>(mask.Get());

  const float ground = EYE / ((static_cast<float>(row) + 0.5f - (HEIGHT / 2.f)) / FOCAL);
  const float metre = FOCAL / ground;  // pixels, on that row
  // The last ground whose ray to the sun (`climb` metres up, as far aside) leaves the card's picture through its top corner, as
  // the camera sees it: the ground lies a little behind the card. Two samples, of one pixel each, before it.
  constexpr float TOP_SLOPE = (EYE - CARD_HEIGHT) / CARD;
  const float climb = (EYE - (TOP_SLOPE * ground)) / (1.f + (TOP_SLOPE * toward));
  ShadowEnds ends;
  ends.expected = (metre * (climb + (CARD_WIDTH / 2.f / CARD * (ground + (toward * climb))) + (CARD_WIDTH / 2.f))) - 2.f;
  const float edge = (WIDTH / 2.f) - (side * metre * CARD_WIDTH / 2.f);  // the card's edge toward the sun
  ends.card = (metre + (FOCAL / CARD)) * CARD_WIDTH / 2.f;
  bool found = false;
  for (int step = 0; step < 1000; ++step) {
    // From the edge toward the sun along the ground, away from it; then from that edge into the sun.
    const auto away = static_cast<size_t>(edge + (side * (static_cast<float>(step) + 0.5f)));
    const Texel8& there = texels[(size_t{row} * WIDTH) + away];
    if (there[1] >= SHADOWED) {
      if (!found) ends.first = static_cast<float>(step);
      found = true;
      ++ends.dark;
      ends.last = static_cast<float>(step + 1);
    }
    const auto into = static_cast<size_t>(edge - (side * (static_cast<float>(step) + 2.5f)));
    if (texels[(size_t{row} * WIDTH) + into][1] >= SHADOWED) ++ends.sunny;
  }
  for (const Texel8& texel : texels) ends.others = ends.others || texel[0] != 0 || texel[2] != 0 || texel[3] != 0;
  return ends;
}

// How far the shadow's ends are from their places, in pixels (the farther one); the line for it.
float ShadowError(float side, float toward, std::string* line) {
  const ShadowEnds ends = CardShadow(side, toward);
  *line = std::format("the sun {} {} the camera: the shadow from {} to {} pixels, {} of them dark, expected {:.1f} to {:.1f}, {} pixels on the sunny side{}",
                      (side > 0.f) ? "left," : "right,", (toward > 0.f) ? "before" : "behind", ends.first, ends.last, ends.dark, ends.card, ends.expected, ends.sunny,
                      ends.others ? ", OTHER CHANNELS WRITTEN" : "");
  if (ends.sunny != 0 || ends.others || ends.dark != static_cast<UINT>(ends.last - ends.first)) return 1e9f;
  return std::max(std::abs(ends.first - ends.card), std::abs(ends.last - ends.expected));
}

std::string Text(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Includes relative to the file that asks, with a planted fault in the one that has its text.
class PlantedIncludes final : public ID3DInclude {
 public:
  PlantedIncludes(std::filesystem::path folder, std::string_view from, std::string_view to) : from_(from), to_(to) { folders_[nullptr] = std::move(folder); }

  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const std::filesystem::path path = (folders_.contains(parent) ? folders_[parent] : folders_[nullptr]) / name;
    auto& text = texts_.emplace_back(std::make_unique<std::string>(Text(path)));
    if (const size_t place = text->find(from_); place != std::string::npos) {
      text->replace(place, from_.size(), to_);
      ++planted;
    }
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    folders_[text->data()] = path.parent_path();
    return text->empty() ? E_FAIL : S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(LPCVOID) override { return S_OK; }

  int planted = 0;

 private:
  std::string from_;
  std::string to_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

// Sun Shadow Softness: a sun mask's first pass (near cascades) over a flat receiver at depth 0.5, square to the sun. Its cascade's map holds
// a caster at 0.3 left of the middle. The constants give a picture 256 x 256 whose columns are the map's, and a camera 70 degrees across.
struct SoftEdge {
  static constexpr UINT SIZE = 256;
  static constexpr float SOFTNESS = 10.f;
  static constexpr float HALF_WIDTH_TANGENT = 0.7f;  // of the camera's field of view
  ComPtr<ID3D11VertexShader> triangle;
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11ShaderResourceView> map;
  ComPtr<ID3D11SamplerState> point;
  ComPtr<ID3D11SamplerState> comparison;
  ComPtr<ID3D11Buffer> pass;
  ComPtr<ID3D11Buffer> injected;
  ComPtr<ID3D11Texture2D> mask;
  ComPtr<ID3D11RenderTargetView> target;

  SoftEdge() {
    constexpr std::string_view VERTEX = "void main(uint id : SV_VertexID, out float4 place : SV_Position, out float4 edge : TEXCOORD0, out float4 uv : TEXCOORD1) {"
                                        " uv = float4((id << 1) & 2, id & 2, 0.f, 0.f); edge = 0.f; place = float4(uv.xy * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f); }";
    ComPtr<ID3DBlob> code;
    Need(D3DCompile(VERTEX.data(), VERTEX.size(), "triangle", nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr), "triangle");
    Need(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &triangle), "triangle");
    depth = Input(SIZE, SIZE, DXGI_FORMAT_R32_FLOAT, std::vector<float>(size_t{SIZE} * SIZE, 0.5f));
    std::vector<float> caster(size_t{SIZE} * SIZE, 1.f);
    for (size_t index = 0; index < caster.size(); ++index) {
      if (index % SIZE < SIZE / 2) caster[index] = 0.3f;
    }
    const D3D11_TEXTURE2D_DESC map_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS,
                                           .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL};
    const D3D11_SUBRESOURCE_DATA map_data = {.pSysMem = caster.data(), .SysMemPitch = SIZE * 4};
    const D3D11_SHADER_RESOURCE_VIEW_DESC map_view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    ComPtr<ID3D11Texture2D> texture;
    Need(device->CreateTexture2D(&map_desc, &map_data, &texture), "the cascade's map");
    Need(device->CreateShaderResourceView(texture.Get(), &map_view, &map), "the cascade's map's view");
    const D3D11_SAMPLER_DESC point_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    D3D11_SAMPLER_DESC comparison_desc = point_desc;
    comparison_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    comparison_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    Need(device->CreateSamplerState(&point_desc, &point), "sampler");
    Need(device->CreateSamplerState(&comparison_desc, &comparison), "comparison sampler");
    // The pass's constants (26 rows). The camera's right (1, 0, 0), up (0, -0.5, 0) and forward (0, lean, 1) in the map's space: u's and v's
    // rows as long as each other with the tangent above, so the shader finds it.
    const float lean = std::sqrt(0.75f) / HALF_WIDTH_TANGENT;
    std::array<std::array<float, 4>, 26> rows = {};
    rows[0] = {1.f / 128.f, 0.5f / 128.f, 1.f, 0.f};       // vBasisMagnitudes
    rows[1] = {0.f, 1.f, 0.f, 0.f};                        // vWBasisY
    rows[3] = {1.f, 0.f, 0.f, 0.f};                        // vWBasisX
    rows[20] = {0.5f, 0.5f - (0.5f * lean), 0.f, 1.f};     // vCamPos
    rows[22] = {-1.f, lean - 0.5f, 1.f, 0.f};              // vWBasisZ
    const D3D11_BUFFER_DESC pass_desc = {.ByteWidth = sizeof(rows), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA pass_data = {.pSysMem = rows.data()};
    Need(device->CreateBuffer(&pass_desc, &pass_data, &pass), "the pass's constants");
    const D3D11_BUFFER_DESC injected_desc = {.ByteWidth = static_cast<UINT>((sizeof(ShaderInjectData) + 15) / 16 * 16), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    Need(device->CreateBuffer(&injected_desc, nullptr, &injected), "the add-on's constants");
    const D3D11_TEXTURE2D_DESC mask_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Need(device->CreateTexture2D(&mask_desc, nullptr, &mask), "mask");
    Need(device->CreateRenderTargetView(mask.Get(), nullptr, &target), "mask's view");
  }

  // The mask in frame `frame`; `reconstructed`: the add-on's feed under Ray Reconstruction.
  std::vector<float> Draw(ID3D11PixelShader* shader, uint32_t frame, bool reconstructed) const {
    std::vector<uint8_t> bytes((sizeof(ShaderInjectData) + 15) / 16 * 16);
    ShaderInjectData values = {};
    values.sun_shadow_softness = SOFTNESS;
    values.ssao_frame = static_cast<float>(frame);
    values.shadow_noise_frame = (reconstructed ? 1.f + values.ssao_frame : 0.f);
    std::memcpy(bytes.data(), &values, sizeof(values));
    context->ClearState();
    context->UpdateSubresource(injected.Get(), 0, nullptr, bytes.data(), 0, 0);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(SIZE), .Height = static_cast<float>(SIZE), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(triangle.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetConstantBuffers(0, 1, pass.GetAddressOf());
    context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
    context->PSSetSamplers(0, 1, point.GetAddressOf());
    context->PSSetSamplers(1, 1, comparison.GetAddressOf());
    context->PSSetShaderResources(0, 1, depth.GetAddressOf());
    context->PSSetShaderResources(2, 1, map.GetAddressOf());
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    context->ClearState();
    return Read<float>(mask.Get());
  }

  // The farthest any column's mean of the lit share over 64 frames under Ray Reconstruction is from the disk's own share at a sun
  // `sun` times as wide. The mask holds 1 - lit^2.
  double MeanError(ID3D11PixelShader* shader, double sun) const {
    std::vector<double> columns(SIZE);
    for (uint32_t frame = 0; frame < 64; ++frame) {
      const std::vector<float> texels = Draw(shader, frame, true);
      for (size_t index = 0; index < texels.size(); ++index) columns[index % SIZE] += std::sqrt(std::max(0.0, 1.0 - texels[index]));
    }
    // The disk's radius in texels: 0.2 of depth (one unit of depth is one of the world), the sun's half width, 256 texels over 1.4 world units.
    const double radius = 0.2 * std::tan(0.5 * SOFTNESS * sun * 3.14159265358979 / 180.0) * SIZE / HALF_WIDTH_TANGENT;
    double farthest = 0.0;
    for (UINT column = 0; column < SIZE; ++column) {
      double lit = 0.0;
      for (int index = 0; index < 4096; ++index) {
        const double across = radius * std::sqrt((index + 0.5) / 4096.0) * std::cos(index * 2.39996322972865);
        lit += std::clamp(column + across - (SIZE / 2 - 1), 0.0, 1.0);  // the comparison's own bilinear filter
      }
      farthest = std::max(farthest, std::abs((columns[column] / (64.0 * SIZE)) - (lit / 4096.0)));
    }
    return farthest;
  }
};

// The built sun mask with a fault planted in one of its includes.
ComPtr<ID3D11PixelShader> PlantedMask(std::string_view from, std::string_view to) {
  const std::filesystem::path path = shaders / "shaders" / "sunshadow00_0xE9264ADE.ps_5_0.hlsl";
  const std::string text = Text(path);
  PlantedIncludes includes(path.parent_path(), from, to);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.string().c_str(), nullptr, &includes, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))
      || includes.planted != 1) {
    std::printf("the planted mask (%d places): %s\n", includes.planted, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(2);
  }
  ComPtr<ID3D11PixelShader> shader;
  Need(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "the planted mask");
  return shader;
}

size_t Differing(const std::vector<float>& first, const std::vector<float>& second) {
  size_t count = 0;
  for (size_t index = 0; index < first.size(); ++index) count += (std::memcmp(&first[index], &second[index], 4) != 0) ? 1 : 0;
  return count;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  shaders = std::filesystem::path(argv[1]) / "src/games/rysesonofrome";
  const auto adapter = tw_test::Adapter();
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  Need(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "device");

  {
    const Surfaces surfaces;
    const double error = SpecularError(surfaces, nullptr);
    Judge(error <= 3.0, std::format("specular: at most {:.2f} / 65535 from NVIDIA's lines", error));
    const double no_step = SpecularError(surfaces, Planted("specular_aa.cs_5_0.hlsl", "DEPTH_STEP = 0.05f", "DEPTH_STEP = 1e9f"));
    Judge(no_step > 3.0, std::format("fault, the 5 % rule off: {:.0f} / 65535", no_step));
    const double swapped = SpecularError(surfaces, Planted("specular_aa.cs_5_0.hlsl", "depth_texture[partner] - depth", "normal_texture[partner].x - depth"));
    Judge(swapped > 3.0, std::format("fault, the normals for the partner's depth: {:.0f} / 65535", swapped));
    specular_aa::Release();
    const bool released = specular_aa::internal::objects.filtered == nullptr;
    const double again = SpecularError(surfaces, nullptr);
    Judge(released && again == error, std::format("specular: off its texture {}, on again {:.2f} / 65535", released ? "goes" : "STAYS", again));
    const auto normals = Input(Surfaces::WIDTH, Surfaces::HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, surfaces.normals);
    context->ClearState();
    context->CSSetShaderResources(1, 1, normals.GetAddressOf());
    context->CSSetShaderResources(2, 1, normals.GetAddressOf());
    specular_aa::Bind(context.Get());
    ComPtr<ID3D11ShaderResourceView> bound;
    context->CSGetShaderResources(2, 1, &bound);
    Judge(bound == normals, "specular: without a depth the game's texture stays");
  }

  std::string line;
  for (const float side : {1.f, -1.f}) {
    for (const float toward : {0.01f, -0.01f}) {
      const float error = ShadowError(side, toward, &line);
      Judge(error <= 1.f, "contact: " + line);
    }
  }
  const uint32_t listed = ListedGroups();
  const ShadowEnds without = CardShadow(1.f, 0.01f, 1u);
  const uint32_t unlisted = ListedGroups();
  Judge(listed > 0 && unlisted == 0 && without.dark == 0,
        std::format("contact: {} groups with a sun in the list, {} and {} dark pixels without one", listed, unlisted, without.dark));
  auto& objects = contact_shadows::internal::objects;
  const ComPtr<ID3D11ComputeShader> depth_shader = objects.bend_depth_shader;
  objects.bend_depth_shader = Planted("contact_depth.cs_5_0.hlsl", "= saturate(", "= 1.f - saturate(");
  const float reversed = ShadowError(1.f, 0.01f, &line);
  Judge(reversed > 1.f, "fault, the depth reversed: " + line);
  objects.bend_depth_shader = depth_shader;
  const ComPtr<ID3D11ComputeShader> setup = objects.bend_setup;
  objects.bend_setup = Planted("contact_setup.cs_5_0.hlsl", "2.f * dot(on_far, across)", "-2.f * dot(on_far, across)");
  const float mirrored = ShadowError(1.f, 0.01f, &line);
  Judge(mirrored > 1.f, "fault, the sun's place mirrored: " + line);
  objects.bend_setup = setup;
  const bool marched = objects.bend_depth_uav != nullptr && objects.contact_uav != nullptr;
  contact_shadows::Apply(context.Get(), {.strength = 0.f}, nullptr, nullptr, false, false);
  const bool gone = objects.bend_depth_uav == nullptr && objects.bend_depth_srv == nullptr && objects.contact_uav == nullptr
                    && objects.contact_srv == nullptr;
  const float on_again = ShadowError(1.f, 0.01f, &line);
  Judge(marched && gone && on_again <= 1.f, std::format("contact: off its textures {}, on again {}", gone ? "go" : "STAY", line));

  {
    const SoftEdge edge;
    ComPtr<ID3D11PixelShader> built;
    Need(device->CreatePixelShader(__0xE9264ADE.data(), __0xE9264ADE.size(), nullptr, &built), "the sun mask");
    const auto apart = [&](ID3D11PixelShader* shader, bool reconstructed) {
      const auto first = edge.Draw(shader, 1, reconstructed);
      return std::min(Differing(first, edge.Draw(shader, 2, reconstructed)), Differing(first, edge.Draw(shader, 3, reconstructed)));
    };
    const size_t still = apart(built.Get(), false);
    Judge(still == 0, std::format("softness: {} pixels move without Ray Reconstruction", still));
    const size_t moving = apart(built.Get(), true);
    Judge(moving > 1000, std::format("softness: {} pixels new in each frame under it", moving));
    const double mean = edge.MeanError(built.Get(), 1.0);
    Judge(mean <= 0.02, std::format("softness: its mean over 64 frames at most {:.4f} from the disk's", mean));
    const double wider = edge.MeanError(built.Get(), 1.5);
    Judge(wider > 0.02, std::format("control, a sun 1.5 times as wide: {:.4f}", wider));
    const size_t turning = apart(PlantedMask("PcssRotation(pixel, 0.f)", "PcssRotation(pixel, SI.ssao_frame)").Get(), false);
    Judge(turning > 1000, std::format("fault, the pattern turned every frame without it: {} pixels move", turning));
    const size_t stuck = apart(PlantedMask("uint(SI.shadow_noise_frame)", "1u").Get(), true);
    Judge(stuck <= 1000, std::format("fault, the frame left out under it: {} pixels new in each frame", stuck));
    constexpr std::string_view FEED = "shadow_noise_frame = (twattila::dlaa_bridge::bridge.reconstructing ?";
    const auto fed_once = [&](const std::string& text) {
      const size_t place = text.find(FEED);
      return place != std::string::npos && text.find("shadow_noise_frame", place + FEED.size()) == std::string::npos;
    };
    std::string source = Text(shaders / "addon.cpp");
    Judge(fed_once(source), "softness: the add-on gives the frame under Ray Reconstruction alone");
    if (const size_t place = source.find(FEED); place != std::string::npos) source.replace(place, FEED.size(), "shadow_noise_frame = (true ?");
    Judge(!fed_once(source), "fault, the frame given always: seen");
  }

  std::printf("ryse_forms: %s, peak %.2f GB\n", (failures == 0) ? "all passed" : std::format("{} FAILED", failures).c_str(), tw_test::PrivateGb(true));
  return (failures == 0) ? 0 : 1;
}
