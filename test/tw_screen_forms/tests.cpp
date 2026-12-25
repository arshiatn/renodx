// Four screen shaders in their published form (R-2833, R-2834), the shipped files compiled here (fxc) and run on the graphics card:
// 1. ParticleUpsample (twattila/particle_layer.hlsli): bilinear, or at a depth edge the one layer texel nearest in depth [NV: Jansen
//    and Bavoil 2011, Fast Rendering of Opacity-Mapped Particles, p. 5-6]: 1024 pixels, six written ones among them, against
//    the rule worked out here.
// 2. SMAA's Low and Medium weights (anti_aliasing.hpp SMAA_PRESETS, read out of the file) against SMAA.hlsl compiled with
//    its own SMAA_PRESET_LOW / SMAA_PRESET_MEDIUM: the same bits, on a picture full of corners.
// 3. Frame generation's interface mask (dlaa_helper/fg_ui.cs_6_0.hlsl, HDR10 and SDR) against AMD's CalculateStaticContentFactor
//    [FidelityFX SDK 2.4.0 ffx_frameinterpolation_common.h:53-71, :179-183, :199-208, MIT] written out here: within 1 / 255; and the
//    interface's own colour, frame - (1 - alpha) x HUD-less, never below 0 by more than a step of the format.
// 4. The traced bounce light kept over frames (rt_bounce_resolve.hlsli: Divinity 1 and 2, Expeditions: Rome) with NRD's test for the
//    same surface: ground seen at 80 degrees from its normal while the camera slides keeps every tap, a wall that stood 1 m farther
//    last frame none, a surface turned away none; a camera that stands still reads its own texel at every scale. A texel that arrives
//    without a number leaves none in the history. A bar one or two pixels wide 2 m before a lit wall, itself without light, seen by a
//    camera that stands still or slides slowly, jittered as DLSS asks: none of the wall's light on it after 120 frames, with normals
//    stored in the world (Expeditions) and in the view (Divinity 1 and 2); and random normals in both forms are read as they were written.
// 5. The bounce light's prepared light (rt_bounce_prepare.hlsli) of an even picture whose size the scale does not divide: even to
//    its last column and row; also where one pixel of each texel has no number and, of a texel of 16, one is infinite.
// CONTROLS, each must fail its part: the older weights by depth; corners rounded at 25; no decoding to light; the tilt left out; a light
// without a number taken as it comes; the bar's normal out of the depth; the view's
// normals taken as the world's; the prepared light read past the picture's edge; its pixels without a number counted.
// screen_forms.exe <repository>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../../src/games/twattila/particle_layer.h"
#include "../../src/games/twattila/smaa/AreaTex.h"
#include "../../src/games/twattila/smaa/SearchTex.h"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

std::filesystem::path sources;  // src/games/twattila
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), {}};
  std::erase(text, '\r');
  return text;
}

// One text of a file in place of another (it stands there once).
struct Change {
  std::string file, from, to;
};

// A file's text with the changes to it; empty: no such file, or a changed text not found once.
std::string Changed(const std::filesystem::path& path, const std::vector<Change>& changes) {
  std::string text = ReadText(path);
  for (const Change& change : changes) {
    if (path.filename().string() != change.file) continue;
    const size_t at = text.find(change.from);
    if (at == std::string::npos || text.find(change.from, at + 1) != std::string::npos) {
      std::printf("%s: not found once: %s\n", change.file.c_str(), change.from.c_str());
      return {};
    }
    text.replace(at, change.from.size(), change.to);
  }
  return text;
}

class Includes : public ID3DInclude {
 public:
  explicit Includes(const std::vector<Change>& changes) : changes_(changes) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto path = ((folders_.contains(parent) ? folders_[parent] : sources) / name).lexically_normal();
    texts_.push_back(std::make_unique<std::string>(Changed(path, changes_)));
    if (texts_.back()->empty()) return E_FAIL;
    *data = texts_.back()->data();
    *bytes = static_cast<UINT>(texts_.back()->size());
    folders_[*data] = path.parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) noexcept override { return S_OK; }

 private:
  const std::vector<Change>& changes_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

ComPtr<ID3D11ComputeShader> Compile(const std::string& source, const std::vector<Change>& changes = {}, const char* define = nullptr) {
  const D3D_SHADER_MACRO defines[] = {{define, "1"}, {nullptr, nullptr}};
  Includes includes(changes);
  ComPtr<ID3DBlob> code, errors;
  ComPtr<ID3D11ComputeShader> shader;
  if (source.empty()
      || FAILED(D3DCompile(source.data(), source.size(), nullptr, (define == nullptr) ? nullptr : defines, &includes, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                           &code, &errors))
      || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) {
    std::printf("not compiled: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    std::exit(2);
  }
  return shader;
}

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, const void* data, UINT texel_size) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE | ((data == nullptr) ? static_cast<UINT>(D3D11_BIND_UNORDERED_ACCESS) : 0u)};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * texel_size};
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, (data == nullptr) ? nullptr : &initial, &texture))) std::exit(2);
  return texture;
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t size) {
  std::vector<uint8_t> bytes((size + 15) & ~size_t{15});
  std::memcpy(bytes.data(), data, size);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  if (FAILED(device->CreateBuffer(&desc, &initial, &buffer))) std::exit(2);
  return buffer;
}

void Run(ID3D11ComputeShader* shader, const std::vector<ID3D11Texture2D*>& read, const std::vector<ID3D11Texture2D*>& written, UINT constants_slot, ID3D11Buffer* constants, UINT width,
         UINT height) {
  context->ClearState();
  std::vector<ComPtr<IUnknown>> views;
  for (UINT slot = 0; slot < read.size(); ++slot) {
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateShaderResourceView(read[slot], nullptr, &view);
    context->CSSetShaderResources(slot, 1, view.GetAddressOf());
    views.push_back(view);
  }
  for (UINT slot = 0; slot < written.size(); ++slot) {
    ComPtr<ID3D11UnorderedAccessView> view;
    device->CreateUnorderedAccessView(written[slot], nullptr, &view);
    context->CSSetUnorderedAccessViews(slot, 1, view.GetAddressOf(), nullptr);
    views.push_back(view);
  }
  for (const auto& [slot, filter] : {std::pair{0u, D3D11_FILTER_MIN_MAG_MIP_LINEAR}, std::pair{1u, D3D11_FILTER_MIN_MAG_MIP_POINT}}) {
    const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    device->CreateSamplerState(&desc, &sampler);
    context->CSSetSamplers(slot, 1, sampler.GetAddressOf());
    views.push_back(sampler);
  }
  context->CSSetConstantBuffers(constants_slot, 1, &constants);
  context->CSSetShader(shader, nullptr, 0);
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  context->ClearState();
}

