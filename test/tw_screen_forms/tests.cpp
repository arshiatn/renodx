// Three screen shaders in their published form (R-2833, R-2834), the shipped files compiled here (fxc) and run on the graphics card:
// 1. ParticleUpsample (twattila/particle_layer.hlsli): bilinear, or at a depth edge the one layer texel nearest in depth [NV: Jansen
//    and Bavoil 2011, Fast Rendering of Opacity-Mapped Particles, p. 5-6]: 1024 pixels, six written ones among them, against
//    the rule worked out here.
// 2. SMAA's Low and Medium weights (anti_aliasing.hpp SMAA_PRESETS, read out of the file) against SMAA.hlsl compiled with
//    its own SMAA_PRESET_LOW / SMAA_PRESET_MEDIUM: the same bits, on a picture full of corners.
// 3. Frame generation's interface mask (dlaa_helper/fg_ui.cs_6_0.hlsl, HDR10 and SDR) against AMD's CalculateStaticContentFactor
//    [FidelityFX SDK 2.4.0 ffx_frameinterpolation_common.h:53-71, :179-183, :199-208, MIT] written out here: within 1 / 255; and the
//    interface's own colour, frame - (1 - alpha) x HUD-less, never below 0 by more than a step of the format.
// CONTROLS, each must fail its part: the older weights by depth; corners rounded at 25; no decoding to light.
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

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  sources = std::filesystem::path(argv[1]) / "src/games/twattila";
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return 2;
  Particles();
  Corners();
  InterfaceMask();
  Say("the device stands", device->GetDeviceRemovedReason() == S_OK);
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
