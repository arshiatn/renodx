/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's Fog in Reflections (R-2417 part A), on the graphics card: rt_fog_numbers.cs_5_0.hlsl writes the game's fog numbers
// (D3D11), rt_battle_fog.hlsli puts the haze on a ray (D3D12, as the helper compiles it), against the game's own fog draw
// (battlefog00_0xA6A0F887 as the add-on compiles it, D3D11) over 64 of the game's battle weathers, 256 points each:
// B0 our battlefog00 is the game's bytes at Fog Strength 1, over ways of 1 m and more. Shorter ones are printed where they differ:
//    fxc adds the way before the start's - 4, which rounds way / scale to steps of 2^-21; under 0.25 m that is over 1 / 1024 of an
//    opacity below 1e-10.
// B1 a ray that starts at the camera brings what the game's draw leaves of its light, with the fog's own light.
// B2 over a ray from the water, the game's fog on the water completes the whole way's fog. The whole way's truth is the
//    game's draw from a camera placed so that the straight way has the bent one's length, level length and end height.
// B2 near: the same for hits nearer than 10 m, where NVIDIA's sample skips its thin haze.
// B3 no cube, no numbers, an older helper, Warhammer III's numbers: bit for bit as without this.
// L11 what the fog keeps in the shade (t43 the sun's visibility): nothing bound or fully lit, the picture from before NVIDIA's march;
//    in the dark 0.2 of the sun-lit colour and 0.65 of the sky's [NV: dx12_forest_ray_tracing fog_common.h:369, :375], half way half;
//    the same with Fog & Sky Smoothing on; the torches' light (t44) keeps all of itself in the dark [NV: fog_common.h:395].
// L12 Fog Strength is the density's: 1 - max(1 - o, 0.001)^strength of the game's opacity o, in battlefog00, battlefog01 (the game's MSAA) and
//    BattleFogOf; at 1 the bits from before.
// F6 Thrones, which runs Attila's two fog texts, keeps its fog from before: 0.35 of the sun-lit colour and the whole sky in the dark,
//    Fog Strength x the fog's amount, held at 1 after that. The game holds the amount at 1 itself, and its weathers reach up to 2
//    (height and distance fog add up), so the reference is not its opacity x Fog Strength: the amount past 1 is read from the game's
//    own draw with a quarter of both fogs' strengths.
// rt_battle_fog.hlsli also builds for every shader model that reads it (4.0, 4.1, 5.0 pixel; 5.0 and 6.5 compute).
// Every planted fault must be caught by the bar it names.
// tests <repository> <folder of dxcompiler.dll and dxil.dll> <weathers.tsv> <the game's 0xA6A0F887.ps_4_0.cso> <output folder,
// with run.ps1's battlefog .cso files>
#include <d3d11_1.h>
#include <d3dcompiler.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <sstream>

#include "../tw_rt_neeat/gpu.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t SET_COUNT = 64;
constexpr uint32_t POINT_COUNT = 256;
constexpr uint32_t PLACE_COUNT = SET_COUNT * POINT_COUNT;
constexpr uint32_t CUBE_SIDE = 64;
constexpr uint32_t SUN_WIDTH = 16;
constexpr float BAR = 1.f / 1024.f;
constexpr double ROUNDING = 1.0 / (1 << 20);  // L11's "exactly": of the colours that were added
constexpr float NEAREST_HIT = 10.f;  // NVIDIA's skip (raytrace_beauty_gi.rgen.hlsl:1195): the near hits judged apart

using Float4 = std::array<float, 4>;
using Double3 = std::array<double, 3>;

struct Weather {
  float clear_distance = 0.f;
  float colour_blend = 0.f;
  float distance_scale = 0.f;
  float distance_start = 0.f;
  float distance_strength = 0.f;
  float height_strength = 0.f;
  float height_top = 0.f;
};

// The game's buffers of one weather, and the add-on's Fog Strength.
struct Set {
  std::array<Float4, 12> lighting = {};
  std::array<Float4, 3> fog = {};
  float fog_strength = 1.f;
  float sky_smooth = 0.f;  // Fog & Sky Smoothing, at Strength 1
};

// probe.hlsl's Place.
struct Place {
  std::array<float, 3> camera;
  uint32_t set;
  std::array<float, 3> origin;
  float light_scale;
  std::array<float, 3> hit;
  float unused;
  Float4 light;
};

Double3 Minus(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  return {double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]};
}

double Length(const Double3& v) {
  return std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
}

double Level(const Double3& v) {
  return std::hypot(v[0], v[2]);
}

// What the game's fog of `opacity` lets through at a Fog Strength (rt_battle_fog.hlsli FogOfStrength).
double LeftOf(double opacity, double strength) {
  return (strength == 1.0) ? 1.0 - opacity : std::pow(std::max(1.0 - opacity, 0.001), strength);
}

void Must(HRESULT result, const std::string& what) {
  if (FAILED(result)) gpu::Fail(std::format("{} ({:08X})", what, static_cast<uint32_t>(result)));
}

std::string ReadText(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) gpu::Fail("no " + path);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Includes from the folder of the file that names them: D3DCompile's own handler looks for an included file's includes in the first
// file's folder.
class Includes : public ID3DInclude {
 public:
  explicit Includes(std::filesystem::path folder) : folder_(std::move(folder)) {}
  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, const char* name, const void* parent, const void** data, UINT* size) noexcept override {
    const auto from = opened_.find(parent);
    const std::filesystem::path path = (((from == opened_.end()) ? folder_ : from->second.folder) / name).lexically_normal();
    std::string text = ReadText(path.string());
    auto kept = std::make_unique<char[]>(text.size() + 1);
    std::ranges::copy(text, kept.get());
    *data = kept.get();
    *size = static_cast<UINT>(text.size());
    opened_[*data] = {.text = std::move(kept), .folder = path.parent_path()};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(const void*) noexcept override { return S_OK; }

 private:
  struct Opened {
    std::unique_ptr<char[]> text;
    std::filesystem::path folder;
  };
  std::filesystem::path folder_;
  std::map<const void*, Opened> opened_;
};

// `text` with `from` (which stands there once) replaced: a planted fault.
std::string Replaced(std::string text, const std::string& from, const std::string& to) {
  const size_t place = text.find(from);
  if (place == std::string::npos || text.find(from, place + 1) != std::string::npos) gpu::Fail("a planted fault's text does not stand there once: " + from);
  return text.replace(place, from.size(), to);
}

std::vector<Weather> ReadWeathers(const std::string& path) {
  std::istringstream lines(ReadText(path));
  std::string line;
  std::vector<std::string> names;
  std::vector<Weather> weathers;
  while (std::getline(lines, line)) {
    if (line.ends_with('\r')) line.pop_back();
    std::vector<std::string> cells(1);
    for (const char letter : line) {
      if (letter == '\t') {
        cells.emplace_back();
      } else {
        cells.back() += letter;
      }
    }
    if (names.empty()) {
      names = cells;
      continue;
    }
    cells.resize(names.size());
    const auto cell = [&](std::string_view name) { return cells[std::ranges::find(names, name) - names.begin()]; };
    if (cell("pack") != "data.pack" || cell("fog_clear_distance").empty()) continue;
    const auto number = [&](std::string_view name) { return static_cast<float>(std::atof(cell(name).c_str())); };
    weathers.push_back({.clear_distance = number("fog_clear_distance"),
                        .colour_blend = number("fog_colour_blend"),
                        .distance_scale = number("fog_distance_scale"),
                        .distance_start = number("fog_distance_start"),
                        .distance_strength = number("fog_distance_strength"),
                        .height_strength = number("fog_height_strength"),
                        .height_top = number("fog_height_top")});
  }
  return weathers;
}