template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(2);
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + size_t{y} * desc.Width, static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

int failures = 0;
void Say(const std::string& what, bool ok) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  failures += ok ? 0 : 1;
}

using Float4 = std::array<float, 4>;

void Particles() {
  constexpr UINT CELLS = 32;  // each way; a cell: 2 x 2 layer texels, one pixel
  std::mt19937 random(2833);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  std::vector<float> layer(size_t{CELLS} * 2 * CELLS * 2);
  std::vector<Float4> asked(size_t{CELLS} * CELLS);
  // Distance, the four texels': all alike; one far; two alike and nearest; a pixel at the sky; the sky behind a near pixel; the last texel the nearest.
  constexpr std::array<std::array<float, 5>, 6> WRITTEN = {{{20.f, 20.f, 20.f, 20.f, 20.f}, {20.f, 20.1f, 90.f, 20.2f, 20.3f}, {20.f, 60.f, 21.f, 21.f, 80.f},
                                                            {5000.f, 5000.f, 10.f, 10.f, 10.f}, {10.f, 5000.f, 5000.f, 11.f, 5000.f}, {10.f, 30.f, 30.f, 30.f, 10.f}}};
  for (size_t cell = 0; cell < asked.size(); ++cell) {
    const bool written = cell < WRITTEN.size();
    const float distance = written ? WRITTEN[cell][0] : (1.f + 200.f * uniform(random));
    const float spread = (cell % 2 == 0) ? 0.05f : 0.8f;
    const size_t x = cell % CELLS;
    const size_t y = cell / CELLS;
    for (size_t tap = 0; tap < 4; ++tap) {
      layer[((y * 2 + (tap >> 1)) * CELLS * 2) + x * 2 + (tap & 1)] = written ? WRITTEN[cell][tap + 1] : (distance * (1.f + spread * (2.f * uniform(random) - 1.f)));
    }
    asked[cell] = {static_cast<float>(x * 2) + uniform(random) * 0.99f, static_cast<float>(y * 2) + uniform(random) * 0.99f, distance, 0.f};
  }
  const std::string source =
      "float3 BounceViewPositionAt(int2 pixel, float depth) { return float3(0.f, 0.f, depth); }\n"
      "#include \"./particle_layer.hlsli\"\n"
      "Texture2D<float> layer_depth : register(t0); Texture2D<float4> asked : register(t1); RWTexture2D<float4> weights : register(u0);\n"
      "[numthreads(8, 8, 1)] void main(uint2 cell : SV_DispatchThreadID) {\n"
      "  int2 base; weights[cell] = ParticleUpsample(layer_depth, asked[cell].xy, asked[cell].z, base); }\n";
  const auto layer_texture = Texture(CELLS * 2, CELLS * 2, DXGI_FORMAT_R32_FLOAT, layer.data(), 4);
  const auto asked_texture = Texture(CELLS, CELLS, DXGI_FORMAT_R32G32B32A32_FLOAT, asked.data(), 16);
  const auto weights = Texture(CELLS, CELLS, DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 16);
  const ParticleLayerConstants constants = {.region_width = CELLS * 2, .region_height = CELLS * 2, .layer_scale = 2.f};
  const auto constant_buffer = Constants(&constants, sizeof(constants));
  const auto unlike = [&](const std::vector<Change>& changes, uint32_t* edges) {
    Run(Compile(source, changes).Get(), {layer_texture.Get(), asked_texture.Get()}, {weights.Get()}, 8, constant_buffer.Get(), CELLS, CELLS);
    const std::vector<Float4> drawn = Read<Float4>(weights.Get());
    uint32_t wrong = 0;
    *edges = 0;
    for (size_t cell = 0; cell < drawn.size(); ++cell) {
      const float distance = asked[cell][2];
      std::array<float, 4> apart = {};
      for (size_t tap = 0; tap < 4; ++tap) apart[tap] = std::fabs(layer[((cell / CELLS * 2 + (tap >> 1)) * CELLS * 2) + (cell % CELLS) * 2 + (tap & 1)] - distance);
      Float4 wanted = {};
      if (std::ranges::max(apart) > 0.1f * distance) {
        ++*edges;
        wanted[static_cast<size_t>(std::ranges::min_element(apart) - apart.begin())] = 1.f;
      } else {
        const float x = asked[cell][0] - std::floor(asked[cell][0]);
        const float y = asked[cell][1] - std::floor(asked[cell][1]);
        wanted = {(1.f - x) * (1.f - y), x * (1.f - y), (1.f - x) * y, x * y};
      }
      bool same = true;
      for (size_t tap = 0; tap < 4; ++tap) same = same && std::fabs(drawn[cell][tap] - wanted[tap]) <= 1e-6f;
      wrong += same ? 0 : 1;
    }
    return wrong;
  };
  uint32_t edges = 0;
  const uint32_t wrong = unlike({}, &edges);
  Say("particles: " + std::to_string(edges) + " of 1024 pixels at a depth edge, " + std::to_string(wrong) + " unlike the nearest-depth rule", wrong == 0 && edges > 100 && edges < 900);
  const uint32_t older = unlike({{"particle_layer.hlsli", "  if (differences.x == nearest) return float4(1.f, 0.f, 0.f, 0.f);\n",
                                  "  const float4 near = 1.f / (differences + 0.001f);\n  if (nearest >= 0.f) return near / dot(near, 1.f);\n"}},
                                &edges);
  Say("CONTROL particles, weights by depth: " + std::to_string(older) + " unlike", older > 100);
}