// A cube's texels as RGBA32F, face by face: a colour a face and a gradient in y.
std::vector<Float4> CubeFaces() {
  constexpr std::array<Float4, 6> COLOURS = {{{1.6f, 0.3f, 0.2f, 1.f}, {0.2f, 1.4f, 0.4f, 1.f}, {0.5f, 0.8f, 1.9f, 1.f},
                                              {1.1f, 0.1f, 1.2f, 1.f}, {0.9f, 1.0f, 0.1f, 1.f}, {0.15f, 0.7f, 0.9f, 1.f}}};
  std::vector<Float4> texels;
  for (uint32_t face = 0; face < 6; ++face) {
    for (uint32_t y = 0; y < CUBE_SIDE; ++y) {
      for (uint32_t x = 0; x < CUBE_SIDE; ++x) {
        const float across = ((x + 0.5f) * 2.f / CUBE_SIDE) - 1.f;
        const float down = ((y + 0.5f) * 2.f / CUBE_SIDE) - 1.f;
        const float height = ((face == 2) ? 1.f : ((face == 3) ? -1.f : -down)) / std::sqrt(1.f + (across * across) + (down * down));
        Float4 texel = COLOURS[face];
        for (int channel = 0; channel < 3; ++channel) texel[channel] *= 0.55f + (0.45f * height);
        texels.push_back(texel);
      }
    }
  }
  return texels;
}

// The game's fog draw and rt_fog_numbers, on D3D11.
class Game {
 public:
  struct FogShader {
    ComPtr<ID3D11PixelShader> shader;
    UINT strength_offset = 0;  // Fog Strength's bytes in the add-on's constants
    UINT smooth_offset = 0;
    UINT smooth_strength_offset = 0;
    bool multisampled = false;  // battlefog01: the sky's cube at t0, the depth behind it
  };