void Corners() {
  constexpr UINT SIZE = 512;
  // Rectangles, steps and slanted edges of random grey.
  std::mt19937 random(2834);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  std::vector<Float4> picture(size_t{SIZE} * SIZE, Float4{0.2f, 0.2f, 0.2f, 1.f});
  for (int shape = 0; shape < 900; ++shape) {
    const float grey = uniform(random);
    const int left = static_cast<int>(uniform(random) * SIZE);
    const int top = static_cast<int>(uniform(random) * SIZE);
    const int wide = 2 + static_cast<int>(uniform(random) * 40.f);
    const int high = 2 + static_cast<int>(uniform(random) * 40.f);
    const float slant = (shape % 3 == 0) ? (uniform(random) - 0.5f) : 0.f;
    for (int y = top; y < std::min<int>(top + high, SIZE); ++y) {
      for (int x = std::max(0, left + static_cast<int>(slant * static_cast<float>(y - top))); x < std::min<int>(left + wide, SIZE); ++x) picture[size_t(y) * SIZE + x] = {grey, grey, grey, 1.f};
    }
  }
  const auto colour = Texture(SIZE, SIZE, DXGI_FORMAT_R32G32B32A32_FLOAT, picture.data(), 16);
  const auto area = Texture(AREATEX_WIDTH, AREATEX_HEIGHT, DXGI_FORMAT_R8G8_UNORM, areaTexBytes, 2);
  const auto search = Texture(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, DXGI_FORMAT_R8_UNORM, searchTexBytes, 1);
  const auto edges = Texture(SIZE, SIZE, DXGI_FORMAT_R8G8_UNORM, nullptr, 2);
  const auto weights = Texture(SIZE, SIZE, DXGI_FORMAT_R16G16B16A16_UNORM, nullptr, 8);
  // The shipped presets: threshold, search steps, diagonal search steps, corner rounding.
  const std::string header = ReadText(sources / "anti_aliasing.hpp");
  const size_t table = header.find("SMAA_PRESETS = {{");
  std::array<Float4, 2> presets = {};
  if (table == std::string::npos
      || std::sscanf(header.c_str() + table, "SMAA_PRESETS = {{ {%ff, %ff, %ff, %ff}, {%ff, %ff, %ff, %ff},", &presets[0][0], &presets[0][1], &presets[0][2], &presets[0][3], &presets[1][0],
                     &presets[1][1], &presets[1][2], &presets[1][3])
             != 8) {
    Say("SMAA_PRESETS not read", false);
    return;
  }
  const auto drawn = [&](const Float4& preset, const char* own) {
    std::vector<Change> changes;
    if (own != nullptr) {
      for (const char* line : {"#define SMAA_THRESHOLD g_smaa_threshold\n", "#define SMAA_MAX_SEARCH_STEPS g_smaa_search_steps\n",
                               "#define SMAA_MAX_SEARCH_STEPS_DIAG g_smaa_search_steps_diag\n", "#define SMAA_CORNER_ROUNDING g_smaa_corner_rounding\n"}) {
        changes.push_back({"aa_smaa.hlsli", line, ""});
      }
    }
    const std::array<float, 24> settings = {1.f / SIZE, 1.f / SIZE, SIZE, SIZE, preset[0], preset[1], preset[2], preset[3]};
    const auto constants = Constants(settings.data(), sizeof(settings));
    Run(Compile(ReadText(sources / "aa_smaa_edges.cs_5_0.hlsl"), changes, own).Get(), {colour.Get()}, {edges.Get()}, 0, constants.Get(), SIZE, SIZE);
    Run(Compile(ReadText(sources / "aa_smaa_weights.cs_5_0.hlsl"), changes, own).Get(), {edges.Get(), area.Get(), search.Get()}, {weights.Get()}, 0, constants.Get(), SIZE, SIZE);
    return Read<uint64_t>(weights.Get());
  };
  for (const auto& [index, name] : {std::pair{0, "SMAA_PRESET_LOW"}, std::pair{1, "SMAA_PRESET_MEDIUM"}}) {
    const std::vector<uint64_t> wanted = drawn({}, name);
    const std::vector<uint64_t> shown = drawn(presets[index], nullptr);
    const std::vector<uint64_t> rounded = drawn({presets[index][0], presets[index][1], presets[index][2], 25.f}, nullptr);
    uint32_t blended = 0, unlike = 0, unlike_rounded = 0;
    for (size_t texel = 0; texel < wanted.size(); ++texel) {
      blended += (wanted[texel] != 0) ? 1 : 0;
      unlike += (shown[texel] != wanted[texel]) ? 1 : 0;
      unlike_rounded += (rounded[texel] != wanted[texel]) ? 1 : 0;
    }
    Say(std::string(name) + ": " + std::to_string(blended) + " pixels blended, " + std::to_string(unlike) + " unlike SMAA's own preset", unlike == 0 && blended > 10000);
    Say("CONTROL " + std::string(name) + ", corners rounded at 25: " + std::to_string(unlike_rounded) + " unlike", unlike_rounded > 100);
  }
}

// AMD's functions (the constants as hers).
float AmdLight(float value, bool pq) {
  if (pq) {
    const float p = std::pow(value, 0.0126833f);
    return std::pow(std::clamp(p - 0.835938f, 0.f, 1.f) / (18.8516f - 18.6875f * p), 6.27739f);
  }
  return (value < 0.04045f) ? (value / 12.92f) : std::pow(value * (1.f / 1.055f) + (0.055f / 1.055f), 2.4f);
}
float AmdStaticContentFactor(const Float4& frame, const Float4& scene, bool pq) {
  float factor = 0.f;
  for (size_t channel = 0; channel < 3; ++channel) {
    const float a = AmdLight(frame[channel], pq);
    const float b = AmdLight(scene[channel], pq);
    const float most = std::max(a, b);
    factor = std::max(factor, std::clamp((1.f - ((most != 0.f) ? std::min(a, b) / most : 0.f)) / 0.1f, 0.f, 1.f));
  }
  return factor;
}