  explicit Game(const std::string& repository) : folder_(repository + "\\src\\games\\twattila\\") {
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    if (adapter == nullptr) gpu::Fail("no adapter");
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
    Must(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device_, nullptr, &context_), "the D3D11 device");
    const std::string triangle = "float4 main(uint id : SV_VertexID) : SV_Position { return float4((id == 2) ? 3 : -1, (id == 1) ? 3 : -1, 0, 1); }";
    const ComPtr<ID3DBlob> vertex = Compile(triangle, "triangle", "vs_4_0");
    Must(device_->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &triangle_), "the triangle");
    const std::string user = "#include \"./rt_battle_fog.hlsli\"\n"
                             "cbuffer numbers : register(b0) { float4 a, b, c, way; }\n"
                             "#define CURVE BattleFogOf(a, b, c, way.x, way.y, way.z).xyxy\n";
    for (const char* target : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
      Compile(user + "float4 main() : SV_Target { return CURVE; }", folder_ + "user.hlsl", target);
    }
    Compile(user + "RWTexture2D<float4> result : register(u0);\n[numthreads(1, 1, 1)] void main() { result[uint2(0, 0)] = CURVE; }", folder_ + "user.hlsl", "cs_5_0");
    std::printf("PASS rt_battle_fog.hlsli builds for ps_4_0, ps_4_1, ps_5_0 and cs_5_0 (cs_6_5: the passes below)\n");
    camera_constants_ = Constants(36 * sizeof(Float4));
    lighting_constants_ = Constants(sizeof(Set::lighting));
    fog_constants_ = Constants(sizeof(Set::fog));
    injection_constants_ = Constants(injection_.size());
    // b9 (rt_local_lights.hlsli): no torch, the glow (rt_light_count.y) 1.
    std::array<Float4, 257> torch_numbers = {};
    torch_numbers[128][1] = 1.f;
    torch_constants_ = Constants(sizeof(torch_numbers));
    context_->UpdateSubresource(torch_constants_.Get(), 0, nullptr, torch_numbers.data(), 0, 0);
    strength_constants_ = Constants(sizeof(Float4));
    constexpr float DEPTH = 1.f;
    const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = &DEPTH, .SysMemPitch = sizeof(DEPTH)};
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> depth;
    Must(device_->CreateTexture2D(&depth_desc, &depth_data, &depth), "the depth");
    Must(device_->CreateShaderResourceView(depth.Get(), nullptr, &depth_), "the depth's view");
    const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
    Must(device_->CreateSamplerState(&sampler, &sampler_), "the sampler");
    const D3D11_TEXTURE2D_DESC target_desc = {.Width = POINT_COUNT, .Height = SET_COUNT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Must(device_->CreateTexture2D(&target_desc, nullptr, &target_), "the target");
    Must(device_->CreateRenderTargetView(target_.Get(), nullptr, &target_view_), "the target's view");
    const D3D11_TEXTURE2D_DESC sun_desc = {.Width = SUN_WIDTH, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    Must(device_->CreateTexture2D(&sun_desc, nullptr, &sun_), "the sun texture");
    Must(device_->CreateUnorderedAccessView(sun_.Get(), nullptr, &sun_view_), "the sun texture's view");
  }

  // A fog shader's code: the game's own, or one of ours with the add-on's constants (all 0 but Fog Strength) at b13.
  FogShader Fog(const std::string& code, bool multisampled, bool games = false) {
    FogShader fog = {.multisampled = multisampled};
    Must(device_->CreatePixelShader(code.data(), code.size(), nullptr, &fog.shader), "a fog shader");
    if (games) return fog;
    ComPtr<ID3D11ShaderReflection> reflection;
    Must(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)), "a fog shader's constants");
    D3D11_SHADER_BUFFER_DESC buffer = {};
    Must(reflection->GetConstantBufferByName("shader_injection")->GetDesc(&buffer), "shader_injection");
    if (buffer.Size > injection_.size()) gpu::Fail("the add-on's constants are larger than the test's");
    ID3D11ShaderReflectionType* injected = reflection->GetConstantBufferByName("shader_injection")->GetVariableByName("shader_injection")->GetType();
    const auto offset_of = [&](const char* name) {
      D3D11_SHADER_TYPE_DESC type = {};
      Must(injected->GetMemberTypeByName(name)->GetDesc(&type), name);
      return type.Offset;
    };
    fog.strength_offset = offset_of("fog_strength");
    fog.smooth_offset = offset_of("sky_smooth");
    fog.smooth_strength_offset = offset_of("sky_smooth_strength");
    return fog;
  }

  // One of our fog files' text (`path`: where its includes are looked for), changed or not.
  FogShader FogOfText(const std::string& text, const std::string& path, bool multisampled) {
    const ComPtr<ID3DBlob> code = Compile(text, path, multisampled ? "ps_4_1" : "ps_4_0", D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY);
    return Fog({static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()}, multisampled);
  }

  // One number for every camera ray: t43, the sun's visibility along it (`channels` 1), or t44, the torches' light on it (4).
  ComPtr<ID3D11ShaderResourceView> OneTexel(const Float4& value, UINT channels) {
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = value.data(), .SysMemPitch = channels * UINT{sizeof(float)}};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = (channels == 1) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    Must(device_->CreateTexture2D(&desc, &data, &texture), "a texel for every ray");
    ComPtr<ID3D11ShaderResourceView> view;
    Must(device_->CreateShaderResourceView(texture.Get(), nullptr, &view), "a texel's view");
    return view;
  }

  ComPtr<ID3D11ShaderResourceView> Cube(const std::vector<Float4>& texels) {
    std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
    for (size_t face = 0; face < faces.size(); ++face) {
      faces[face] = {.pSysMem = texels.data() + (face * CUBE_SIDE * CUBE_SIDE), .SysMemPitch = CUBE_SIDE * sizeof(Float4)};
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = CUBE_SIDE, .Height = CUBE_SIDE, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    ComPtr<ID3D11Texture2D> texture;
    Must(device_->CreateTexture2D(&desc, faces.data(), &texture), "a cube");
    ComPtr<ID3D11ShaderResourceView> view;
    Must(device_->CreateShaderResourceView(texture.Get(), nullptr, &view), "a cube's view");
    return view;
  }

  // One pixel a point: `set_of`, `camera_of` and `end_of` give a point's (its number) weather and way.
  template <typename SetOf, typename CameraOf, typename EndOf>
  std::vector<Float4> Draw(const FogShader& fog, ID3D11ShaderResourceView* cube, const SetOf& set_of, const CameraOf& camera_of, const EndOf& end_of,
                           ID3D11ShaderResourceView* sun_share = nullptr, ID3D11ShaderResourceView* torches = nullptr) {
    context_->ClearState();
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(triangle_.Get(), nullptr, 0);
    context_->PSSetShader(fog.shader.Get(), nullptr, 0);
    // (battlefog01's depth stays unbound, 0: the way's end does not hang on it, below.)
    ID3D11ShaderResourceView* views[] = {fog.multisampled ? cube : depth_.Get(), fog.multisampled ? nullptr : cube};
    context_->PSSetShaderResources(0, 2, views);
    context_->PSSetShaderResources(43, 1, &sun_share);
    context_->PSSetShaderResources(44, 1, &torches);
    context_->PSSetConstantBuffers(9, 1, torch_constants_.GetAddressOf());
    ID3D11SamplerState* samplers[] = {sampler_.Get(), sampler_.Get()};
    context_->PSSetSamplers(0, 2, samplers);
    ID3D11Buffer* constants[] = {camera_constants_.Get(), lighting_constants_.Get(), fog_constants_.Get()};
    context_->PSSetConstantBuffers(0, 3, constants);
    context_->PSSetConstantBuffers(13, 1, injection_constants_.GetAddressOf());
    context_->OMSetRenderTargets(1, target_view_.GetAddressOf(), nullptr);
    for (uint32_t place = 0; place < PLACE_COUNT; ++place) {
      if (place % POINT_COUNT == 0) {
        const Set set = set_of(place / POINT_COUNT);
        context_->UpdateSubresource(lighting_constants_.Get(), 0, nullptr, set.lighting.data(), 0, 0);
        context_->UpdateSubresource(fog_constants_.Get(), 0, nullptr, set.fog.data(), 0, 0);
        injection_ = {};
        std::memcpy(injection_.data() + fog.strength_offset, &set.fog_strength, sizeof(float));
        std::memcpy(injection_.data() + fog.smooth_offset, &set.sky_smooth, sizeof(float));
        constexpr float SMOOTH_STRENGTH = 1.f;
        std::memcpy(injection_.data() + fog.smooth_strength_offset, &SMOOTH_STRENGTH, sizeof(float));
        context_->UpdateSubresource(injection_constants_.Get(), 0, nullptr, injection_.data(), 0, 0);
        context_->Flush();
      }
      // The screen's size 0: every pixel at uv 0, and the inverse view-projection's last column alone the way's end.
      std::array<Float4, 36> camera = {};
      const std::array<float, 3> eye = camera_of(place);
      const std::array<float, 3> end = end_of(place);
      for (int axis = 0; axis < 3; ++axis) {
        camera[0][axis] = eye[axis];
        camera[21 + axis][3] = end[axis];
      }
      camera[24][3] = 1.f;
      context_->UpdateSubresource(camera_constants_.Get(), 0, nullptr, camera.data(), 0, 0);
      const D3D11_VIEWPORT pixel = {.TopLeftX = float(place % POINT_COUNT), .TopLeftY = float(place / POINT_COUNT), .Width = 1.f, .Height = 1.f, .MaxDepth = 1.f};
      context_->RSSetViewports(1, &pixel);
      context_->Draw(3, 0);
    }
    return ReadBack(target_.Get());
  }

  // Each set's sun texture after rt_fog_numbers (`source`: its text, with or without a planted fault).
  std::vector<Float4> FogNumbers(const std::string& source, const std::vector<Set>& sets) {
    const ComPtr<ID3DBlob> code = Compile(source, folder_ + "rt_fog_numbers.cs_5_0.hlsl", "cs_5_0");
    ComPtr<ID3D11ComputeShader> shader;
    Must(device_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "rt_fog_numbers");
    std::vector<Float4> rows;
    for (const Set& set : sets) {
      context_->ClearState();
      constexpr Float4 ZEROS = {};
      context_->ClearUnorderedAccessViewFloat(sun_view_.Get(), ZEROS.data());
      const Float4 strength = {set.fog_strength};
      context_->UpdateSubresource(lighting_constants_.Get(), 0, nullptr, set.lighting.data(), 0, 0);
      context_->UpdateSubresource(fog_constants_.Get(), 0, nullptr, set.fog.data(), 0, 0);
      context_->UpdateSubresource(strength_constants_.Get(), 0, nullptr, strength.data(), 0, 0);
      ID3D11Buffer* constants[] = {lighting_constants_.Get(), fog_constants_.Get(), strength_constants_.Get()};
      context_->CSSetConstantBuffers(0, 3, constants);
      context_->CSSetUnorderedAccessViews(0, 1, sun_view_.GetAddressOf(), nullptr);
      context_->CSSetShader(shader.Get(), nullptr, 0);
      context_->Dispatch(1, 1, 1);
      std::ranges::copy(ReadBack(sun_.Get()), std::back_inserter(rows));
    }
    return rows;
  }

 private:
  static ComPtr<ID3DBlob> Compile(const std::string& source, const std::string& path, const char* target, UINT flags = 0) {
    const std::string major = {target[3], '\0'};
    const std::string minor = {target[5], '\0'};
    const std::array<D3D_SHADER_MACRO, 3> defines = {{{"__SHADER_TARGET_MAJOR", major.c_str()}, {"__SHADER_TARGET_MINOR", minor.c_str()}, {}}};
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    Includes includes(std::filesystem::path(path).parent_path());
    if (FAILED(D3DCompile(source.data(), source.size(), path.c_str(), defines.data(), &includes, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3 | flags, 0, &code, &errors))) {
      gpu::Fail(path + ": " + ((errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : ""));
    }
    return code;
  }

  ComPtr<ID3D11Buffer> Constants(size_t size) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(size), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> buffer;
    Must(device_->CreateBuffer(&desc, nullptr, &buffer), "a constant buffer");
    return buffer;
  }

  std::vector<Float4> ReadBack(ID3D11Texture2D* source) {
    D3D11_TEXTURE2D_DESC desc = {};
    source->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Must(device_->CreateTexture2D(&desc, nullptr, &staging), "a staging texture");
    context_->CopyResource(staging.Get(), source);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read back");
    std::vector<Float4> texels(static_cast<size_t>(desc.Width) * desc.Height);
    for (UINT y = 0; y < desc.Height; ++y) {
      std::memcpy(texels.data() + (static_cast<size_t>(y) * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch), desc.Width * sizeof(Float4));
    }
    context_->Unmap(staging.Get(), 0);
    return texels;
  }

  std::string folder_;
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  ComPtr<ID3D11VertexShader> triangle_;
  ComPtr<ID3D11Buffer> camera_constants_;
  ComPtr<ID3D11Buffer> lighting_constants_;
  ComPtr<ID3D11Buffer> fog_constants_;
  ComPtr<ID3D11Buffer> injection_constants_;
  ComPtr<ID3D11Buffer> torch_constants_;
  ComPtr<ID3D11Buffer> strength_constants_;
  std::array<uint8_t, 4096> injection_ = {};
  ComPtr<ID3D11ShaderResourceView> depth_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11Texture2D> target_;
  ComPtr<ID3D11RenderTargetView> target_view_;
  ComPtr<ID3D11Texture2D> sun_;
  ComPtr<ID3D11UnorderedAccessView> sun_view_;
};

// probe.hlsl's passes, on D3D12 as the helper runs them.
class Helper {
 public:
  Helper(const std::string& repository, const std::string& dxc_folder, const std::vector<Float4>& fog_cube)
      : device_(dxc_folder), probe_(repository + "\\test\\tw_battle_fog\\probe.hlsl"), shipped_(repository + "\\src\\games\\twattila") {
    places_ = device_.Buffer(PLACE_COUNT * sizeof(Place));
    results_ = device_.Buffer(PLACE_COUNT * sizeof(Float4));
    sun_ = device_.Texture(SUN_WIDTH, SET_COUNT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    // As the bridge's texture: the reflection pass's cube in slices 0 to 5 (here another colour), the fog's in 6 to 11.
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = CUBE_SIDE, .Height = CUBE_SIDE, .DepthOrArraySize = 12, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}};
    Must(device_.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&cube_)), "the helper's cube");
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, 12> footprints = {};
    uint64_t total = 0;
    device_.device->GetCopyableFootprints(&desc, 0, 12, 0, footprints.data(), nullptr, nullptr, &total);
    std::vector<uint8_t> bytes(total);
    for (uint32_t slice = 0; slice < 12; ++slice) {
      for (uint32_t y = 0; y < CUBE_SIDE; ++y) {
        for (uint32_t x = 0; x < CUBE_SIDE; ++x) {
          Float4 texel = fog_cube[(((slice % 6) * CUBE_SIDE + y) * CUBE_SIDE) + x];
          if (slice < 6) {
            for (float& channel : texel) channel = 2.f - channel;
          }
          std::memcpy(bytes.data() + footprints[slice].Offset + (static_cast<size_t>(y) * footprints[slice].Footprint.RowPitch) + (x * sizeof(Float4)), texel.data(), sizeof(Float4));
        }
      }
    }
    const ComPtr<ID3D12Resource> upload = device_.Upload(bytes.data(), bytes.size());
    for (uint32_t slice = 0; slice < 12; ++slice) {
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = cube_.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprints[slice]};
      device_.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    const D3D12_RESOURCE_BARRIER written = {.Transition = {.pResource = cube_.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_COPY_DEST, .StateAfter = D3D12_RESOURCE_STATE_COMMON}};
    device_.list->ResourceBarrier(1, &written);
    device_.Finish();
  }

  // `fog_folder`: where rt_battle_fog.hlsli is read (a planted fault's folder; empty: the shipped file).
  gpu::Pass Compile(const std::string& entry, const std::string& fog_folder = {}) {
    std::vector<std::string> flags;
    for (const std::string& folder : {fog_folder, shipped_}) {
      if (!folder.empty()) {
        flags.emplace_back("-I");
        flags.push_back(folder);
      }
    }
    return device_.Compile(probe_, entry, flags);
  }

  enum class Cube : uint8_t { FOG, REFLECTION, NONE };

  std::vector<Float4> Run(gpu::Pass* pass, const std::vector<Place>& places, const std::vector<Float4>& sun_rows, Cube cube = Cube::FOG) {
    device_.Write(places_.Get(), places.data(), places.size() * sizeof(Place));
    device_.WriteTexture(sun_.Get(), sun_rows.data(), sizeof(Float4));
    device_.Execute();
    device_.Bind(pass, {{"places", {.resource = places_.Get(), .elements = PLACE_COUNT, .stride = sizeof(Place)}},
                        {"sun_rows", {.resource = sun_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"results", {.resource = results_.Get(), .elements = PLACE_COUNT, .stride = sizeof(Float4)}}});
    // The cube's view, over the plain one Bind made in its place.
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    gpu::Device::ForEachBinding(*pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type == D3D_SIT_SAMPLER || bind.Type == D3D_SIT_CBUFFER) return;
      if (std::string_view(bind.Name) == "fog_sky") {
        const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                      .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .TextureCubeArray = {.MipLevels = 1, .First2DArrayFace = (cube == Cube::FOG) ? 6u : 0u, .NumCubes = 1}};
        device_.device->CreateShaderResourceView((cube == Cube::NONE) ? nullptr : cube_.Get(), &view, handle);
      }
      handle.ptr += device_.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    });
    device_.Dispatch(pass, PLACE_COUNT / 64, 1, 1);
    device_.Execute();
    return device_.Read<Float4>(results_.Get(), PLACE_COUNT);
  }

 private:
  gpu::Device device_;
  std::string probe_;
  std::string shipped_;
  ComPtr<ID3D12Resource> places_;
  ComPtr<ID3D12Resource> results_;
  ComPtr<ID3D12Resource> sun_;
  ComPtr<ID3D12Resource> cube_;
};

struct Bar {
  uint32_t judged = 0;
  uint32_t failed = 0;
  double worst = 0.0;  // in units of the bar; a bit bar: 1 where it fails

  void Judge(double error, double allowed) {
    const double share = (error <= allowed) ? ((allowed > 0.0) ? error / allowed : 0.0) : std::max(error / std::max(allowed, 1e-30), 1.0000001);
    ++judged;
    if (!(share <= 1.0)) ++failed;
    worst = std::isnan(share) ? INFINITY : std::max(worst, share);
  }
  void JudgeBits(const Float4& got, const Float4& wanted, size_t channels = 3) {
    ++judged;
    if (std::memcmp(got.data(), wanted.data(), channels * sizeof(float)) != 0) {
      ++failed;
      worst = 1.0;
    }
  }
};

using Bars = std::map<std::string, Bar>;

}  // namespace