void InterfaceMask() {
  constexpr UINT SIZE = 256;
  const std::string select = "#define select(condition, a, b) ((condition) ? (a) : (b))\n";  // Shader Model 6's
  const std::string source = Changed(sources / "dlaa_helper/fg_ui.cs_6_0.hlsl", {});
  const std::string not_decoded = Changed(sources / "dlaa_helper/fg_ui.cs_6_0.hlsl", {{"fg_ui.cs_6_0.hlsl", "light = LightOf(presented);", "light = presented;"},
                                                                                      {"fg_ui.cs_6_0.hlsl", "scene_light = LightOf(scene);", "scene_light = scene;"}});
  if (source.empty() || not_decoded.empty()) {
    Say("fg_ui.cs_6_0.hlsl not read", false);
    return;
  }
  for (const bool pq : {true, false}) {
    const float steps = pq ? 1023.f : 255.f;
    std::mt19937 random(2835);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    std::vector<Float4> frame(size_t{SIZE} * SIZE);
    std::vector<Float4> scene(frame.size());
    for (size_t pixel = 0; pixel < frame.size(); ++pixel) {
      const float apart = std::pow(uniform(random), 3.f);  // most of them close
      for (size_t channel = 0; channel < 3; ++channel) {
        const float value = uniform(random);
        const float other = (pixel % 7 == 0) ? value : std::clamp(value + apart * (2.f * uniform(random) - 1.f), 0.f, 1.f);
        frame[pixel][channel] = std::round(value * steps) / steps;
        scene[pixel][channel] = std::round(other * steps) / steps;
      }
      if (pixel % 97 == 0) scene[pixel] = {};
    }
    const float threshold = 2.5f / steps;
    const std::array<uint32_t, 5> settings = {SIZE, SIZE, std::bit_cast<uint32_t>(threshold), 0u, pq ? 1u : 0u};
    const auto constants = Constants(settings.data(), sizeof(settings));
    const auto frame_texture = Texture(SIZE, SIZE, DXGI_FORMAT_R32G32B32A32_FLOAT, frame.data(), 16);
    const auto scene_texture = Texture(SIZE, SIZE, DXGI_FORMAT_R32G32B32A32_FLOAT, scene.data(), 16);
    const auto mask = Texture(SIZE, SIZE, DXGI_FORMAT_R16_UNORM, nullptr, 2);
    const auto debug_view = Texture(SIZE, SIZE, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 4);
    const auto unlike = [&](const std::string& text, uint32_t* between, uint32_t* negative) {
      Run(Compile(select + text).Get(), {frame_texture.Get(), scene_texture.Get()}, {mask.Get(), debug_view.Get()}, 0, constants.Get(), SIZE, SIZE);
      const std::vector<uint16_t> drawn = Read<uint16_t>(mask.Get());
      uint32_t wrong = 0;
      *between = *negative = 0;
      for (size_t pixel = 0; pixel < drawn.size(); ++pixel) {
        const float alpha = drawn[pixel] / 65535.f;
        float largest = 0.f;
        for (size_t channel = 0; channel < 3; ++channel) largest = std::max(largest, std::fabs(frame[pixel][channel] - scene[pixel][channel]));
        const float wanted = (largest > threshold) ? AmdStaticContentFactor(frame[pixel], scene[pixel], pq) : 0.f;
        wrong += (std::fabs(alpha - wanted) > 1.f / 255.f) ? 1 : 0;
        *between += (alpha > 0.02f && alpha < 0.98f) ? 1 : 0;
        bool below = false;
        for (size_t channel = 0; channel < 3; ++channel) below = below || (largest > threshold && frame[pixel][channel] - (1.f - alpha) * scene[pixel][channel] < -1.f / steps);
        *negative += below ? 1 : 0;
      }
      return wrong;
    };
    uint32_t between = 0, negative = 0;
    const uint32_t wrong = unlike(source, &between, &negative);
    const std::string name = pq ? "HDR10" : "SDR";
    Say("interface mask, " + name + ": " + std::to_string(wrong) + " of 65536 pixels over 1 / 255 from AMD's, " + std::to_string(between) + " between 0 and 1, interface colour below 0 at "
            + std::to_string(negative),
        wrong == 0 && between > 500 && negative == 0);
    const uint32_t raw = unlike(not_decoded, &between, &negative);
    Say("CONTROL interface mask, " + name + ", no decoding: " + std::to_string(raw) + " over", raw > 500);
  }
}

// Flat ground or a wall as `camera` sees it: the render pixels' places, exact.
struct View {
  std::array<float, 3> eye;                      // looks along +z, y up
  static constexpr float COT = 1.7320508f;       // 60 degrees up and down, a square picture
  std::array<float, 16> Rows() const {
    return {COT, 0.f, 0.f, -COT * eye[0], 0.f, COT, 0.f, -COT * eye[1], 0.f, 0.f, 0.f, 0.1f, 0.f, 0.f, 1.f, -eye[2]};
  }
};

void KeptLight() {
  constexpr UINT RENDER = 512;
  constexpr float FRAMES = 32.f;
  // The surface: normal . place = offset.
  struct Plane {
    std::array<float, 3> normal;
    float offset;
  };
  struct Seen {
    std::vector<Float4> places, normals;  // the normals toward the camera, x 0.5 + 0.5
  };
  const auto places = [&](const View& view, const Plane& plane) {
    Seen seen = {.places = std::vector<Float4>(size_t{RENDER} * RENDER), .normals = std::vector<Float4>(size_t{RENDER} * RENDER)};
    double height = -plane.offset;  // the camera's, over the plane
    for (size_t axis = 0; axis < 3; ++axis) height += double{plane.normal[axis]} * view.eye[axis];
    const float facing = (height < 0.0) ? -0.5f : 0.5f;
    for (UINT y = 0; y < RENDER; ++y) {
      for (UINT x = 0; x < RENDER; ++x) {
        const std::array<double, 3> way = {((x + 0.5) / RENDER * 2.0 - 1.0) / View::COT, (1.0 - (y + 0.5) / RENDER * 2.0) / View::COT, 1.0};
        double along = 0.0, left = plane.offset;
        for (size_t axis = 0; axis < 3; ++axis) {
          along += plane.normal[axis] * way[axis];
          left -= double{plane.normal[axis]} * view.eye[axis];
        }
        const double depth = left / along;
        if (!(depth > 0.1 && depth < 2000.0)) continue;  // the sky: all 0
        seen.places[size_t(y) * RENDER + x] = {static_cast<float>(view.eye[0] + way[0] * depth), static_cast<float>(view.eye[1] + way[1] * depth),
                                               static_cast<float>(view.eye[2] + depth), static_cast<float>(depth * std::hypot(way[0], way[1], 1.0))};
        seen.normals[size_t(y) * RENDER + x] = {plane.normal[0] * facing + 0.5f, plane.normal[1] * facing + 0.5f, plane.normal[2] * facing + 0.5f, 0.f};
      }
    }
    return seen;
  };
  struct Resolved {
    std::vector<Float4> light, surfaces;
  };
  const std::string source = "#include \"./rt_bounce_resolve.hlsli\"\n";
  // One frame's resolve; `last`: the frame before it (its light replaced by each texel's own column, so what was read shows).
  const auto resolve = [&](const View& view, const Seen& seen, UINT scale, const View* last_view, const Resolved* last, const std::vector<Change>& changes,
                           const std::vector<Float4>* arriving = nullptr) {
    const UINT size = RENDER / scale;
    std::vector<Float4> columns(size_t{size} * size), nothing(size_t{size} * size, Float4{});
    for (size_t texel = 0; texel < columns.size(); ++texel) columns[texel] = {static_cast<float>(texel % size), static_cast<float>(texel / size), 0.f, 1.f};
    struct {
      std::array<float, 16> before, now;
      std::array<uint32_t, 4> sizes;
      std::array<float, 4> settings;
    } const settings = {(last_view != nullptr) ? last_view->Rows() : std::array<float, 16>{}, view.Rows(), {size, size, RENDER, RENDER},
                        {FRAMES, (last != nullptr) ? 1.f : 0.f, static_cast<float>(scale), 0.f}};
    constexpr DXGI_FORMAT FORMAT = DXGI_FORMAT_R32G32B32A32_FLOAT;
    const auto constants = Constants(&settings, sizeof(settings));
    const auto traced = Texture(size, size, FORMAT, (arriving != nullptr) ? arriving->data() : nothing.data(), 16);
    const auto positions = Texture(RENDER, RENDER, FORMAT, seen.places.data(), 16);
    const auto normals = Texture(RENDER, RENDER, FORMAT, seen.normals.data(), 16);
    const auto history = Texture(size, size, FORMAT, columns.data(), 16);
    const auto history_positions = Texture(size, size, FORMAT, (last != nullptr) ? last->surfaces.data() : nothing.data(), 16);
    const auto light = Texture(size, size, FORMAT, nullptr, 16);
    const auto surfaces = Texture(size, size, FORMAT, nullptr, 16);
    Run(Compile(source, changes).Get(), {traced.Get(), positions.Get(), history.Get(), history_positions.Get(), normals.Get()}, {light.Get(), surfaces.Get()}, 0,
        constants.Get(), size, size);
    return Resolved{Read<Float4>(light.Get()), Read<Float4>(surfaces.Get())};
  };
  // The texels whose four taps all lie on the surface last frame, seen at 85 degrees from its normal at most (NRD's test gives no more room
  // from 87 degrees on: max(0.05, N.V)), and how many of them did not read all four.
  const auto dropped = [&](const View& last_view, const Resolved& last, const Resolved& now, const Seen& seen, UINT scale, uint32_t* asked) {
    const int size = static_cast<int>(RENDER / scale);
    uint32_t count = 0;
    *asked = 0;
    for (int y = 0; y < size; ++y) {
      for (int x = 0; x < size; ++x) {
        const Float4& place = seen.places[((size_t(y) * scale + scale / 2) * RENDER) + (size_t(x) * scale) + scale / 2];
        if (place[3] <= 0.f || 4.f / place[3] < 0.0872f) continue;  // the ground lies 4 m under the camera
        const double depth = double{place[2]} - last_view.eye[2];
        const double column = (((((double{place[0]} - last_view.eye[0]) * View::COT / depth * 0.5) + 0.5) * RENDER) - 0.5 - scale / 2) / scale;
        const double row = ((((0.5 - ((double{place[1]} - last_view.eye[1]) * View::COT / depth * 0.5))) * RENDER) - 0.5 - scale / 2) / scale;
        const int left = static_cast<int>(std::floor(column + 1e-3));
        const int top = static_cast<int>(std::floor(row + 1e-3));
        if (left < 0 || top < 0 || left + 1 >= size || top + 1 >= size) continue;
        bool there = true;
        for (int tap = 0; tap < 4; ++tap) there = there && last.surfaces[(size_t(top + (tap >> 1)) * size) + left + (tap & 1)][3] > 0.f;
        if (!there) continue;
        ++*asked;
        const Float4& read = now.light[size_t(y) * size + x];  // (31 / 32 .. 1 / 2) of the column read: half after one kept frame
        count += (read[3] == 2.f && std::fabs(read[0] * 2.f - column) < 0.02 && std::fabs(read[1] * 2.f - row) < 0.02) ? 0 : 1;
      }
    }
    return count;
  };
  const std::vector<Change> tilt_left_out = {{"rt_bounce_resolve.hlsli", "saturate(parallax / 30.f));", "1.f);"}};
  // 80 degrees between the ground's normal and the middle of the picture's way.
  const float angle = 10.f * 3.14159265f / 180.f;
  const Plane ground = {{0.f, std::cos(angle), -std::sin(angle)}, -4.f};
  for (const UINT scale : {1u, 2u, 4u}) {
    const View before = {{0.f, 0.f, 0.f}}, slid = {{0.04f, 0.1f, 0.02f}};
    const Seen seen_before = places(before, ground), seen = places(slid, ground);
    const Resolved first = resolve(before, seen_before, scale, nullptr, nullptr, {});
    uint32_t asked = 0;
    const uint32_t lost = dropped(before, first, resolve(slid, seen, scale, &before, &first, {}), seen, scale, &asked);
    Say("kept light, scale " + std::to_string(scale) + ", ground at 80 degrees, the camera slides: " + std::to_string(lost) + " of " + std::to_string(asked) + " texels lost a tap",
        lost == 0 && asked > 1000);
    const uint32_t planted = dropped(before, first, resolve(slid, seen, scale, &before, &first, tilt_left_out), seen, scale, &asked);
    Say("CONTROL kept light, scale " + std::to_string(scale) + ", the tilt left out: " + std::to_string(planted) + " lost", planted > 100);
    const uint32_t still = dropped(before, first, resolve(before, seen_before, scale, &before, &first, {}), seen_before, scale, &asked);
    Say("kept light, scale " + std::to_string(scale) + ", a camera that stands still: " + std::to_string(still) + " of " + std::to_string(asked) + " not their own texel", still == 0);
    // A wall 20 m away that stood at 21 m last frame; the same wall with last frame's normals turned round.
    const Seen wall = places(before, {{0.f, 0.f, 1.f}, 20.f});
    const auto kept_of = [&](const Resolved& last) {
      const Resolved now = resolve(before, wall, scale, &before, &last, {});
      return std::ranges::count_if(now.light, [](const Float4& texel) { return texel[3] > 1.f; });
    };
    const Resolved same = resolve(before, wall, scale, nullptr, nullptr, {});
    const auto kept_step = kept_of(resolve(before, places(before, {{0.f, 0.f, 1.f}, 21.f}), scale, nullptr, nullptr, {}));
    Resolved turned = same;
    for (Float4& surface : turned.surfaces) surface[3] = 1.f + 2047.f + 4096.f * 2047.f;  // (0, 0, 1): away from the camera
    const auto kept_turned = kept_of(turned);
    const auto kept_same = kept_of(same);
    Say("kept light, scale " + std::to_string(scale) + ", a wall 1 m nearer than last frame: " + std::to_string(kept_step) + " texels kept, turned away: " + std::to_string(kept_turned)
            + ", the same wall: " + std::to_string(kept_same),
        kept_step == 0 && kept_turned == 0 && kept_same == static_cast<long long>(same.light.size()));
    // One texel's light arrives without a number: 0 with no history, else what the history holds (its own column and row).
    const UINT size = RENDER / scale, column = size / 2, row = size / 3;
    std::vector<Float4> arriving(size_t{size} * size, {1.f, 1.f, 1.f, 1.f});
    arriving[size_t{row} * size + column][0] = std::numeric_limits<float>::quiet_NaN();
    const auto stored = [&](const Resolved* last, const std::vector<Change>& changes) {
      return resolve(before, wall, scale, (last != nullptr) ? &before : nullptr, last, changes, &arriving).light[size_t{row} * size + column];
    };
    const Float4 fresh = stored(nullptr, {}), held = stored(&same, {});
    Say("kept light, scale " + std::to_string(scale) + ", a texel without a number: " + std::to_string(fresh[0]) + " with no history, else " + std::to_string(held[0]) + ", "
            + std::to_string(held[1]) + " of " + std::to_string(column) + ", " + std::to_string(row),
        fresh[0] == 0.f && fresh[3] == 0.f && held[3] == 1.f && std::fabs(held[0] - static_cast<float>(column)) < 0.02f && std::fabs(held[1] - static_cast<float>(row)) < 0.02f);
    Say("CONTROL kept light, scale " + std::to_string(scale) + ", taken as it comes: no number stored",
        !std::isfinite(stored(nullptr, {{"rt_bounce_resolve.hlsli", "all(isfinite(traced[id.xy].rgb))", "true"}})[0]));
  }
}