int main(int argc, char** argv) {
  if (argc != 6) gpu::Fail("tests <repository> <dxc folder> <weathers.tsv> <the game's 0xA6A0F887.ps_4_0.cso> <output folder>");
  const std::string repository = argv[1];
  const std::string output = argv[5];
  std::mt19937 random(2417);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  const auto log_uniform = [&](double low, double high) { return std::exp(uniform(std::log(low), std::log(high))); };

  std::vector<Weather> weathers = ReadWeathers(argv[3]);
  std::printf("%zu battle weathers\n", weathers.size());
  std::ranges::shuffle(weathers, random);
  std::vector<Weather> chosen;
  // The first `count` of a kind, taken out of the list.
  const auto take = [&](uint32_t count, const auto& kind) {
    for (auto weather = weathers.begin(); count != 0 && weather != weathers.end();) {
      if (kind(*weather)) {
        chosen.push_back(*weather);
        weather = weathers.erase(weather);
        --count;
      } else {
        ++weather;
      }
    }
    if (count != 0) gpu::Fail("too few weathers of a kind");
  };
  take(2, [](const Weather& weather) { return weather.distance_strength >= 1.f; });
  take(2, [](const Weather& weather) { return weather.height_top == 0.f; });
  take(24, [](const Weather& weather) { return weather.height_strength > 0.f; });
  take(SET_COUNT - 28, [](const Weather&) { return true; });

  std::vector<Set> sets;
  std::vector<Place> from_camera;
  std::vector<Place> from_water;
  for (uint32_t index = 0; index < SET_COUNT; ++index) {
    const Weather& weather = chosen[index];
    const bool hdr = index % 2 == 0;
    Set set;
    const double sun_height = uniform(-1.0, 1.0);
    const double turn = uniform(0.0, 6.283185);
    const double sun_level = std::sqrt(1.0 - (sun_height * sun_height));
    set.lighting[0] = {1.f, float(sun_level * std::cos(turn)), float(sun_height), float(sun_level * std::sin(turn))};
    for (int channel = 0; channel < 3; ++channel) {
      set.lighting[1][channel] = float(uniform(0.2, 3.0) * (hdr ? 250.0 : 1.0));
      set.fog[0][channel] = float(uniform(0.0, 1.0));
    }
    set.lighting[11][0] = hdr ? 1.f : 0.f;
    set.fog[0][3] = weather.distance_start;
    set.fog[1] = {weather.distance_strength, weather.distance_scale, (index % 4 == 3) ? float(uniform(0.5, 10.0)) : 0.f, weather.height_top};
    set.fog[2] = {weather.height_strength, weather.colour_blend, weather.clear_distance, 0.f};
    set.fog_strength = (index % 4 < 2) ? 1.f : float(uniform(0.3, 1.5));
    sets.push_back(set);
    for (uint32_t point = 0; point < POINT_COUNT; ++point) {
      const auto way = [&](const std::array<float, 3>& start, double low, double high, double metres) {
        const double height = uniform(low, high);
        const double angle = uniform(0.0, 6.283185);
        const double level = std::sqrt(1.0 - (height * height));
        return std::array<float, 3>{float(start[0] + (metres * level * std::cos(angle))), float(start[1] + (metres * height)), float(start[2] + (metres * level * std::sin(angle)))};
      };
      const std::array<float, 3> camera = {float(uniform(-600.0, 600.0)), float(uniform(2.0, 200.0)), float(uniform(-600.0, 600.0))};
      const Float4 light = {float(uniform(0.0, 2.0)), float(uniform(0.0, 2.0)), float(uniform(0.0, 2.0)), 1.f};
      from_camera.push_back({.camera = camera, .set = index, .origin = camera, .light_scale = 1.f, .hit = way(camera, -0.3, 0.9, log_uniform(0.1, 5000.0)), .light = light});
      const std::array<float, 3> water = way(camera, -0.8, -0.02, log_uniform(5.0, 2000.0));
      from_water.push_back({.camera = camera, .set = index, .origin = water, .light_scale = 1.f, .hit = way(water, -0.1, 0.9, log_uniform(0.1, 5000.0)), .light = {1.f, 1.f, 1.f, 1.f}});
    }
  }
  std::vector<Place> from_water_dark = from_water;
  for (Place& place : from_water_dark) place.light_scale = 0.f;

  const std::vector<Float4> faces = CubeFaces();
  Game game(repository);
  const Game::FogShader ours = game.Fog(ReadText(output + "\\twattila_battlefog00.cso"), false);
  const Game::FogShader games = game.Fog(ReadText(argv[4]), false, true);
  const ComPtr<ID3D11ShaderResourceView> cube = game.Cube(faces);
  const ComPtr<ID3D11ShaderResourceView> black = game.Cube(std::vector<Float4>(faces.size(), Float4{0.f, 0.f, 0.f, 1.f}));
  const ComPtr<ID3D11ShaderResourceView> white = game.Cube(std::vector<Float4>(faces.size(), Float4{1.f, 1.f, 1.f, 1.f}));
  const auto own_set = [&](uint32_t set) { return sets[set]; };
  const auto colourless = [&](uint32_t set) {
    Set changed = sets[set];
    changed.lighting[1] = {};
    return changed;
  };
  // A fog that is all sky at any way: its colour is the game's own read of the cube.
  const auto all_sky = [&](uint32_t set) {
    Set changed = sets[set];
    changed.fog[1] = {0.f, 0.f, 0.f, 1e9f};
    changed.fog[2] = {10.f, 1.f, 1.f, 0.f};
    return changed;
  };
  // A camera whose straight way to the hit has the bent way's length, level length and end height.
  const auto unbent_camera = [&](uint32_t index) {
    const Place& place = from_water[index];
    const Double3 before = Minus(place.origin, place.camera);
    const Double3 leg = Minus(place.hit, place.origin);
    const double length = Length(before) + Length(leg);
    const double level = Level(before) + Level(leg);
    return std::array<float, 3>{float(place.hit[0] - level), float(place.hit[1] - std::sqrt(std::max((length * length) - (level * level), 0.0))), place.hit[2]};
  };
  const auto straight = game.Draw(ours, cube.Get(), own_set, [&](uint32_t i) { return from_camera[i].camera; }, [&](uint32_t i) { return from_camera[i].hit; });
  const auto straight_games = game.Draw(games, cube.Get(), own_set, [&](uint32_t i) { return from_camera[i].camera; }, [&](uint32_t i) { return from_camera[i].hit; });
  const auto front = game.Draw(ours, cube.Get(), own_set, [&](uint32_t i) { return from_water[i].camera; }, [&](uint32_t i) { return from_water[i].origin; });
  const auto whole_sunlit = game.Draw(ours, black.Get(), own_set, unbent_camera, [&](uint32_t i) { return from_water[i].hit; });
  const auto whole_sky_share = game.Draw(ours, white.Get(), colourless, unbent_camera, [&](uint32_t i) { return from_water[i].hit; });
  const auto sky_along_ray = game.Draw(ours, cube.Get(), all_sky, [&](uint32_t i) { return from_water[i].origin; }, [&](uint32_t i) { return from_water[i].hit; });

  // The fog's amount before the game holds it at 1: its curve is linear in the height fog's and the distance fog's strength (each at
  // most 1, their sum at most 2), so a quarter of both draws a quarter of it.
  const auto quarter_set = [&](uint32_t set) {
    Set changed = sets[set];
    changed.fog[1][1] *= 0.25f;
    changed.fog[2][0] *= 0.25f;
    return changed;
  };
  const auto quarter = game.Draw(games, cube.Get(), quarter_set, [&](uint32_t i) { return from_camera[i].camera; }, [&](uint32_t i) { return from_camera[i].hit; });

  Bars shipped;
  uint32_t past_1 = 0;
  for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
    const double amount = 4.0 * quarter[index][3];
    past_1 += amount > 1.0 ? 1u : 0u;
    // Held at 1 it is the game's opacity: a quarter is a power of 2, which rounds nothing.
    shipped["F6 amount"].Judge(std::abs(std::min(amount, 1.0) - straight_games[index][3]), ROUNDING);
  }
  std::printf("the game's fog amounts to more than 1 at %u of %u points\n", past_1, PLACE_COUNT);
  uint32_t hazy = 0;
  for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
    if (sets[index / POINT_COUNT].fog_strength != 1.f) continue;
    hazy += straight[index][3] > 0.01f ? 1u : 0u;
    for (int channel = 0; channel < 4; ++channel) {
      const double ours = straight[index][channel];
      const double games = straight_games[index][channel];
      const double allowed = BAR * std::max(std::abs(ours), std::abs(games));
      const double metres = Length(Minus(from_camera[index].hit, from_camera[index].camera));
      if (metres >= 1.0) {
        shipped["B0"].Judge(std::abs(ours - games), allowed);
      } else if (!(std::abs(ours - games) <= allowed)) {
        std::printf("INFO B0, a way of %.3f m (not judged): point %u, channel %d, ours %.9g, the game's %.9g\n", metres, index, channel, ours, games);
      }
    }
  }
  std::printf("the game's fog hides more than 1 %% at %u points of Fog Strength 1\n", hazy);
  // There the B2 bars see next to nothing of the ray (as the picture): what they judge is the rest.
  const auto hidden = std::ranges::count_if(front, [](const Float4& texel) { return texel[3] > 0.999f; });
  std::printf("the game's fog hides more than 99.9 %% of the water itself at %lld of %u points\n", static_cast<long long>(hidden), PLACE_COUNT);

  const auto judge_camera = [&](const std::vector<Float4>& got, Bars* bars) {
    for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
      const double opacity = straight[index][3];
      for (int channel = 0; channel < 3; ++channel) {
        const double wanted = (from_camera[index].light[channel] * (1.0 - opacity)) + (straight[index][channel] * opacity);
        (*bars)["B1"].Judge(std::abs(got[index][channel] - wanted), BAR * std::max(std::abs(wanted), double(std::abs(got[index][channel]))));
      }
    }
  };
  // `lit` and `dark`: a light of 1 and of 0 through the haze, so what is left and what is added stand apart.
  const auto judge_water = [&](const std::vector<Float4>& lit, const std::vector<Float4>& dark, Bars* bars) {
    for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
      const std::string kind = (Length(Minus(from_water[index].hit, from_water[index].origin)) < NEAREST_HIT) ? "B2 near " : "B2 ";
      const double taken = front[index][3];
      const double whole = std::max(double(whole_sunlit[index][3]), taken);
      for (int channel = 0; channel < 3; ++channel) {
        const double fog_light = whole_sunlit[index][channel] + (double(whole_sky_share[index][channel]) * sky_along_ray[index][channel]);
        const double left = double(lit[index][channel]) - dark[index][channel];
        (*bars)[kind + "opacity"].Judge(std::abs((left * (1.0 - taken)) - (1.0 - whole)), BAR);
        (*bars)[kind + "added"].Judge(std::abs((dark[index][channel] * (1.0 - taken)) - (fog_light * (whole - taken))), BAR * std::max(fog_light, 1e-6));
      }
    }
  };
  const auto judge_bits = [&](const std::vector<Float4>& got, const std::vector<Float4>& wanted, const char* bar, Bars* bars) {
    for (uint32_t index = 0; index < PLACE_COUNT; ++index) (*bars)[bar].JudgeBits(got[index], wanted[index]);
  };

  const std::string numbers_text = ReadText(repository + "\\src\\games\\twattila\\rt_fog_numbers.cs_5_0.hlsl");
  const std::string fog_text = ReadText(repository + "\\src\\games\\twattila\\rt_battle_fog.hlsli");
  const std::vector<Float4> numbers = game.FogNumbers(numbers_text, sets);
  std::vector<Float4> plain;
  for (const Place& place : from_camera) plain.push_back(place.light);
  // Warhammer III's numbers in plausible sizes (rt_fog_learn.cs_5_0.hlsl's layout).
  std::vector<Float4> warhammer(SET_COUNT * SUN_WIDTH);
  for (uint32_t set = 0; set < SET_COUNT; ++set) {
    Float4* const texels = warhammer.data() + (static_cast<size_t>(set) * SUN_WIDTH) + 9;
    texels[0] = {float(uniform(0.1, 1.0)), float(uniform(0.1, 1.0)), float(uniform(0.1, 1.0)), 1.f};
    texels[1] = {float(uniform(50.0, 300.0)), float(uniform(-20.0, 40.0)), float(uniform(0.0, 1.0)), float(uniform(0.0, 1.0))};
    texels[2] = {float(uniform(0.0, 300.0)), float(uniform(0.0, 300.0)), 1.f, 1.f};
    texels[3] = {5.8e-6f, 1.35e-5f, 3.31e-5f, 2.2e-5f};
    texels[4] = {0.000206276105f, 0.00120224594f, 0.0125f, 1.f};
  }

  Helper helper(repository, argv[2], faces);
  gpu::Pass older = helper.Compile("through_leg_fog");
  const std::vector<Float4> warhammer_wanted = helper.Run(&older, from_water, warhammer);
  // Every bar of one build of the two files.
  const auto judge_all = [&](gpu::Pass* pass, const std::vector<Float4>& rows, Helper::Cube bound, Bars* bars) {
    for (uint32_t index = 0; index < rows.size(); ++index) {
      // The three texels of the curve are judged by what they give; the fog's own colour and the untouched ones here, with
      // their w (texel 9's is what an older helper asks).
      const uint32_t texel = index % SUN_WIDTH;
      const Float4& colour = sets[index / SUN_WIDTH].fog[0];
      if (texel < 10 || texel > 12) (*bars)["B1 texels"].JudgeBits(rows[index], (texel == 13) ? Float4{colour[0], colour[1], colour[2]} : Float4{}, 4);
      // Compilers may take an infinity for impossible: each of the four texels is finite, at distance strength 1 too.
      if (texel >= 10 && texel <= 13) (*bars)["B1 finite"].Judge(std::ranges::all_of(rows[index], [](float value) { return std::isfinite(value); }) ? 0.0 : 1.0, 0.5);
    }
    judge_camera(helper.Run(pass, from_camera, rows, bound), bars);
    judge_water(helper.Run(pass, from_water, rows, bound), helper.Run(pass, from_water_dark, rows, bound), bars);
    judge_bits(helper.Run(pass, from_camera, rows, Helper::Cube::NONE), plain, "B3 no cube", bars);
    judge_bits(helper.Run(pass, from_camera, std::vector<Float4>(rows.size()), bound), plain, "B3 no numbers", bars);
    judge_bits(helper.Run(&older, from_camera, rows, bound), plain, "B3 older helper", bars);
    judge_bits(helper.Run(pass, from_water, warhammer, bound), warhammer_wanted, "B3 Warhammer III", bars);
  };
  gpu::Pass through_fog = helper.Compile("through_fog");
  judge_all(&through_fog, numbers, Helper::Cube::FOG, &shipped);

  // L11, L12, F6: one fog shader of ours against what it did before NVIDIA's march (`before`) and against the game's.
  const auto camera_from = [&](uint32_t i) { return from_camera[i].camera; };
  const auto camera_to = [&](uint32_t i) { return from_camera[i].hit; };
  const auto with_strength = [&](float strength) {
    return [&sets, strength](uint32_t set) {
      Set changed = sets[set];
      changed.fog_strength = strength;
      return changed;
    };
  };
  const auto judge_shade = [&](const Game::FogShader& fog, double keeps_sun, double keeps_sky, const char* bar, Bars* bars) {
    constexpr Float4 TORCHES = {2.f, 1.f, 0.5f, 0.f};
    const ComPtr<ID3D11ShaderResourceView> torches = game.OneTexel(TORCHES, 4);
    for (const float smooth : {0.f, 2.f}) {
      const auto smoothed = [smooth](const auto& set_of) {
        return [&set_of, smooth](uint32_t index) {
          Set changed = set_of(index);
          changed.sky_smooth = smooth;
          return changed;
        };
      };
      // The sun-lit colour alone, the sky's alone, both, both and the torches'.
      const auto parts = [&](ID3D11ShaderResourceView* share) {
        return std::array<std::vector<Float4>, 4>{game.Draw(fog, black.Get(), smoothed(own_set), camera_from, camera_to, share), game.Draw(fog, cube.Get(), smoothed(colourless), camera_from, camera_to, share),
                                                  game.Draw(fog, cube.Get(), smoothed(own_set), camera_from, camera_to, share), game.Draw(fog, cube.Get(), smoothed(own_set), camera_from, camera_to, share, torches.Get())};
      };
      const auto lit = parts(nullptr);
      for (const float visible : {0.f, 0.5f, 1.f}) {
        const auto shaded = parts(game.OneTexel({visible}, 1).Get());
        const double sun = std::lerp(keeps_sun, 1.0, double(visible));
        const double sky = std::lerp(keeps_sky, 1.0, double(visible));
        for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
          const Set& set = sets[index / POINT_COUNT];
          for (int channel = 0; channel < 3; ++channel) {
            const double fog_light = 1.5 * set.fog[0][channel] * ((set.lighting[11][0] > 0.f) ? 0.004 : 1.0);
            // The colours the shader adds and takes away again: the sun-lit one, the cube's (at most 2).
            const double scale = 2.0 + (fog_light * set.lighting[1][channel] * std::abs(set.lighting[0][2]));
            const double wanted_sun = lit[0][index][channel] * sun;
            const double wanted_sky = lit[1][index][channel] * sky;
            const double wanted_torches = fog_light * TORCHES[channel];
            (*bars)[bar].Judge(std::abs(shaded[0][index][channel] - wanted_sun), ROUNDING * scale);
            (*bars)[bar].Judge(std::abs(shaded[1][index][channel] - wanted_sky), ROUNDING * scale);
            (*bars)[bar].Judge(std::abs(shaded[2][index][channel] - (wanted_sun + wanted_sky)), ROUNDING * scale);
            (*bars)[bar].Judge(std::abs(shaded[3][index][channel] - (wanted_sun + wanted_sky + wanted_torches)), ROUNDING * (scale + wanted_torches));
          }
          (*bars)[bar].Judge(std::abs(shaded[2][index][3] - lit[2][index][3]), 0.0);
        }
      }
    }
  };
  constexpr std::array<float, 7> STRENGTHS = {0.f, 0.1f, 0.3f, 0.5f, 1.f, 1.5f, 2.f};
  const auto judge_strength = [&](const Game::FogShader& fog, bool density, const char* bar, Bars* bars) {
    for (const float strength : STRENGTHS) {
      const auto drawn = game.Draw(fog, cube.Get(), with_strength(strength), camera_from, camera_to);
      for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
        if (Length(Minus(from_camera[index].hit, from_camera[index].camera)) < 1.0) continue;  // as B0
        const double wanted = density ? 1.0 - LeftOf(straight_games[index][3], strength) : std::min(4.0 * quarter[index][3] * strength, 1.0);
        (*bars)[bar].Judge(std::abs(drawn[index][3] - wanted), BAR);
      }
    }
  };
  struct FogFile {
    std::string path;
    std::string code;
    bool multisampled;
  };
  const std::string games_folder = repository + "\\src\\games\\";
  const std::array<FogFile, 2> attilas = {{{games_folder + "twattila\\shaders\\battlefog00_0xA6A0F887.ps_4_0.hlsl", output + "\\twattila_battlefog00.cso", false},
                                           {games_folder + "twattila\\shaders\\battlefog01_0xA538288B.ps_4_1.hlsl", output + "\\twattila_battlefog01.cso", true}}};
  const std::array<FogFile, 2> thrones = {{{games_folder + "twthronesofbritannia\\shaders\\battlefog00_0xA6A0F887.ps_4_0.hlsl", output + "\\twthronesofbritannia_battlefog00.cso", false},
                                           {games_folder + "twthronesofbritannia\\shaders\\battlefog01_0xA538288B.ps_4_1.hlsl", output + "\\twthronesofbritannia_battlefog01.cso", true}}};
  for (const FogFile& file : attilas) {
    const Game::FogShader fog = game.Fog(ReadText(file.code), file.multisampled);
    const Game::FogShader before = game.FogOfText("#define FOG_BEFORE_MARCH\n" + ReadText(file.path), file.path, file.multisampled);
    judge_strength(fog, true, "L12", &shipped);
    const auto at_1 = game.Draw(fog, cube.Get(), with_strength(1.f), camera_from, camera_to);
    const auto at_1_before = game.Draw(before, cube.Get(), with_strength(1.f), camera_from, camera_to);
    for (uint32_t index = 0; index < PLACE_COUNT; ++index) shipped["L11 L12 as before"].JudgeBits(at_1[index], at_1_before[index], 4);
  }
  judge_shade(ours, 0.2, 0.65, "L11", &shipped);
  for (const FogFile& file : thrones) {
    const Game::FogShader fog = game.Fog(ReadText(file.code), file.multisampled);
    judge_strength(fog, false, "F6 strength", &shipped);
    if (!file.multisampled) judge_shade(fog, 0.35, 1.0, "F6 shade", &shipped);
  }
  // BattleFogOf at the same strengths: what is left of a light of 1.
  std::vector<Place> lit_places = from_camera;
  for (Place& place : lit_places) place.light = {1.f, 1.f, 1.f, 1.f};
  std::vector<Place> dark_places = from_camera;
  for (Place& place : dark_places) place.light_scale = 0.f;
  for (const float strength : STRENGTHS) {
    std::vector<Set> changed;
    for (uint32_t set = 0; set < SET_COUNT; ++set) changed.push_back(with_strength(strength)(set));
    const std::vector<Float4> rows = game.FogNumbers(numbers_text, changed);
    const auto lit = helper.Run(&through_fog, lit_places, rows);
    const auto dark = helper.Run(&through_fog, dark_places, rows);
    for (uint32_t index = 0; index < PLACE_COUNT; ++index) {
      if (Length(Minus(from_camera[index].hit, from_camera[index].camera)) < 1.0) continue;
      // (The two sums hold the fog's own light, up to about 5: their difference's rounding on top.)
      shipped["L12 rays"].Judge(std::abs((double(lit[index][0]) - dark[index][0]) - LeftOf(straight_games[index][3], strength)), BAR + (ROUNDING * std::abs(dark[index][0])));
    }
  }
  bool passed = true;
  for (const auto& [name, bar] : shipped) {
    const bool good = bar.judged != 0 && bar.failed == 0;
    passed = passed && good;
    std::printf("%s %-18s %7u judged, %u over, worst %.3f of the bar\n", good ? "PASS" : "FAIL", name.c_str(), bar.judged, bar.failed, bar.worst);
  }
  const auto unlike = std::ranges::count_if(warhammer_wanted, [](const Float4& texel) { return texel[0] != 1.f; });
  std::printf("%s Warhammer III's numbers change the light at %lld points\n", (unlike != 0) ? "PASS" : "FAIL", static_cast<long long>(unlike));
  passed = passed && unlike != 0;

  struct Fault {
    const char* name;
    const char* bar;
    bool in_numbers;  // in rt_fog_numbers.cs_5_0.hlsl or what it takes from rt_battle_fog.hlsli
    const char* from;
    const char* to;
  };
  constexpr std::array<Fault, 17> FAULTS = {{
      {"solid fog that stays a wall at a low strength", "B1", false, "max(1.f - opacity, FOG_SOLID_LEFT)", "max(1.f - opacity, 1e-30f)"},
      {"Fog Strength on the opacity", "B1", false, "FogOfStrength(saturate(clear * clear * (3.f - 2.f * clear) * amount), c.z)", "saturate(clear * clear * (3.f - 2.f * clear) * amount * c.z)"},
      {"the height fog left out", "B1", false, "b.x * (low * low * (3.f - 2.f * low)) + ", ""},
      {"the clear distance along the ray", "B1", false, "min(across * c.x", "min(way * c.x"},
      {"the sky read below the horizon", "B1", false, "max(leg.y, 0.f)", "leg.y"},
      {"no light of its own (dims only)", "B1", false, "lerp(a.rgb, sky_light, saturate(2.f * whole.y * c.y)) * (1.f - left), left", "0.f, 0.f, 0.f, left"},
      {"the sun's other axis", "B1", true, "abs(lighting[0].z)", "abs(lighting[0].y)"},
      {"the fog's own colour under the sun", "B1 texels", true, "float4(g_volume_fog_colour, 0.f)", "float4(g_volume_fog_colour * lighting[1].rgb, 0.f)"},
      {"the exposure left out", "B1", true, "* sun_height * exposure", "* sun_height"},
      {"the ray's curve anew at the water", "B2 opacity", false, "length(before) + leg_length, length(before.xz) + length(leg.xz)", "leg_length, length(leg.xz)"},
      {"no limit at 1", "B2 opacity", false, "if (left >= 1.f) return float4(0.f, 0.f, 0.f, 1.f);", ""},
      {"the sky from the camera", "B2 added", false, "float4(leg.x, max(leg.y, 0.f), leg.z, 0.f)", "float4(hit.x - camera.x, max(hit.y - camera.y, 0.f), hit.z - camera.z, 0.f)"},
      // The test arm itself, so it is known to build and to act.
      {"NVIDIA's 10 m as a bare number", "B2 near added", false, "BATTLE_FOG_MARK = 2.f;", "BATTLE_FOG_MARK = 2.f;\n#define BATTLE_FOG_NEAREST_HIT 10.f"},
      {"a missing cube taken as black", "B3 no cube", false, "if (side == 0u) return float4(0.f, 0.f, 0.f, 1.f);", ""},
      {"a number in texel 13's w", "B1 texels", true, "float4(g_volume_fog_colour, 0.f)", "float4(g_volume_fog_colour, 10.f)"},
      {"infinity at distance strength 1", "B1 finite", true, "max(1000.f * (1.f - saturate(distance_strength)), 1e-6f)", "(1000.f * (1.f - saturate(distance_strength)))"},
      {"the mark in texel 9", "B3 older helper", true, "  const float sun_height", "  sun[uint2(9u, 0)] = float4(0.f, 0.f, 0.f, BATTLE_FOG_MARK);\n  const float sun_height"},
  }};
  const auto caught = [&](const char* name, const char* bar, const Bars& bars) {
    const Bar& judged = bars.at(bar);
    std::printf("%s planted: %s: %s has %u of %u over, worst %.1f\n", (judged.failed != 0) ? "PASS" : "FAIL", name, bar, judged.failed, judged.judged, judged.worst);
    passed = passed && judged.failed != 0;
  };
  const std::string numbers_whole = Replaced(numbers_text, "#include \"./rt_battle_fog.hlsli\"", fog_text);
  const std::string fault_folder = output + "\\planted";
  std::filesystem::create_directories(fault_folder);
  for (const Fault& fault : FAULTS) {
    Bars bars;
    if (fault.in_numbers) {
      judge_all(&through_fog, game.FogNumbers(Replaced(numbers_whole, fault.from, fault.to), sets), Helper::Cube::FOG, &bars);
    } else {
      std::ofstream(fault_folder + "\\rt_battle_fog.hlsli", std::ios::binary) << Replaced(fog_text, fault.from, fault.to);
      gpu::Pass faulty = helper.Compile("through_fog", fault_folder);
      judge_all(&faulty, numbers, Helper::Cube::FOG, &bars);
    }
    caught(fault.name, fault.bar, bars);
  }
  // The fog shaders' own: a formula, then the wiring.
  constexpr const char* DENSITY = "FogOfStrength(saturate(r0.y * r0.x), SI.fog_strength)";
  constexpr const char* PRODUCT = "saturate(r0.y * r0.x * SI.fog_strength)";
  const auto planted = [&](const FogFile& file, const char* from, const char* to) { return game.FogOfText(Replaced(ReadText(file.path), from, to), file.path, file.multisampled); };
  const auto shade_fault = [&](const char* name, const char* from, const char* to) {
    Bars bars;
    judge_shade(planted(attilas[0], from, to), 0.2, 0.65, "L11", &bars);
    caught(name, "L11", bars);
  };
  shade_fault("the shade's old 0.35", "lerp(FOG_KEEPS_SUN, 1.f, sun_visible)", "lerp(0.35f, 1.f, sun_visible)");
  shade_fault("the whole sky in the shade", "r2.xyz *= lerp(FOG_KEEPS_SKY, 1.f, sun_visible);", "");
  shade_fault("the share dimmed once before (RT_FOG_SHADE)", "#define RT_FOG_SHADE 0.f", "");
  shade_fault("the smoothed sky put over the dimmed one", "r2.xyz *= lerp(FOG_KEEPS_SKY, 1.f, sun_visible);", "if (SI.sky_smooth == 0.f) r2.xyz *= lerp(FOG_KEEPS_SKY, 1.f, sun_visible);");
  shade_fault("the torches dimmed by the sun's shadow", "RtFogLights(v0.xy) * (1.5 * r0.w)", "RtFogLights(v0.xy) * (1.5 * r0.w * sun_visible)");
  for (const FogFile& file : attilas) {
    Bars bars;
    judge_strength(planted(file, DENSITY, PRODUCT), true, "L12", &bars);
    caught(file.multisampled ? "battlefog01's old product" : "battlefog00's old product", "L12", bars);
  }
  // Thrones' fog is Attila's text with the guard: held at 1 before Fog Strength and after it.
  for (const FogFile& file : attilas) {
    Bars bars;
    const std::string held = Replaced(ReadText(file.path), PRODUCT, "saturate(saturate(r0.y * r0.x) * SI.fog_strength)");
    judge_strength(game.FogOfText("#define FOG_BEFORE_MARCH\n" + held, file.path, file.multisampled), false, "F6 strength", &bars);
    caught(file.multisampled ? "battlefog01's amount held at 1 before Fog Strength" : "battlefog00's amount held at 1 before Fog Strength", "F6 strength", bars);
  }
  for (const FogFile& file : thrones) {
    Bars bars;
    const Game::FogShader unguarded = planted(file, "#define FOG_BEFORE_MARCH", "");
    judge_strength(unguarded, false, "F6 strength", &bars);
    caught(file.multisampled ? "Thrones' battlefog01 without its guard" : "Thrones' battlefog00 without its guard", "F6 strength", bars);
    if (file.multisampled) continue;
    judge_shade(unguarded, 0.35, 1.0, "F6 shade", &bars);
    caught("Thrones' battlefog00 without its guard", "F6 shade", bars);
  }
  Bars other_cube;
  judge_all(&through_fog, numbers, Helper::Cube::REFLECTION, &other_cube);
  caught("the reflection pass's cube instead of the fog's", "B1", other_cube);
  std::printf("%s\npeak memory %.2f GB\n", passed ? "BATTLE FOG: passed" : "BATTLE FOG: failed", tw_test::PrivateGb(true));
  return passed ? 0 : 1;
}