// An upright bar 10 m away, 2 m before a wall, both facing the camera: the wall's light (1) that the bar (0) shows, the mean over its
// pixels in frames 60 to 119. Bars written before the first run, from the same sum on the processor: with the plane out of the depth .94
// and .60 of the wall's light stay on a bar of 1 and 2 pixels (sliding .1 pixel a frame: .91 and .60), with the real normal 0.
void ThinBar() {
  constexpr UINT SIZE = 512;
  constexpr int LAST_FRAMES = 120, FIRST_JUDGED = 60;
  constexpr double BAR = 10.0, WALL = 12.0;
  constexpr DXGI_FORMAT FORMAT = DXGI_FORMAT_R32G32B32A32_FLOAT;
  const double pixel = 2.0 * BAR / View::COT / SIZE;  // metres at the bar
  const std::string source = "#include \"./rt_bounce_resolve.hlsli\"\n";
  const std::vector<Change> plane_from_depth = {
      {"rt_bounce_resolve.hlsli", "static const float3 EYE = EyeOf(view_projection);\n",
       "static const float3 EYE = EyeOf(view_projection);\n"
       "float InverseViewDepth(int2 pixel) { return (positions[pixel].w > 0.f) ? 1.f / dot(view_projection[3], float4(positions[pixel].xyz, 1.f)) : 0.f; }\n"
       "#define DEPTH_NORMAL_DEPTH(texel) InverseViewDepth(texel)\n#define DEPTH_NORMAL_POSITION(texel, depth) (positions[texel].xyz - EYE)\n"
       "#define DEPTH_NORMAL_SIZE int2(sizes.zw)\n#define DEPTH_NORMAL_SKY 0.f\n#include \"./depth_normal.hlsli\"\n"},
      {"rt_bounce_resolve.hlsli", "= BounceNormal(int2(pixel));", "= NvidiaPlaneNormal(int2(pixel), InverseViewDepth(int2(pixel)), position.xyz - EYE);"}};
  const auto halton = [](int index, int base) {
    double fraction = 1.0, value = 0.0;
    for (; index > 0; index /= base) {
      fraction /= base;
      value += fraction * (index % base);
    }
    return value - 0.5;
  };
  const auto shown = [&](ID3D11ComputeShader* shader, int width, double slide) {
    // (0, 0, -1), toward the camera, in both forms: x 0.5 + 0.5, and stereographic / 1.7777 in a view whose z points at the camera.
    const std::vector<Float4> facing(size_t{SIZE} * SIZE, Float4{0.5f, 0.5f, 0.f, 0.f});
    const auto normals = Texture(SIZE, SIZE, FORMAT, facing.data(), 16);
    ComPtr<ID3D11Texture2D> light = Texture(SIZE, SIZE, FORMAT, nullptr, 16), surfaces = Texture(SIZE, SIZE, FORMAT, nullptr, 16);
    View last = {};
    double sum = 0.0;
    size_t count = 0;
    for (int frame = 0; frame < LAST_FRAMES; ++frame) {
      const View view = {{static_cast<float>(frame * slide * pixel), 0.f, 0.f}};
      const double jitter_x = halton(frame % 32 + 1, 2), jitter_y = halton(frame % 32 + 1, 3);
      std::vector<Float4> seen(size_t{SIZE} * SIZE), arriving(seen.size());
      for (UINT y = 0; y < SIZE; ++y) {
        for (UINT x = 0; x < SIZE; ++x) {
          const double way_x = ((x + 0.5 + jitter_x) / SIZE * 2.0 - 1.0) / View::COT;
          const double way_y = (1.0 - (y + 0.5 + jitter_y) / SIZE * 2.0) / View::COT;
          const double across = (view.eye[0] + way_x * BAR) / pixel - 0.5;  // pixels from the bar's left edge
          const bool bar = across >= 0.0 && across < width;
          const double depth = bar ? BAR : WALL;
          const float lit = bar ? 0.f : 1.f;
          seen[size_t(y) * SIZE + x] = {static_cast<float>(view.eye[0] + way_x * depth), static_cast<float>(way_y * depth), static_cast<float>(depth),
                                        static_cast<float>(depth * std::hypot(way_x, way_y, 1.0))};
          arriving[size_t(y) * SIZE + x] = {lit, lit, lit, 1.f};
        }
      }
      const struct {
        std::array<float, 16> before, now;
        std::array<uint32_t, 4> sizes;
        std::array<float, 4> settings;
        std::array<float, 12> view;
      } settings = {last.Rows(), view.Rows(), {SIZE, SIZE, SIZE, SIZE}, {24.f, (frame > 0) ? 1.f : 0.f, 1.f, 0.f}, {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, -1.f, 0.f}};
      const auto constants = Constants(&settings, sizeof(settings));
      const auto traced = Texture(SIZE, SIZE, FORMAT, arriving.data(), 16);
      const auto positions = Texture(SIZE, SIZE, FORMAT, seen.data(), 16);
      const auto next_light = Texture(SIZE, SIZE, FORMAT, nullptr, 16), next_surfaces = Texture(SIZE, SIZE, FORMAT, nullptr, 16);
      Run(shader, {traced.Get(), positions.Get(), light.Get(), surfaces.Get(), normals.Get()}, {next_light.Get(), next_surfaces.Get()}, 0, constants.Get(), SIZE, SIZE);
      light = next_light;
      surfaces = next_surfaces;
      last = view;
      if (frame < FIRST_JUDGED) continue;
      const std::vector<Float4> drawn = Read<Float4>(light.Get());
      for (size_t texel = 0; texel < drawn.size(); ++texel) {
        if (arriving[texel][0] != 0.f) continue;
        sum += drawn[texel][0];
        ++count;
      }
    }
    return (count > 1000) ? (sum / static_cast<double>(count)) : std::numeric_limits<double>::quiet_NaN();  // no number: fails either bar
  };
  for (const bool view_normals : {false, true}) {
    const char* define = view_normals ? "BOUNCE_VIEW_NORMALS" : nullptr;
    const std::string stored = view_normals ? "normals in the view" : "normals in the world";
    const auto real = Compile(source, {}, define), planted = Compile(source, plane_from_depth, define);
    for (const double slide : {0.0, 0.1}) {
      for (const int width : {1, 2}) {
        const std::string name = "thin bar, " + stored + ", " + std::to_string(width) + " px wide, camera " + ((slide == 0.0) ? "still" : "slides .1 px a frame") + ": ";
        const double kept = shown(real.Get(), width, slide);
        Say(name + std::to_string(kept) + " of the wall's light", kept <= 0.01);
        const double fault = shown(planted.Get(), width, slide);
        Say("CONTROL " + name + "its plane out of the depth: " + std::to_string(fault), fault >= ((width == 1) ? 0.8 : 0.45));
      }
    }
  }
}

// Random normals in each host's form: what the resolve keeps for the next frame (a direction in 4095 x 4096 steps) is the world's normal.
void StoredNormals() {
  constexpr UINT SIZE = 64;
  constexpr DXGI_FORMAT FORMAT = DXGI_FORMAT_R32G32B32A32_FLOAT;
  using Rows = std::array<std::array<float, 3>, 3>;
  constexpr Rows WORLD = {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}};
  constexpr Rows TURNED = {{{0.6f, 0.f, 0.8f}, {0.48f, 0.8f, -0.36f}, {-0.64f, 0.6f, 0.48f}}};
  const auto dot = [](const std::array<float, 3>& a, const std::array<float, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  std::mt19937 random(3354);
  std::normal_distribution<float> spread;
  std::vector<std::array<float, 3>> wanted(size_t{SIZE} * SIZE);
  std::vector<Float4> in_world(wanted.size()), in_view(wanted.size());
  for (size_t texel = 0; texel < wanted.size();) {
    std::array<float, 3> normal = {spread(random), spread(random), spread(random)};
    const float length = std::sqrt(dot(normal, normal));
    if (length < 0.1f) continue;
    for (float& axis : normal) axis /= length;
    const float toward = dot(normal, TURNED[2]);
    if (toward < -0.4f) continue;  // the stereographic form holds no normal that looks further away
    wanted[texel] = normal;
    in_world[texel] = {normal[0] * 0.5f + 0.5f, normal[1] * 0.5f + 0.5f, normal[2] * 0.5f + 0.5f, 0.f};
    in_view[texel] = {(dot(normal, TURNED[0]) / (1.f + toward) + 1.7777f) / 3.5554f, (dot(normal, TURNED[1]) / (1.f + toward) + 1.7777f) / 3.5554f, 0.f, 0.f};
    ++texel;
  }
  const std::vector<Float4> places(wanted.size(), {0.f, 0.f, 10.f, 10.f});
  const auto unlike = [&](const char* define, const std::vector<Float4>& stored, const Rows& rows) {
    const struct {
      std::array<float, 16> before, now;
      std::array<uint32_t, 4> sizes;
      std::array<float, 4> settings;
      std::array<Float4, 3> view;
    } settings = {View{}.Rows(), View{}.Rows(), {SIZE, SIZE, SIZE, SIZE}, {24.f, 0.f, 1.f, 0.f},
                  {{{rows[0][0], rows[0][1], rows[0][2], 0.f}, {rows[1][0], rows[1][1], rows[1][2], 0.f}, {rows[2][0], rows[2][1], rows[2][2], 0.f}}}};
    const auto constants = Constants(&settings, sizeof(settings));
    const auto seen = Texture(SIZE, SIZE, FORMAT, places.data(), 16), normals = Texture(SIZE, SIZE, FORMAT, stored.data(), 16);
    const auto light = Texture(SIZE, SIZE, FORMAT, nullptr, 16), surfaces = Texture(SIZE, SIZE, FORMAT, nullptr, 16);
    Run(Compile("#include \"./rt_bounce_resolve.hlsli\"\n", {}, define).Get(), {seen.Get(), seen.Get(), seen.Get(), seen.Get(), normals.Get()}, {light.Get(), surfaces.Get()}, 0,
        constants.Get(), SIZE, SIZE);
    const std::vector<Float4> kept = Read<Float4>(surfaces.Get());
    uint32_t wrong = 0;
    for (size_t texel = 0; texel < kept.size(); ++texel) {
      // PackNormal taken apart: an octahedron's two sides.
      const float row = std::floor(kept[texel][3] / 4096.f);
      const float x = (kept[texel][3] - 1.f - 4096.f * row) / 4094.f * 2.f - 1.f, y = row / 4094.f * 2.f - 1.f;
      std::array<float, 3> normal = {x, y, 1.f - std::fabs(x) - std::fabs(y)};
      if (normal[2] < 0.f) normal = {std::copysign(1.f - std::fabs(y), x), std::copysign(1.f - std::fabs(x), y), normal[2]};
      wrong += (dot(normal, wanted[texel]) / std::sqrt(dot(normal, normal)) > 0.99999f) ? 0 : 1;
    }
    return wrong;
  };
  const uint32_t world = unlike(nullptr, in_world, WORLD), view = unlike("BOUNCE_VIEW_NORMALS", in_view, TURNED);
  Say("stored normals: " + std::to_string(world) + " of 4096 in the world's form, " + std::to_string(view) + " in the view's not the world's normal", world == 0 && view == 0);
  const uint32_t planted = unlike("BOUNCE_VIEW_NORMALS", in_view, WORLD);
  Say("CONTROL stored normals, the view's taken as the world's: " + std::to_string(planted) + " differ", planted > 4000);
}

void PreparedLight() {
  // The pixel shader's body, called for each texel.
  const std::string source =
      "#define main Prepared\n#include \"./rt_bounce_prepare.hlsli\"\n#undef main\nRWTexture2D<float4> written : register(u0);\n"
      "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) { if (all(id.xy < sizes.xy)) written[id.xy] = Prepared(float4(id.xy + .5f, 0.f, 1.f)); }\n";
  constexpr UINT WIDTH = 253, HEIGHT = 142;  // a quarter: 3 columns and 2 rows past the edge; half: 1 column
  const std::vector<Float4> even(size_t{WIDTH} * HEIGHT, {0.5f, 0.25f, 2.f, 1.f});
  const auto scene = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, even.data(), 16);
  for (const UINT scale : {1u, 2u, 4u}) {
    // The first pixel of each texel without a number, of 16 its third infinite.
    std::vector<Float4> holed = even;
    for (UINT y = 0; y < HEIGHT; y += scale) {
      for (UINT x = 0; x < WIDTH; x += scale) {
        holed[(size_t{y} * WIDTH) + x][1] = std::numeric_limits<float>::quiet_NaN();
        if (scale == 4 && x + 2 < WIDTH) holed[(size_t{y} * WIDTH) + x + 2][0] = std::numeric_limits<float>::infinity();
      }
    }
    const auto holed_scene = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, holed.data(), 16);
    const UINT width = (WIDTH + scale - 1) / scale, height = (HEIGHT + scale - 1) / scale;
    const struct {
      std::array<uint32_t, 4> sizes;
      std::array<float, 4> settings;
    } settings = {{width, height, WIDTH, HEIGHT}, {0.f, static_cast<float>(scale), 0.f, 0.f}};
    const auto uneven = [&](const std::vector<Change>& changes, const auto& picture, float tolerance = 0.f) {
      const auto written = Texture(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 16);
      Run(Compile(source, changes).Get(), {picture.Get()}, {written.Get()}, 0, Constants(&settings, sizeof(settings)).Get(), width, height);
      return std::ranges::count_if(Read<Float4>(written.Get()), [&](const Float4& texel) {
        return !std::ranges::equal(texel, even[0], [&](float value, float wanted) { return std::fabs(value - wanted) <= tolerance; });
      });
    };
    const auto off = uneven({}, scene);
    Say("prepared light, scale " + std::to_string(scale) + ", an even picture: " + std::to_string(off) + " of " + std::to_string(width * height) + " texels differ", off == 0);
    if (scale == 1) continue;  // no texel reaches past the edge, none has a second pixel
    const auto left = uneven({}, holed_scene, 1e-6f);  // a third of three: the card's divide
    Say("prepared light, scale " + std::to_string(scale) + ", a pixel of each texel without a number: " + std::to_string(left) + " texels differ", left == 0);
    const auto counted = uneven({{"rt_bounce_prepare.hlsli", "max(counted, 1.f)", "float(scale * scale)"}}, holed_scene, 1e-6f);
    Say("CONTROL prepared light, scale " + std::to_string(scale) + ", those pixels counted: " + std::to_string(counted) + " differ", counted == static_cast<long long>(width) * height);
    const auto planted = uneven({{"rt_bounce_prepare.hlsli", "min(pixel + int2(x, y), last)", "pixel + int2(x, y)"}}, scene);
    Say("CONTROL prepared light, scale " + std::to_string(scale) + ", read past the edge: " + std::to_string(planted) + " differ",
        planted == ((scale == 2) ? height : (width + height - 1)));
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  sources = std::filesystem::path(argv[1]) / "src/games/twattila";
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return 2;
  Particles();
  Corners();
  InterfaceMask();
  KeptLight();
  ThinBar();
  StoredNormals();
  PreparedLight();
  Say("the device stands", device->GetDeviceRemovedReason() == S_OK);
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
