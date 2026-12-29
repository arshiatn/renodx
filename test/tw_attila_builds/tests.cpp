// The game's other builds of Attila's replaced shaders. The lit particles' pixel shaders (particle_vfx_main
// ps_main_high_quality and ps_main, every shadow method and shader model: Attila's vfx00 / vfx01 and the builds
// src/games/twattila/shaders/vfx00<method> / vfx01 replace, made by
// tools/tw/attila_gaps/atg_vfx_make.py) on the GPU at 3840 x 2160 against the game's dumped bytes (Attila's; Thrones of Britannia's
// are the same). As tools/tw/thrones/par_th_vfx_test, per build:
// A. t49, b8, b9 unbound, every control at 1, fog off: the replacement equals the game's, bit for bit (discards the same).
// F. the same with random fog (the fog's sun_direction.y fix): bit for bit.
// E. VFX Brightness 1, 2, 3: every rgb affine in it, alpha and discards unchanged; CONTROL: some pixels move.
// High quality builds (the sun received through the game's shadow map, or none):
// B. t49 = 1 (the rays' sun fully occluded) equals the game's with every shadow test failing (the shadow map at -1e30, with
//    the LESS_EQUAL comparison sampler or where the shader compares itself; no shadow map: ps_receive_shadows_high_quality_params.x
//    0). A comparison-sampled map is R32_FLOAT (SampleCmp / GatherCmp are defined on it, not on RGBA32F). Not a NEVER sampler:
//    on the RTX 5090 it gave the LESS_EQUAL picture over the RGBA32F map (R-627).
//    CONTROL the game's with t49 = 1 differs.
// C. in a half-size layer (viewport W/2 x H/2, b8 layer_scale 2) with t49 = 1 on the right half of a full-size map: its
//    pixels from W/4 on equal B's failing game draw at that viewport, the rest the game's; CONTROL b8 unbound differs.
// N. (a replacement that reads the smoke's store of light, t43 to t45 and b10) a store of one share everywhere, 0, a half and 1, beside the
//    torches or alone in two channels: the picture is t49's of 1 less that share, bit for bit, with t49 at 1 (ignored); without the store's
//    word for the sun: t49's. The store stands in the game's shadow map's place: t49's picture is the one under an empty map. CONTROL: the shares'
//    pictures differ from each other, and the game's map from an empty one.
// M. the same store over emitters without the game's shadow map (behaviour bit 0x100000 off; most kinds of its smoke): a share of 1 is the picture
//    without a store, bit for bit, a half lies in the middle of 0 and 1, and 0 differs from 1 in both kinds of light sum (an older build: full
//    sun in any shade). ps_main builds too.
// ps_main builds: D. t49 = 1 ignored (no shadow).
// L. one torch over every puff (b9), both kinds of emitter (ps_lighting_legacy_params.x 0, the modern one, and 1): the
//    replacement equals the GAME's shader with the torch's light, times the level worked out here, on every side of its
//    ambient cube. The level: Stronger Torch Light on Smoke on 0.8862 (sqrt(pi) / 2: RTX Remix's 0.28209 of the irradiance,
//    the game's colours that over pi), off 1 / (4 pi) for the modern kind and 1 for the old. CONTROLS: each arm against the
//    other's level misses. A game without the row (Thrones): off's level in both arms. RENODX_TW_TEST_TORCH=1: L alone.
// X. CONTROL: another build's game shader (another shadow method or path, the same bindings) against the replacement differs.
// W. the fog before a puff in the light of its own places, against the game's own shader and against battlefog00 (CheckFogBefore; Attila
//    alone). RENODX_TW_TEST_FOG=1: W alone.
// V. VFX Brightness by the effect's picture: V1 the lists the add-on's pass makes of 14 arrays, V2 to V5 the slider each picture takes, bit
//    for bit (CheckLists, CheckSliders). RENODX_TW_TEST_SLIDERS=1: V alone. All other parts have b7 (its lists) unbound.
//    NVIDIA room: looked (RTXPT-Assets, RTXDI-Assets, NRD-Sample's, Khronos' glTF-Sample-Assets), none fits: this sorts pictures, it
//    lights nothing.
// A / F: a smoke bar (no NaN, no discard missed), their bits information (see ByteGate). D stays bit for bit.
// The battle fog (battlefog00 A6A0F887 and its MSAA build battlefog01 A538288B, per sample on a 4x multisampled depth), random
// fog, t43 / t44 / b9 / b12 unbound:
// A. Fog Strength 1, Fog & Sky Smoothing off: the game's within 1e-4 x the value (fxc orders some adds otherwise: a few
//    ulp, as battlefog00 since it was made).
// G. Fog Strength 0.5: rgb bit for bit, alpha never above A's; CONTROL: some alpha moves.
// H. Fog & Sky Smoothing Medium: CONTROL: some rgb moves.
// The rays' captures of draws no trace has shown (Rarer Objects in the Rays), through stream output with the game's input layout
// (CheckCaptures): the tessellated rigid 9AEE504E as triangles (T1-T4), the ropes 8D0D26B9 (R) and 3926A823 (Q).
// tests.exe <the game's dumped csos> <the add-on's built csos (build32\<game>.include\embed)> <VFX Brightness's float in b13>
//           <Fog Strength's float in b13 (-1: no fog builds)> <Stronger Torch Light on Smoke's (-1: not this game's)> [builds: every build's replacement must be there; all: and the captures]
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../tw_device.hpp"

static const UINT W = 3840, H = 2160;
static const float SENTINEL = -7.f;  // the target's clear: a discarded pixel keeps it
static ID3D11Device* device = nullptr;
static ID3D11DeviceContext* context = nullptr;
static int smoke_only_builds = 0;  // GPU: builds that pass with A / F on the smoke bar alone
static std::mt19937 rng(1);
static ID3D11Buffer* injection = nullptr;  // b13: the add-on's settings, VFX Brightness 1
static ID3D11Buffer* brighter_2 = nullptr;  // VFX Brightness 2
static ID3D11Buffer* brighter_3 = nullptr;  // VFX Brightness 3
static ID3D11Buffer* fog_half = nullptr;    // Fog Strength 0.5
static ID3D11Buffer* sky_smooth = nullptr;  // Fog & Sky Smoothing Medium, Strength 1
static constexpr std::array<float, 3> FOG_STRENGTHS = {1.f, 0.5f, 2.f};
static std::array<ID3D11Buffer*, 3> black_puffs = {};  // VFX Brightness 0 at each of them
static ID3D11Buffer* torch_level = nullptr;  // Stronger Torch Light on Smoke (null: a game without it)
static float Range(float lo, float hi) { return lo + (hi - lo) * std::uniform_real_distribution<float>(0.f, 1.f)(rng); }

static std::vector<uint8_t> Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A W x H RGBA32F texture with 4 samples a pixel, each a hash of its pixel, sample and `seed` in 0..1 (drawn: a multisampled
// texture takes no initial data).
static ID3D11ShaderResourceView* MakeMultisampled(uint32_t seed) {
  const std::string source = "float4 vs(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
                             "float4 ps(float4 p : SV_Position, uint s : SV_SampleIndex) : SV_Target {\n"
                             "  uint4 h = uint4(uint2(p.xy), s, " + std::to_string(seed) + "u) * uint4(73856093u, 19349663u, 83492791u, 2654435761u);\n"
                             "  uint x = h.x ^ h.y ^ h.z ^ h.w; x ^= x >> 13; x *= 0x5BD1E995u; x ^= x >> 15;\n"
                             "  return float4(x & 0xFFu, (x >> 8) & 0xFFu, (x >> 16) & 0xFFu, x >> 24) / 255.0; }\n";
  ID3DBlob* vs_blob = nullptr;
  ID3DBlob* ps_blob = nullptr;
  D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs_blob, nullptr);
  D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps_blob, nullptr);
  ID3D11VertexShader* vs = nullptr;
  ID3D11PixelShader* ps = nullptr;
  device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs);
  device->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps);
  const D3D11_TEXTURE2D_DESC desc = {W, H, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {4, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  ID3D11Texture2D* texture = nullptr;
  device->CreateTexture2D(&desc, nullptr, &texture);
  ID3D11RenderTargetView* rtv = nullptr;
  device->CreateRenderTargetView(texture, nullptr, &rtv);
  context->OMSetRenderTargets(1, &rtv, nullptr);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, float(W), float(H), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vs, nullptr, 0);
  context->PSSetShader(ps, nullptr, 0);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  ID3D11ShaderResourceView* view = nullptr;
  device->CreateShaderResourceView(texture, nullptr, &view);
  rtv->Release();
  texture->Release();
  vs->Release();
  ps->Release();
  vs_blob->Release();
  ps_blob->Release();
  return view;
}

// A W x H (cube: 16 x 16) RGBA32F texture (R32_FLOAT when `single_channel`): random texels, all `uniform` when not NaN, or 1 from
// column `from_column` on; random texels x `scale`. `even` (a cube): the texel's own direction, -1 to 1 as 0 to 1.
static ID3D11ShaderResourceView* MakeTexture(D3D_SRV_DIMENSION dimension, uint32_t seed, float uniform = NAN, int from_column = -1,
                                             bool single_channel = false, float scale = 1.f, bool even = false) {
  if (dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) return MakeMultisampled(seed);
  std::mt19937 own(seed);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  const bool cube = dimension == D3D_SRV_DIMENSION_TEXTURECUBE;
  const UINT width = cube ? 16 : W;
  const UINT height = cube ? 16 : H;
  const UINT slices = cube ? 6 : 1;
  const UINT channels = single_channel ? 1 : 4;
  std::vector<float> data(size_t(width) * height * channels * slices);
  for (size_t i = 0; i < data.size(); ++i) {
    const float value = unit(own);
    if (from_column >= 0) {
      data[i] = int((i / channels) % width) >= from_column ? 1.f : 0.f;
    } else {
      data[i] = std::isnan(uniform) ? (value * scale) : uniform;
    }
  }
  for (size_t texel = 0; even && texel < data.size() / 4; ++texel) {
    const float s = ((float(texel % 16) + 0.5f) / 8.f) - 1.f, t = ((float((texel / 16) % 16) + 0.5f) / 8.f) - 1.f;
    const std::array<std::array<float, 3>, 6> ways = {{{1.f, -t, -s}, {-1.f, -t, s}, {s, 1.f, t}, {s, -1.f, -t}, {s, -t, 1.f}, {-s, -t, -1.f}}};
    for (int axis = 0; axis < 3; ++axis) data[(texel * 4) + axis] = 0.5f + (0.5f * ways[texel / 256][axis] / std::sqrt(1.f + (s * s) + (t * t)));
  }
  std::vector<D3D11_SUBRESOURCE_DATA> init(slices);
  for (UINT slice = 0; slice < slices; ++slice) init[slice] = {data.data() + size_t(slice) * width * height * channels, width * channels * 4, 0};
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, slices, single_channel ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                                     cube ? UINT(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0u};
  ID3D11Texture2D* texture = nullptr;
  device->CreateTexture2D(&desc, init.data(), &texture);
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
  view_desc.Format = desc.Format;
  view_desc.ViewDimension = dimension;
  if (cube) {
    view_desc.TextureCube = {0, 1};
  } else if (dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
    view_desc.Texture2DArray = {0, 1, 0, 1};
  } else {
    view_desc.Texture2D = {0, 1};
  }
  ID3D11ShaderResourceView* view = nullptr;
  device->CreateShaderResourceView(texture, &view_desc, &view);
  texture->Release();
  return view;
}

static ID3D11Buffer* MakeConstants(const std::vector<float>& values) {
  const D3D11_BUFFER_DESC desc = {UINT(values.size() * 4), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {values.data(), 0, 0};
  ID3D11Buffer* buffer = nullptr;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

// Two slices of one texel each, `texel` in both (part N's store).
static ID3D11ShaderResourceView* MakeStore(const std::array<float, 4>& texel) {
  const std::array<D3D11_SUBRESOURCE_DATA, 2> init = {{{texel.data(), 16, 0}, {texel.data(), 16, 0}}};
  const D3D11_TEXTURE2D_DESC desc = {1, 1, 1, 2, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  ID3D11Texture2D* texture = nullptr;
  device->CreateTexture2D(&desc, init.data(), &texture);
  ID3D11ShaderResourceView* view = nullptr;
  device->CreateShaderResourceView(texture, nullptr, &view);
  texture->Release();
  return view;
}

struct Tally {
  uint64_t values = 0, bits = 0, misses = 0, nans = 0, discards = 0;
  double largest = 0.0;
  void Add(float got, float want) {
    ++values;
    if (std::isnan(got) || std::isnan(want)) {
      if (std::isnan(got) != std::isnan(want)) ++nans;
      return;
    }
    if ((got == SENTINEL) != (want == SENTINEL)) ++discards;
    if (std::memcmp(&got, &want, 4) != 0) ++bits;
    const double difference = std::fabs(double(got) - want);
    largest = std::max(largest, difference / std::max(1.0, std::fabs(double(want))));
    if (difference > 1e-4 * std::max(1.0, std::fabs(double(want)))) ++misses;
  }
  bool Exact() const { return bits == 0 && nans == 0 && discards == 0; }
  // Against the game's: no NaN against a number, no discard missed; the bits are information on the graphics card (the 5090
  // runs 'high quality, software' 260 values apart).
  bool ByteGate() const { return nans == 0 && discards == 0; }
  bool Same() const { return misses == 0 && nans == 0 && discards == 0; }
  void Print(const char* what) const {
    std::printf("  %s: values %llu, bits differ %llu, misses %llu, discards differ %llu, nan %llu, largest %.2e (relative)\n", what,
                (unsigned long long)values, (unsigned long long)bits, (unsigned long long)misses, (unsigned long long)discards,
                (unsigned long long)nans, largest);
  }
};

enum class Kind { COMPARISON_SAMPLER, SHADOW_TEXTURE, NO_SHADOW_MAP, PS_MAIN };

// Past tw_test::MaxPrivateGb() the run stops (a setup failure).
static void MemoryLine(const char* name) {
  std::printf("  memory after %s: private bytes %.2f GB, peak %.2f GB\n", name, tw_test::PrivateGb(false),
              tw_test::PrivateGb(true));
  if (const double cap_gb = tw_test::MaxPrivateGb(); tw_test::PrivateGb(true) > cap_gb) {
    std::printf("FAIL setup: private bytes past RENODX_TW_TEST_MAX_PRIVATE_GB (%.1f GB)\n", cap_gb);
    std::exit(1);
  }
}

// Whether a built shader's code declares slot `slot` by `opcode`: the build strips the names a reflection finds (CMakeLists.txt /Qstrip_reflect)
// [Microsoft: d3d10TokenizedProgramFormat.hpp: an instruction's kind in bits 0 to 10, its length in words in 24 to 30, a data block's (0x35) in its next word].
static constexpr uint32_t DECLARES_TEXTURE = 0x58;
static constexpr uint32_t DECLARES_CONSTANTS = 0x59;
static bool Declares(const std::vector<uint8_t>& code, uint32_t opcode, uint32_t slot) {
  const auto word = [&](size_t at) {
    uint32_t value = 0;
    if (at + sizeof(value) <= code.size()) std::memcpy(&value, code.data() + at, sizeof(value));
    return value;
  };
  for (uint32_t chunk = 0; chunk < word(28); ++chunk) {
    const size_t start = word(32 + (size_t{chunk} * 4));
    if (word(start) != 0x58454853u && word(start) != 0x52444853u) continue;  // SHEX, SHDR
    const size_t end = std::min(start + 8 + word(start + 4), code.size());
    for (size_t at = start + 16; at < end;) {
      const uint32_t token = word(at);
      const uint32_t length = ((token & 0x7FFu) == 0x35u) ? word(at + 4) : ((token >> 24u) & 0x7Fu);
      if ((token & 0x7FFu) == opcode && word(at + 8) == slot) return true;
      if (length == 0) break;
      at += size_t{length} * 4;
    }
  }
  return false;
}

// The game's shader's inputs (a full-screen triangle: each input an affine function of the viewport's uv), target, samplers,
// constants (b0-b7 random but shadowmap_PS in reach, every emitter receiving the sun, fog_VS_PS zero unless `fog`) and
// textures (the shadow map at -1e30 when `failing_map`).
struct Fixture {
  ID3D11ShaderReflection* reflection = nullptr;
  D3D11_SHADER_DESC desc = {};
  ID3D11VertexShader* vs = nullptr;
  ID3D11Texture2D* target = nullptr;
  ID3D11Texture2D* staging = nullptr;
  ID3D11RenderTargetView* rtv = nullptr;
  std::array<ID3D11SamplerState*, 16> samplers = {};
  bool comparison_sampled = false;  // the shadow map is read through a comparison sampler (R32_FLOAT then)
  ID3D11Buffer* sheets = nullptr;   // b7, no slot of the game's: the lists of effect_sheets (part V; null: every picture the base slider)

  Fixture() = default;
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;
  // Its 4K target and staging texture go with it (made per build, they were kept to the end).
  ~Fixture() {
    for (IUnknown* object : {static_cast<IUnknown*>(reflection), static_cast<IUnknown*>(vs), static_cast<IUnknown*>(target),
                             static_cast<IUnknown*>(staging), static_cast<IUnknown*>(rtv)}) {
      if (object != nullptr) object->Release();
    }
    for (ID3D11SamplerState* sampler : std::set<ID3D11SamplerState*>(samplers.begin(), samplers.end())) {
      if (sampler != nullptr) sampler->Release();
    }
    context->Flush();
  }

  bool Make(const std::vector<uint8_t>& game_code) {
    if (FAILED(D3DReflect(game_code.data(), game_code.size(), IID_PPV_ARGS(&reflection)))) return false;
    reflection->GetDesc(&desc);
    std::string inputs, outputs;
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(i, &parameter);
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      const int width = std::popcount(unsigned(parameter.Mask));
      const std::string input = "e" + std::to_string(i);
      const std::string swizzle = std::string(".xyzw").substr(0, width + 1);
      const std::string semantic = std::string(parameter.SemanticName) + std::to_string(parameter.SemanticIndex);
      if (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32 || parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32) {
        // An index (the particles' emitter): small, the same over the draw.
        const std::string type = (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? "uint" : "int") + std::to_string(width);
        inputs += "  nointerpolation " + type + " " + input + " : " + semantic + ";\n";
        outputs += "  o." + input + " = (" + type + ")(values[" + std::to_string(parameter.Register) + "] * 8.0)" + swizzle + ";\n";
        continue;
      }
      inputs += "  float" + std::to_string(width) + " " + input + " : " + semantic + ";\n";
      outputs += "  o." + input + " = (values[" + std::to_string(parameter.Register) + "] + values[" + std::to_string(parameter.Register + 8)
                 + "] * uv.xyxy)" + swizzle + ";\n";
    }
    const std::string vs_text = "cbuffer c : register(b0) { float4 values[32]; };\nstruct O {\n  float4 p : SV_Position;\n" + inputs
                                + "};\nO main(uint id : SV_VertexID) { O o; float2 uv = float2((id << 1) & 2, id & 2); o.p = float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);\n"
                                + outputs + "  return o; }\n";
    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* errors = nullptr;
    if (FAILED(D3DCompile(vs_text.data(), vs_text.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vs_blob, &errors))) {
      std::printf("vs: %s\n", errors != nullptr ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      return false;
    }
    device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs);
    D3D11_TEXTURE2D_DESC target_desc = {W, H, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    device->CreateTexture2D(&target_desc, nullptr, &target);
    device->CreateRenderTargetView(target, nullptr, &rtv);
    target_desc.Usage = D3D11_USAGE_STAGING;
    target_desc.BindFlags = 0;
    target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&target_desc, nullptr, &staging);
    D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP,
                                       0.f, 1, D3D11_COMPARISON_NEVER, {0, 0, 0, 0}, 0.f, D3D11_FLOAT32_MAX};
    ID3D11SamplerState* plain = nullptr;
    device->CreateSamplerState(&sampler_desc, &plain);
    sampler_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11SamplerState* comparison = nullptr;
    device->CreateSamplerState(&sampler_desc, &comparison);
    samplers.fill(plain);
    for (UINT i = 0; i < desc.BoundResources; ++i) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(i, &bind);
      if (bind.Type == D3D_SIT_SAMPLER && (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) {
        samplers[bind.BindPoint] = comparison;
        comparison_sampled = true;
      }
    }
    return true;
  }

  // Part L's emitters, all lit: `legacy` their ps_lighting_legacy_params.x, `ambient` added to every side of the ambient cube.
  struct Lit {
    float legacy = 0.f;
    std::array<float, 3> ambient = {};
  };

  void Inputs(int run, bool fog, float receive, bool failing_map, std::array<ID3D11Buffer*, 8>* buffers,
              std::array<ID3D11ShaderResourceView*, 24>* views, const Lit* lit = nullptr, bool mapped = true, bool empty_map = false) const {
    rng.seed(7000 + run);
    std::vector<float> constants(4096 * 4);
    D3D11_SHADER_INPUT_BIND_DESC shadowmap = {}, fog_bind = {}, emitters = {}, emitters_ps = {}, lighting = {};
    const bool has_lighting = SUCCEEDED(reflection->GetResourceBindingDescByName("lighting_VS_PS", &lighting));
    const bool has_shadowmap = SUCCEEDED(reflection->GetResourceBindingDescByName("shadowmap_PS", &shadowmap));
    const bool has_fog = SUCCEEDED(reflection->GetResourceBindingDescByName("fog_VS_PS", &fog_bind));
    const bool has_emitters = SUCCEEDED(reflection->GetResourceBindingDescByName("cb_vfx_emitter_constants_common", &emitters));
    const bool has_emitters_ps = SUCCEEDED(reflection->GetResourceBindingDescByName("cb_vfx_emitter_constants_ps", &emitters_ps));
    const auto offset = [&](const char* buffer, const char* name) -> int {
      D3D11_SHADER_VARIABLE_DESC variable = {};
      if (FAILED(reflection->GetConstantBufferByName(buffer)->GetVariableByName(name)->GetDesc(&variable))) return -1;
      return int(variable.StartOffset / 4);
    };
    const auto set = [&](const char* name, std::initializer_list<float> values, UINT stride) {
      const int start = offset("shadowmap_PS", name);
      if (start < 0) return;
      UINT at = UINT(start);
      for (const float value : values) {
        constants[at] = value;
        at += stride;
      }
    };
    for (UINT slot = 0; slot < buffers->size(); ++slot) {
      for (auto& value : constants) value = Range(0.02f, 1.f);
      if (has_fog && fog_bind.BindPoint == slot && !fog) std::fill(constants.begin(), constants.end(), 0.f);
      // Every emitter (`mapped`) receives the sun's shadow (behaviour_mask.x bits 0x40000 and 0x100000, the shaders' gate) at `receive`
      // (ps_receive_shadows_high_quality_params.x).
      if (has_emitters && emitters.BindPoint == slot) {
        const int start = offset("cb_vfx_emitter_constants_common", "behaviour_mask");
        for (int element = 0; start >= 0 && element < 512; ++element) {
          uint32_t bits = 0;
          std::memcpy(&bits, &constants[start + element * 4], 4);
          bits |= (lit != nullptr || !mapped) ? 0x00340000u : 0x00140000u;
          if (!mapped) {
            bits &= ~0x00100000u;
          }
          std::memcpy(&constants[start + element * 4], &bits, 4);
        }
      }
      if (has_emitters_ps && emitters_ps.BindPoint == slot) {
        const int start = offset("cb_vfx_emitter_constants_ps", "ps_receive_shadows_high_quality_params");
        for (int element = 0; start >= 0 && element < 512; ++element) constants[start + element * 4] = receive;
        const int legacy = offset("cb_vfx_emitter_constants_ps", "ps_lighting_legacy_params");
        for (int element = 0; lit != nullptr && legacy >= 0 && element < 512; ++element) constants[legacy + element * 4] = lit->legacy;
      }
      if (lit != nullptr && has_lighting && lighting.BindPoint == slot) {
        const int start = offset("lighting_VS_PS", "ambient_cube_lr");  // its six sides, a register each
        for (int side = 0; start >= 0 && side < 6; ++side) {
          for (int channel = 0; channel < 3; ++channel) constants[start + side * 4 + channel] += lit->ambient[channel];
        }
      }
      if (has_shadowmap && shadowmap.BindPoint == slot) {
        set("g_vHardShadowBufferSize", {float(W), float(H), 1.f / W, 1.f / H}, 1);
        set("g_iSplitCount", {4.f}, 1);
        set("g_split_distances", {0.f, 1e6f, 1e6f, 1e6f, 1e6f}, 4);
        set("g_split_uv_texture_bounds", {-1e6f, -1e6f, 1e6f, 1e6f, -1e6f, -1e6f, 1e6f, 1e6f, -1e6f, -1e6f, 1e6f, 1e6f, -1e6f, -1e6f, 1e6f, 1e6f}, 1);
      }
      (*buffers)[slot] = MakeConstants(constants);
    }
    for (UINT i = 0; i < desc.BoundResources; ++i) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(i, &bind);
      if (bind.Type != D3D_SIT_TEXTURE) continue;
      const bool shadow_map = std::string(bind.Name).find("ShadowBuffer") != std::string::npos;
      (*views)[bind.BindPoint] = MakeTexture(bind.Dimension, 9000 + run * 32 + bind.BindPoint, (shadow_map && failing_map) ? -1e30f : (shadow_map && empty_map) ? 1e30f : NAN, -1,
                                             shadow_map && comparison_sampled);
    }
  }

  std::vector<float> Draw(ID3D11PixelShader* shader, const std::array<ID3D11Buffer*, 8>& buffers, const std::array<ID3D11ShaderResourceView*, 24>& views,
                          ID3D11ShaderResourceView* occlusion, ID3D11Buffer* layer, UINT width = W, UINT height = H,
                          ID3D11Buffer* settings = nullptr, ID3D11Buffer* lights = nullptr) const {
    context->PSSetConstantBuffers(0, 8, buffers.data());
    context->PSSetConstantBuffers(7, 1, &sheets);
    context->PSSetConstantBuffers(8, 1, &layer);
    context->PSSetConstantBuffers(9, 1, &lights);
    ID3D11Buffer* injected = settings != nullptr ? settings : injection;
    context->PSSetConstantBuffers(13, 1, &injected);
    context->VSSetConstantBuffers(0, 1, buffers.data());
    context->PSSetSamplers(0, 16, samplers.data());
    context->PSSetShaderResources(0, 24, views.data());
    context->PSSetShaderResources(49, 1, &occlusion);
    const float clear[4] = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
    context->ClearRenderTargetView(rtv, clear);
    context->OMSetRenderTargets(1, &rtv, nullptr);
    const D3D11_VIEWPORT viewport = {0.f, 0.f, float(width), float(height), 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vs, nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    std::vector<float> out(size_t(W) * H * 4);
    context->CopyResource(staging, target);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
    for (UINT y = 0; y < H; ++y) std::memcpy(out.data() + size_t(y) * W * 4, static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch, W * 16);
    context->Unmap(staging, 0);
    return out;
  }
};

static ID3D11PixelShader* Shader(const std::vector<uint8_t>& code) {
  ID3D11PixelShader* shader = nullptr;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))) return nullptr;
  return shader;
}

static void Release(std::array<ID3D11Buffer*, 8>* buffers, std::array<ID3D11ShaderResourceView*, 24>* views) {
  for (auto& view : *views) {
    if (view != nullptr) view->Release();
    view = nullptr;
  }
  for (auto& buffer : *buffers) {
    if (buffer != nullptr) buffer->Release();
    buffer = nullptr;
  }
}

struct Build {
  const char* name;
  const char* game;     // the dumped cso
  const char* built;    // the add-on's cso
  Kind kind;
  const char* control;  // CONTROL X: another build's game cso with the same bindings ("" none)
};

static bool Check(const Build& build, const std::string& dump, const std::string& built) {
  const auto game_code = Load(dump + "/" + build.game);
  ID3D11PixelShader* game = Shader(game_code);
  ID3D11PixelShader* replacement = Shader(Load(built + "/" + build.built));
  ID3D11PixelShader* control = build.control[0] != 0 ? Shader(Load(dump + "/" + build.control)) : nullptr;
  Fixture fixture;
  if (game == nullptr || replacement == nullptr || (build.control[0] != 0 && control == nullptr) || !fixture.Make(game_code)) {
    std::printf("%s: shaders not loaded (%s, %s)\n  FAILED\n", build.name, build.game, build.built);
    return false;
  }
  const bool shadowed = build.kind != Kind::PS_MAIN;
  ID3D11ShaderResourceView* full = MakeTexture(D3D_SRV_DIMENSION_TEXTURE2D, 2, 1.f);
  ID3D11ShaderResourceView* right_half = MakeTexture(D3D_SRV_DIMENSION_TEXTURE2D, 3, NAN, int(W / 2));
  // particle_layer.h: two render pixels a texel, no small card left out (NO_SMALL_CARDS; tw_particle_history's rows 16 to 18 have those).
  ID3D11Buffer* layer = MakeConstants({0.f, 0.f, float(W / 2), float(H / 2), 2.f, 2.f, 2.f, 100.f});
  Tally a, f, b, b_control, c, c_control, d, x, n, n_off, n_map_control, n_control, m, m_middle, m_control;
  const bool stored = Declares(Load(built + "/" + build.built), DECLARES_CONSTANTS, 10);  // rt_fog_view
  uint64_t written = 0, shadow_moves = 0, layer_shadowed = 0, e_moved = 0, e_misses = 0, fog_moves = 0;
  int m_kinds = 0;  // of M's two kinds of light sum, those the sun's share darkens
  for (int run = 0; run < 12; ++run) {
    std::array<ID3D11Buffer*, 8> buffers = {}, fog_buffers = {}, failing_buffers = {};
    std::array<ID3D11ShaderResourceView*, 24> views = {}, fog_views = {}, failing_views = {};
    fixture.Inputs(run, false, 1.f, false, &buffers, &views);
    fixture.Inputs(run, true, 1.f, false, &fog_buffers, &fog_views);
    fixture.Inputs(run, false, build.kind == Kind::NO_SHADOW_MAP ? 0.f : 1.f,
                   build.kind == Kind::SHADOW_TEXTURE || build.kind == Kind::COMPARISON_SAMPLER, &failing_buffers, &failing_views);
    const auto game_out = fixture.Draw(game, buffers, views, nullptr, nullptr);
    const auto replacement_out = fixture.Draw(replacement, buffers, views, nullptr, nullptr);
    for (size_t i = 0; i < game_out.size(); ++i) {
      a.Add(replacement_out[i], game_out[i]);
      if (game_out[i] != SENTINEL) ++written;
    }
    const auto game_fog = fixture.Draw(game, fog_buffers, fog_views, nullptr, nullptr);
    const auto replacement_fog = fixture.Draw(replacement, fog_buffers, fog_views, nullptr, nullptr);
    for (size_t i = 0; i < game_fog.size(); ++i) {
      f.Add(replacement_fog[i], game_fog[i]);
      if (game_fog[i] != game_out[i]) ++fog_moves;
    }
    const auto out_2 = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, brighter_2);
    const auto out_3 = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, brighter_3);
    for (size_t i = 0; i + 3 < game_out.size(); i += 4) {
      if ((replacement_out[i] == SENTINEL) != (out_3[i] == SENTINEL)) {
        ++e_misses;
        continue;
      }
      if (replacement_out[i] == SENTINEL) continue;
      bool same = true, affine = true;
      for (size_t k = 0; k < 3; ++k) {
        const float scale = std::max({1.f, std::abs(out_3[i + k]), std::abs(replacement_out[i + k])});
        same = same && out_3[i + k] == replacement_out[i + k];
        affine = affine && std::abs(out_3[i + k] - 2.f * out_2[i + k] + replacement_out[i + k]) <= 1e-5f * scale;
      }
      if (!same) ++e_moved;
      if (!affine || out_3[i + 3] != replacement_out[i + 3] || std::isnan(out_3[i])) ++e_misses;
    }
    if (control != nullptr) {
      const auto control_out = fixture.Draw(control, buffers, views, nullptr, nullptr);
      for (size_t i = 0; i < game_out.size(); ++i) x.Add(replacement_out[i], control_out[i]);
    }
    // The replacement beside a store with `share` of the sun at every place; `state`: the first word of its constants.
    const auto beside_store = [&](float share, bool alone, uint32_t state, const std::array<ID3D11Buffer*, 8>& inputs, const std::array<ID3D11ShaderResourceView*, 24>& input_views,
                                  ID3D11ShaderResourceView* behind) {
      // The other numbers are not the sun's: read in its place they give another share.
      const std::array<ID3D11ShaderResourceView*, 3> store = {MakeStore(alone ? std::array<float, 4>{share * 0.75f, 0.75f, 0.f, 0.f} : std::array<float, 4>{0.2f, 0.7f, 0.1f, share * 0.75f}),
                                                              nullptr, alone ? nullptr : MakeStore({0.3f, 0.75f, 0.f, 0.f})};
      context->PSSetShaderResources(43, 3, store.data());
      // Every place at 100 m, the middle of the picture.
      const std::array<uint32_t, 4> words = {state | (alone ? 8u : 0u), 0, 0, 1};
      std::vector<float> view(24);
      std::memcpy(view.data(), words.data(), sizeof(words));
      view[4] = 0.1f;
      view[5] = 800.f;
      view[6] = 2.f;
      view[7] = 0.5f;
      view[19] = 100.f;
      ID3D11Buffer* camera = MakeConstants(view);
      context->PSSetConstantBuffers(10, 1, &camera);
      const auto got = fixture.Draw(replacement, inputs, input_views, behind, nullptr);
      ID3D11Buffer* const nothing = nullptr;
      context->PSSetConstantBuffers(10, 1, &nothing);
      camera->Release();
      const std::array<ID3D11ShaderResourceView*, 3> unbound = {};
      context->PSSetShaderResources(43, 3, unbound.data());
      for (ID3D11ShaderResourceView* each : store) {
        if (each != nullptr) each->Release();
      }
      return got;
    };
    if (stored && run < 2) {
      std::array<ID3D11Buffer*, 8> bare_buffers = {};
      std::array<ID3D11ShaderResourceView*, 24> bare_views = {};
      const Fixture::Lit kind = {.legacy = static_cast<float>(run)};  // the modern kind of light sum, then the old one (L)
      fixture.Inputs(run, false, 1.f, false, &bare_buffers, &bare_views, &kind, false);
      const uint64_t before = m_control.misses;
      const auto no_store = fixture.Draw(replacement, bare_buffers, bare_views, full, nullptr);
      for (const bool alone : {false, true}) {
        const auto dark = beside_store(0.f, alone, 4u, bare_buffers, bare_views, full);
        const auto middle = beside_store(0.5f, alone, 4u, bare_buffers, bare_views, full);
        const auto sunlit = beside_store(1.f, alone, 4u, bare_buffers, bare_views, full);
        for (size_t i = 0; i < no_store.size(); ++i) {
          m.Add(sunlit[i], no_store[i]);
          m_middle.Add(middle[i], (dark[i] == SENTINEL) ? SENTINEL : 0.5f * (dark[i] + sunlit[i]));
          m_control.Add(dark[i], sunlit[i]);
        }
      }
      if (m_control.misses > before) ++m_kinds;
      Release(&bare_buffers, &bare_views);
    }
    if (shadowed) {
      const auto failing_out = fixture.Draw(game, failing_buffers, failing_views, nullptr, nullptr);
      const auto occluded_out = fixture.Draw(replacement, buffers, views, full, nullptr);
      const auto game_occluded = fixture.Draw(game, buffers, views, full, nullptr);
      for (size_t i = 0; i < game_out.size(); ++i) {
        b.Add(occluded_out[i], failing_out[i]);
        b_control.Add(game_occluded[i], failing_out[i]);
        if (failing_out[i] != game_out[i]) ++shadow_moves;
      }
      const auto small_game = fixture.Draw(game, buffers, views, nullptr, nullptr, W / 2, H / 2);
      const auto small_failing = fixture.Draw(game, failing_buffers, failing_views, nullptr, nullptr, W / 2, H / 2);
      const auto small_layer = fixture.Draw(replacement, buffers, views, right_half, layer, W / 2, H / 2);
      const auto small_unscaled = fixture.Draw(replacement, buffers, views, right_half, nullptr, W / 2, H / 2);
      for (size_t i = 0; i < small_game.size(); ++i) {
        const UINT column = UINT((i / 4) % W);
        const float want = column >= W / 4 ? small_failing[i] : small_game[i];
        c.Add(small_layer[i], want);
        c_control.Add(small_unscaled[i], want);
        if (column >= W / 4 && column < W / 2 && small_failing[i] != small_game[i]) ++layer_shadowed;
      }
      std::array<ID3D11Buffer*, 8> empty_buffers = {};
      std::array<ID3D11ShaderResourceView*, 24> empty_views = {};
      if (stored && run < 2) fixture.Inputs(run, false, 1.f, false, &empty_buffers, &empty_views, nullptr, true, true);
      std::vector<float> last_share;
      for (const float share : {0.f, 0.5f, 1.f}) {
        if (!stored || run >= 2) break;
        ID3D11ShaderResourceView* behind = MakeTexture(D3D_SRV_DIMENSION_TEXTURE2D, 2, 1.f - share);
        const auto wanted = fixture.Draw(replacement, empty_buffers, empty_views, behind, nullptr);
        const auto with_map = fixture.Draw(replacement, buffers, views, behind, nullptr);
        for (const bool alone : {false, true}) {
          const auto with_sun = beside_store(share, alone, 4u, buffers, views, full);
          const auto without = beside_store(share, alone, 0u, buffers, views, behind);
          for (size_t i = 0; i < wanted.size(); ++i) {
            n.Add(with_sun[i], wanted[i]);
            n_off.Add(without[i], with_map[i]);
            n_map_control.Add(with_map[i], wanted[i]);
          }
        }
        for (size_t i = 0; i < last_share.size(); ++i) n_control.Add(wanted[i], last_share[i]);
        last_share = wanted;
        behind->Release();
      }
      Release(&empty_buffers, &empty_views);
    } else {
      const auto ignored_out = fixture.Draw(replacement, buffers, views, full, nullptr);
      for (size_t i = 0; i < game_out.size(); ++i) d.Add(ignored_out[i], replacement_out[i]);
    }
    Release(&buffers, &views);
    Release(&fog_buffers, &fog_views);
    Release(&failing_buffers, &failing_views);
    context->Flush();  // this run's released 4K textures go before the next run's
  }
  for (IUnknown* object : {static_cast<IUnknown*>(full), static_cast<IUnknown*>(right_half), static_cast<IUnknown*>(layer),
                           static_cast<IUnknown*>(game), static_cast<IUnknown*>(replacement), static_cast<IUnknown*>(control)}) {
    if (object != nullptr) object->Release();
  }
  MemoryLine(build.name);
  std::printf("%s: %s / %s (written %llu of %llu values)\n", build.name, build.game, build.built, (unsigned long long)written, (unsigned long long)a.values);
  a.Print("A unbound vs the game's");
  std::printf("  (fog moves %llu values)\n", (unsigned long long)fog_moves);
  f.Print("F fog on vs the game's");
  std::printf("  E VFX Brightness 1 / 2 / 3: pixels moved %llu (CONTROL > 0); not affine, alpha or discards changed %llu\n",
              (unsigned long long)e_moved, (unsigned long long)e_misses);
  bool ok = a.ByteGate() && f.ByteGate() && written > 0 && fog_moves > 0 && e_moved > 0 && e_misses == 0;
  const bool smoke_alone = !(a.Exact() && f.Exact());
  if (stored) {
    m.Print("M emitters without the game's map: a share of 1 vs no store");
    m_middle.Print("M a share of a half vs the middle of 0 and 1");
    m_control.Print("M CONTROL a share of 0 vs 1 (misses > 0: the smoke has the shade)");
    std::printf("  M kinds of light sum that a share of 0 darkens: %d of 2\n", m_kinds);
    ok = ok && m.Exact() && m.values > 0 && m_middle.Same() && m_kinds == 2;
  }
  if (shadowed) {
    std::printf("  shadow moves %llu values; in the layer's shadowed half %llu\n", (unsigned long long)shadow_moves, (unsigned long long)layer_shadowed);
    b.Print("B t49 = 1 vs every shadow test failing");
    b_control.Print("B CONTROL the game's with t49 = 1 (misses > 0)");
    c.Print("C half-size layer vs its expectation");
    c_control.Print("C CONTROL b8 unbound (misses > 0)");
    if (stored) {
      n.Print("N a store of light with one share of the sun vs t49 at 1 less it");
      n_off.Print("N the store without the sun vs t49");
      n_map_control.Print("N CONTROL the game's map vs an empty one (misses > 0; none without a map)");
      n_control.Print("N CONTROL one share vs the next (misses > 0)");
      ok = ok && n.Exact() && n_off.Exact() && n.values > 0 && n_control.misses > 0 && (build.kind == Kind::NO_SHADOW_MAP || n_map_control.misses > 0);
    }
    ok = ok && b.Same() && b_control.misses > 0 && c.Same() && c_control.misses > 0 && shadow_moves > 0 && layer_shadowed > 0;
  } else {
    d.Print("D t49 = 1 vs unbound (ignored)");
    ok = ok && d.Exact();
  }
  if (control != nullptr) {
    x.Print((std::string("X CONTROL the game's ") + build.control + " (misses > 0)").c_str());
    ok = ok && x.misses > 0;
  }
  smoke_only_builds += (ok && smoke_alone) ? 1 : 0;
  std::printf("  %s%s\n", ok ? "PASSED" : "FAILED", ok && smoke_alone ? " (GPU: A / F on the smoke bar alone)" : "");
  return ok;
}

// L (above).
static bool CheckTorch(const Build& build, const std::string& dump, const std::string& built) {
  const auto game_code = Load(dump + "/" + build.game);
  ID3D11PixelShader* game = Shader(game_code);
  ID3D11PixelShader* replacement = Shader(Load(built + "/" + build.built));
  Fixture fixture;
  if (game == nullptr || replacement == nullptr || !fixture.Make(game_code)) {
    std::printf("%s: shaders not loaded (%s, %s)\n  FAILED\n", build.name, build.game, build.built);
    return false;
  }
  // rt_local_lights' buffer: one torch whose reach is so long that it is as bright at every puff; the glow slider at 1.
  constexpr std::array<float, 3> TORCH = {400.f, 300.f, 200.f};
  std::vector<float> list(((128 * 2) + 1) * 4);
  list[3] = 1e9f;
  list[128 * 4] = std::bit_cast<float>(1u);
  list[(128 * 4) + 1] = 1.f;
  for (int channel = 0; channel < 3; ++channel) list[(129 * 4) + channel] = TORCH[channel];
  ID3D11Buffer* torch = MakeConstants(list);
  const double remix = std::sqrt(3.14159265358979) / 2.0;
  bool ok = true;
  for (const float legacy : {0.f, 1.f}) {
    const double today = (legacy != 0.f) ? 1.0 : 1.0 / (4.0 * 3.14159265358979);
    Tally on, off, crossed;
    uint64_t moved = 0;
    for (int run = 0; run < 2; ++run) {
      std::array<std::vector<float>, 2> wanted;  // the game's at the row's level, at today's
      std::vector<float> got_on, got_off, dark;
      for (int arm = 0; arm < 2; ++arm) {
        const double level = (arm == 0 && torch_level != nullptr) ? remix : today;
        // The shaders take the ambient cube times 360 (lighting_VS_PS g_hdr_on above 0, as here).
        Fixture::Lit lit = {.legacy = legacy};
        for (int channel = 0; channel < 3; ++channel) lit.ambient[channel] = float(TORCH[channel] * level / 360.0);
        std::array<ID3D11Buffer*, 8> buffers = {};
        std::array<ID3D11ShaderResourceView*, 24> views = {};
        fixture.Inputs(run, false, 1.f, false, &buffers, &views, &lit);
        wanted[arm] = fixture.Draw(game, buffers, views, nullptr, nullptr);
        Release(&buffers, &views);
      }
      const Fixture::Lit unlit = {.legacy = legacy};
      std::array<ID3D11Buffer*, 8> buffers = {};
      std::array<ID3D11ShaderResourceView*, 24> views = {};
      fixture.Inputs(run, false, 1.f, false, &buffers, &views, &unlit);
      dark = fixture.Draw(game, buffers, views, nullptr, nullptr);
      got_on = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, (torch_level != nullptr) ? torch_level : injection, torch);
      got_off = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, injection, torch);
      Release(&buffers, &views);
      context->Flush();
      for (size_t i = 0; i < got_on.size(); ++i) {
        on.Add(got_on[i], wanted[0][i]);
        off.Add(got_off[i], wanted[1][i]);
        crossed.Add(got_on[i], wanted[1][i]);
        if (wanted[0][i] != dark[i]) ++moved;
      }
    }
    std::printf("%s, %s emitters: the torch moves %llu values\n", build.name, (legacy != 0.f) ? "old" : "modern", (unsigned long long)moved);
    on.Print("L row on vs the game's with the torch in its ambient cube x 0.8862");
    off.Print("L row off, x today's level");
    crossed.Print("L CONTROL row on vs today's level (misses > 0; a game without the row: none)");
    ok = ok && moved > 0 && on.Same() && off.Same() && (crossed.misses > 0) == (torch_level != nullptr);
  }
  for (IUnknown* object : {static_cast<IUnknown*>(torch), static_cast<IUnknown*>(game), static_cast<IUnknown*>(replacement)}) object->Release();
  std::printf("  %s\n", ok ? "PASSED" : "FAILED");
  return ok;
}

// V. VFX Brightness by the effect's picture (effect_sheets.cs_5_0.hlsl, vfx_slider.hlsli): which slider each picture of an array takes.
enum class Sheet { NONE, SPARKS, HAZE };
struct Picture {
  UINT slice = 0;
  Sheet key = Sheet::NONE;
  int off = 0;            // its key's third texel (the sparks' 75.5: 0.5 more), of 255
  bool found = true;      // on that key's list: the bar is 16
};
struct Pictures {
  const char* name;
  UINT width;
  UINT slices;
  std::vector<Picture> placed;
  UINT first_level = 0;  // the view's (a lower texture setting)
};
static const std::array<Pictures, 14> PICTURES = {{
    {"a battle's 25", 64, 25, {{1, Sheet::SPARKS, 1}, {7, Sheet::HAZE}}},
    {"Attila's campaign map's 20, foam at 7", 64, 20, {{1, Sheet::SPARKS, 1}, {10, Sheet::HAZE}, {7, Sheet::SPARKS, 45, false}, {8, Sheet::HAZE, 34, false}}},
    {"Thrones' campaign map's 19, foam at 1, lightning at 7", 64, 19, {{6, Sheet::SPARKS, 1}, {8, Sheet::HAZE}, {1, Sheet::SPARKS, 45, false}, {7, Sheet::HAZE, 34, false}}},
    {"200", 64, 200, {{40, Sheet::SPARKS, 1}, {199, Sheet::SPARKS, 1}, {31, Sheet::HAZE}, {130, Sheet::HAZE}}},
    {"one picture twice", 64, 25, {{3, Sheet::SPARKS, 1}, {12, Sheet::SPARKS, 1}}},
    {"none of the two", 64, 25, {}},
    {"width 16", 16, 5, {{1, Sheet::SPARKS, 1}, {3, Sheet::HAZE}}},
    {"width 512", 512, 5, {{1, Sheet::SPARKS, 1}, {3, Sheet::HAZE}}},
    {"width 2048", 2048, 3, {{1, Sheet::SPARKS, 1}, {2, Sheet::HAZE}}},
    {"width 512, its view from level 2", 512, 5, {{1, Sheet::SPARKS, 1}, {3, Sheet::HAZE}}, 2},
    {"width 8: no such level", 8, 5, {}},
    {"17 off in one texel", 64, 25, {{4, Sheet::SPARKS, 17, false}, {5, Sheet::HAZE, 17, false}}},
    {"15 off", 64, 25, {{4, Sheet::SPARKS, 15}, {5, Sheet::HAZE, 15}}},
    {"2048 slices", 16, 2048, {{0, Sheet::SPARKS, 1}, {2047, Sheet::SPARKS, 1}, {2016, Sheet::HAZE}}},
}};

// The array: noise in every level, the placed keys' five alphas in the level 16 texels wide.
static ID3D11ShaderResourceView* MakePictures(const Pictures& pictures) {
  using Key = std::array<std::array<int, 3>, 5>;  // x, y, alpha (its third: the texel that is off)
  static constexpr Key SPARKS = {{{8, 8, 65}, {12, 6, 0}, {9, 8, 76}, {8, 9, 65}, {4, 5, 0}}};
  static constexpr Key HAZE = {{{3, 3, 52}, {7, 3, 0}, {4, 3, 52}, {6, 9, 0}, {12, 4, 58}}};
  const UINT levels = std::bit_width(pictures.width);
  std::mt19937 noise(pictures.width + pictures.slices);
  std::vector<std::vector<uint32_t>> texels(size_t{pictures.slices} * levels);
  std::vector<D3D11_SUBRESOURCE_DATA> init(texels.size());
  for (size_t index = 0; index < texels.size(); ++index) {
    const UINT width = pictures.width >> (index % levels);
    texels[index].resize(size_t{width} * width);
    for (uint32_t& texel : texels[index]) texel = noise();
    init[index] = {texels[index].data(), width * 4, 0};
  }
  for (const Picture& picture : pictures.placed) {
    auto& level = texels[(size_t{picture.slice} * levels) + levels - 5];
    const Key& key = (picture.key == Sheet::SPARKS) ? SPARKS : HAZE;
    for (size_t index = 0; index < key.size(); ++index) {
      const auto& [x, y, alpha] = key[index];
      uint32_t& texel = level[(size_t(y) * 16) + x];
      texel = (texel & 0x00FFFFFFu) | (uint32_t(alpha + ((index == 2) ? picture.off : 0)) << 24u);
    }
  }
  const D3D11_TEXTURE2D_DESC desc = {pictures.width, pictures.width, levels, pictures.slices, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY};
  view_desc.Texture2DArray = {pictures.first_level, levels - pictures.first_level, 0, pictures.slices};
  ID3D11Texture2D* texture = nullptr;
  ID3D11ShaderResourceView* view = nullptr;
  if (SUCCEEDED(device->CreateTexture2D(&desc, init.data(), &texture))) {
    device->CreateShaderResourceView(texture, &view_desc, &view);
    texture->Release();
  }
  return view;
}

static std::vector<uint32_t> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ID3D11Buffer* staging = nullptr;
  device->CreateBuffer(&desc, nullptr, &staging);
  context->CopyResource(staging, buffer);
  std::vector<uint32_t> words(desc.ByteWidth / 4);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
  std::memcpy(words.data(), mapped.pData, desc.ByteWidth);
  context->Unmap(staging, 0);
  staging->Release();
  return words;
}

// The add-on's lists of `pictures`, as its constants at b7 (null: no shader).
static ID3D11Buffer* SortPictures(const Pictures& pictures, const std::string& built) {
  const auto code = Load(built + "/effect_sheets.cso");
  ID3D11ComputeShader* sort = nullptr;
  if (code.empty() || FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, &sort))) return nullptr;
  const D3D11_BUFFER_DESC found_desc = {512, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
  D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  uav_desc.Buffer = {0, 128, D3D11_BUFFER_UAV_FLAG_RAW};
  ID3D11Buffer* found = nullptr;
  ID3D11UnorderedAccessView* uav = nullptr;
  device->CreateBuffer(&found_desc, nullptr, &found);
  device->CreateUnorderedAccessView(found, &uav_desc, &uav);
  ID3D11ShaderResourceView* const view = MakePictures(pictures);
  context->CSSetShader(sort, nullptr, 0);
  context->CSSetShaderResources(0, 1, &view);
  context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
  context->Dispatch(1, 1, 1);
  ID3D11ShaderResourceView* const no_view = nullptr;
  ID3D11UnorderedAccessView* const no_uav = nullptr;
  context->CSSetShaderResources(0, 1, &no_view);
  context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
  ID3D11Buffer* lists = MakeConstants(std::vector<float>(128, 0.f));
  context->CopyResource(lists, found);
  for (IUnknown* object : {static_cast<IUnknown*>(sort), static_cast<IUnknown*>(found), static_cast<IUnknown*>(uav), static_cast<IUnknown*>(view)}) {
    if (object != nullptr) object->Release();
  }
  return lists;
}

// V1. the 512 bytes are the lists the arrays were made with.
static bool CheckLists(const std::string& built) {
  size_t right = 0;
  for (const Pictures& pictures : PICTURES) {
    std::vector<uint32_t> wanted(128, 0u);
    for (const Picture& picture : pictures.placed) {
      if (picture.found) wanted[((picture.key == Sheet::HAZE) ? 64 : 0) + (picture.slice / 32)] |= 1u << (picture.slice % 32);
    }
    ID3D11Buffer* const lists = SortPictures(pictures, built);
    const bool same = lists != nullptr && ReadBuffer(lists) == wanted;
    if (lists != nullptr) lists->Release();
    right += same ? 1 : 0;
    std::printf("  V1 %s: %s\n", pictures.name, same ? "right" : "WRONG");
  }
  const bool ok = right == PICTURES.size();
  std::printf("  V1 %s: %llu of %llu arrays sorted\n", ok ? "PASSED" : "FAILED", (unsigned long long)right, (unsigned long long)PICTURES.size());
  return ok;
}

// V2. of the campaign maps' arrays a spark, a haze, a foam and another picture, and the last of 200, base / weather / snow at 2 / 3 / 5: the
//     picture is, bit for bit, the same shader's with ALL sliders at the value it should get. Thrones has the base slider alone: 1 for the
//     sparks and the haze. CONTROL: the values' pictures differ.
// V3. an emitter without a picture (0x20000 off) at a spark's number: base.
// V4. a battle's array, every slice: the same with the old rule's value (slice 1 snow, 7 weather). With RENODX_TW_TEST_OLD (a folder with the
//     csos from before the lists): that build under the bar for two compiled forms (ByteGate, Same).
// V5. b7 unbound: every slice base.
static bool CheckSliders(const Build& build, const std::string& dump, const std::string& built, int brightness, bool three_sliders) {
  const auto game_code = Load(dump + "/" + build.game);
  ID3D11PixelShader* replacement = Shader(Load(built + "/" + build.built));
  char old_text[MAX_PATH] = {};
  const std::string old_folder = GetEnvironmentVariableA("RENODX_TW_TEST_OLD", old_text, sizeof(old_text)) != 0 ? old_text : "";
  ID3D11PixelShader* old = old_folder.empty() ? nullptr : Shader(Load(old_folder + "/" + build.built));
  Fixture fixture;
  D3D11_SHADER_INPUT_BIND_DESC emitters = {};
  if (replacement == nullptr || (!old_folder.empty() && old == nullptr) || !fixture.Make(game_code)
      || FAILED(fixture.reflection->GetResourceBindingDescByName("cb_vfx_emitter_constants_common", &emitters))) {
    std::printf("%s: part V's shaders not loaded\n  FAILED\n", build.name);
    return false;
  }
  constexpr float BASE = 2.f, WEATHER = 3.f, SNOW = 5.f;
  const float haze = three_sliders ? WEATHER : 1.f, sparks = three_sliders ? SNOW : 1.f;
  const auto settings_of = [&](float base, float weather, float snow) {
    std::vector<uint32_t> words = ReadBuffer(injection);
    std::vector<float> settings(words.size());
    std::memcpy(settings.data(), words.data(), words.size() * 4);
    settings[brightness] = base;
    if (three_sliders) {
      settings[brightness + 1] = weather;
      settings[brightness + 2] = snow;
    }
    return MakeConstants(settings);
  };
  ID3D11Buffer* const apart = settings_of(BASE, WEATHER, SNOW);
  std::map<float, ID3D11Buffer*> all_at;
  for (const float value : {BASE, haze, sparks}) {
    if (!all_at.contains(value)) all_at[value] = settings_of(value, value, value);
  }
  std::array<ID3D11Buffer*, 8> buffers = {};
  std::array<ID3D11ShaderResourceView*, 24> views = {};
  fixture.Inputs(0, false, 1.f, false, &buffers, &views);
  std::vector<uint32_t> rows = ReadBuffer(buffers[emitters.BindPoint]);
  // Every emitter with the picture `slice` (`has`: its bit 0x20000).
  const auto emitters_at = [&](UINT slice, bool has) {
    for (size_t row = 0; row < 512; ++row) {
      rows[row * 4] = has ? (rows[row * 4] | 0x00020000u) : (rows[row * 4] & ~0x00020000u);
      rows[(row * 4) + 1] = slice;
    }
    buffers[emitters.BindPoint]->Release();
    std::vector<float> values(rows.size());
    std::memcpy(values.data(), rows.data(), rows.size() * 4);
    buffers[emitters.BindPoint] = MakeConstants(values);
  };
  const auto same_bits = [](const std::vector<float>& a, const std::vector<float>& b) { return std::memcmp(a.data(), b.data(), a.size() * 4) == 0; };
  // The picture beside the sliders apart is the one with all at `value`.
  const auto follows = [&](UINT slice, bool has, float value) {
    emitters_at(slice, has);
    const auto got = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, apart);
    return same_bits(got, fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, all_at[value]));
  };
  const auto say = [](const char* part, bool ok, const std::string& text) { std::printf("  %s %s: %s\n", part, ok ? "PASSED" : "FAILED", text.c_str()); };
  std::printf("%s: part V\n", build.name);

  struct Row {
    size_t pictures;
    UINT slice;
    float value;
  };
  const std::array<Row, 11> rows_v2 = {{{1, 1, sparks}, {1, 10, haze}, {1, 7, BASE}, {1, 3, BASE}, {2, 6, sparks}, {2, 8, haze}, {2, 1, BASE}, {2, 7, BASE},
                                        {2, 3, BASE}, {3, 199, sparks}, {3, 130, haze}}};
  std::string wrong;
  for (const Row& row : rows_v2) {
    fixture.sheets = SortPictures(PICTURES[row.pictures], built);
    if (!follows(row.slice, true, row.value)) wrong += " " + std::to_string(row.slice) + " of " + PICTURES[row.pictures].name + ";";
    if (fixture.sheets != nullptr) fixture.sheets->Release();
    fixture.sheets = nullptr;
  }
  // Without the lists every emitter takes the base slider: the values' own pictures.
  const auto at_base = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, all_at[BASE]);
  const auto at_haze = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, all_at[haze]);
  const auto at_sparks = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, all_at[sparks]);
  const bool control = !same_bits(at_base, at_haze) && !same_bits(at_base, at_sparks) && (same_bits(at_haze, at_sparks) != three_sliders);
  const bool v2 = wrong.empty() && control;
  say("V2", v2, (wrong.empty() ? "each picture takes its slider" : "wrong slider at slice" + wrong) + (control ? "" : " CONTROL: the sliders' pictures are the same"));

  fixture.sheets = SortPictures(PICTURES[0], built);
  const bool v3 = follows(1, false, BASE);
  say("V3", v3, "an emitter without a picture takes the base slider");

  wrong.clear();
  Tally before;
  for (UINT slice = 0; slice < 25; ++slice) {
    if (!follows(slice, true, (slice == 1) ? sparks : (slice == 7) ? haze : BASE)) wrong += " " + std::to_string(slice);
    if (old == nullptr) continue;
    const auto got = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, apart);
    const auto want = fixture.Draw(old, buffers, views, nullptr, nullptr, W, H, apart);
    for (size_t i = 0; i < got.size(); ++i) before.Add(got[i], want[i]);
  }
  const bool v4 = wrong.empty() && before.ByteGate() && before.Same();
  say("V4", v4, wrong.empty() ? "a battle's 25 pictures take the sliders of before" : "other sliders than before at slice" + wrong);
  if (old != nullptr) {
    before.Print("V4 against the build from before the lists");
  } else {
    std::printf("  V4 the build from before the lists: not given (-Old), not compared\n");
  }
  if (fixture.sheets != nullptr) fixture.sheets->Release();
  fixture.sheets = nullptr;

  wrong.clear();
  for (const UINT slice : {1u, 7u, 10u, 199u}) {
    if (!follows(slice, true, BASE)) wrong += " " + std::to_string(slice);
  }
  const bool v5 = wrong.empty();
  say("V5", v5, wrong.empty() ? "without the lists every picture takes the base slider" : "not the base slider at slice" + wrong);

  Release(&buffers, &views);
  for (const auto& [value, buffer] : all_at) buffer->Release();
  for (IUnknown* object : {static_cast<IUnknown*>(apart), static_cast<IUnknown*>(replacement), static_cast<IUnknown*>(old)}) {
    if (object != nullptr) object->Release();
  }
  MemoryLine(build.name);
  const bool ok = v2 && v3 && v4 && v5;
  std::printf("  %s\n", ok ? "PASSED" : "FAILED");
  return ok;
}

// Part W's weather: fog_VS_PS and what of lighting_VS_PS the fog reads (g_hdr_on 1).
struct Weather {
  std::array<float, 3> colour = {};
  float start = 0.f, strength = 0.f, scale = 0.f, bottom = 0.f, top = 0.f, height_strength = 0.f, blend = 0.f, clear = 0.f;
  std::array<float, 3> sun = {};
  float sun_height = 0.f;
  // battlefog00's opacity over `way` metres, `level` of them level, to the height `y`.
  double Opacity(double way, double level, double y) const {
    const double low = std::clamp((double(top) - y - bottom) / (double(top) - bottom), 0.0, 1.0);
    const double far_off = scale / std::exp2(1.44269502 * (((1.0 - start) * 8.0 - 4.0) + way / (1000.0 * (1.0 - strength))));
    const double amount = height_strength * (low * low * (3.0 - 2.0 * low)) + std::clamp(scale - far_off, 0.0, 1.0);
    const double near_off = std::min(level / std::max(0.001, double(clear)), 1.0);
    return std::clamp(near_off * near_off * (3.0 - 2.0 * near_off) * amount, 0.0, 1.0);
  }
  ID3D11Buffer* Fog() const { return MakeConstants({colour[0], colour[1], colour[2], start, strength, scale, bottom, top, height_strength, blend, clear, 0.f}); }
  ID3D11Buffer* Lighting(float sun_part) const {
    std::vector<float> values(12 * 4, 0.5f);
    values[2] = sun_height;
    for (int channel = 0; channel < 3; ++channel) values[4 + channel] = sun[channel] * sun_part;
    values[44] = 1.f;
    return MakeConstants(values);
  }
};

// W. The fog before a puff (rt_smoke_fog.hlsli): at 5 to 700 m from the eye, the fog's own bit of the emitter on, the emitter unlit (so the
//    sun's colour stands in the fog alone), g_hdr_on on.
// W1. a store of one share s of the sun everywhere, beside the torches or alone: the picture is the GAME's own shader with its sun's colour x
//    lerp(0.2, 1, s) and its sky x lerp(0.65, 1, s), within 1e-4 x the value; at s = 1 the picture without the word's bit 16. CONTROL: a share of
//    0.3 against 1. The torches' light of one colour that is not grey, glow 1.7: it adds opacity x cover x the fog's colour x that light x 1.7 x 1.5
//    x 0.004 to it, within 1 %.
// W2. the fog before a puff is the fog behind it: battlefog00 with a march of the same share and light at every pixel, the puff's own picture at
//    0 (VFX Brightness), both at the same places: the puff's light is battlefog00's x its alpha x the puff's cover, within 1 / 1024. CONTROL: with bit
//    16 off it misses by over 5 % (a share of 0.3). Both at Fog Strength 1, 0.5 and 2, a weather each in turn. Its sky goes evenly with the
//    direction: the two find a pixel's place by other sums, and over W1's random texels the last bit of that turns the card's 1 / 256 filter
//    step, up to 0.004 of the sky.
static bool CheckFogBefore(const Build& build, const std::string& dump, const std::string& built, int weathers) {
  const auto game_code = Load(dump + "/" + build.game);
  const auto own_code = Load(built + "/" + build.built);
  const auto battle_code = Load(dump + "/0xA6A0F887.ps_4_0.cso");
  ID3D11PixelShader* game = Shader(game_code);
  ID3D11PixelShader* replacement = Shader(own_code);
  ID3D11PixelShader* battle = Shader(Load(built + "/0xA6A0F887.cso"));
  Fixture fixture, battle_fixture;
  if (game == nullptr || replacement == nullptr || battle == nullptr || !fixture.Make(game_code) || !battle_fixture.Make(battle_code) || !Declares(own_code, DECLARES_TEXTURE, 46)) {
    std::printf("%s: part W's shaders not loaded, or no ages at t46\n  FAILED\n", build.name);
    return false;
  }
  // By its kind too: a texture's sampler has the same name, and stands first.
  const auto slot_of = [](const Fixture& of, const char* name, D3D_SHADER_INPUT_TYPE kind = D3D_SIT_CBUFFER) {
    for (UINT i = 0; i < of.desc.BoundResources; ++i) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      of.reflection->GetResourceBindingDesc(i, &bind);
      if (bind.Type == kind && std::string(bind.Name) == name) return int(bind.BindPoint);
    }
    return -1;
  };
  const int lighting_slot = slot_of(fixture, "lighting_VS_PS"), fog_slot = slot_of(fixture, "fog_VS_PS"), sky_slot = slot_of(fixture, "s_sky", D3D_SIT_TEXTURE);
  const int emitter_slot = slot_of(fixture, "cb_vfx_emitter_constants_common"), camera_slot = slot_of(fixture, "camera_VS_PS");
  const int battle_lighting = slot_of(battle_fixture, "lighting_VS_PS"), battle_fog = slot_of(battle_fixture, "fog_VS_PS"), battle_sky = slot_of(battle_fixture, "s_sky", D3D_SIT_TEXTURE);
  if (camera_slot != 0 || slot_of(battle_fixture, "camera_VS_PS") != 0 || std::min({lighting_slot, fog_slot, sky_slot, emitter_slot, battle_lighting, battle_fog, battle_sky}) < 0) {
    std::printf("%s: part W's buffers not found\n  FAILED\n", build.name);
    return false;
  }
  // From the puffs' inputs: their places from (3, -25, 4) to (483, 25, 504) off the eye (the vertex shader's v4 out of the camera's rows 4 and 12).
  static constexpr std::array<float, 3> EYE = {120.f, 20.f, -340.f}, FIRST = {3.f, -25.f, 4.f}, SPAN = {480.f, 50.f, 500.f};
  static constexpr std::array<float, 3> STORED = {0.4f, 0.1f, -0.05f};  // the brightness, Co and Cg
  static constexpr float GLOW = 1.7f, SHARE = 0.3f;
  const float middle = STORED[0] - 0.1404f * STORED[1] - 1.4304f * STORED[2];
  const std::array<float, 3> light = {middle + STORED[1], middle + 2.f * STORED[2], middle - STORED[1]};
  std::vector<float> list(((128 * 2) + 1) * 4);
  list[(128 * 4) + 1] = GLOW;
  ID3D11Buffer* glow = MakeConstants(list);
  ID3D11ShaderResourceView* age = MakeStore({1.f, 0.f, 0.f, 0.f});
  Tally same, whole, control;
  uint64_t torch_values = 0, torch_misses = 0, behind_values = 0, behind_misses = 0;
  std::array<uint64_t, FOG_STRENGTHS.size()> strength_misses = {};
  double torch_worst = 0.0, behind_worst = 0.0, off_apart = 0.0, off_sum = 0.0;
  std::array<ID3D11Buffer*, 8> buffers = {}, battle_buffers = {};
  std::array<ID3D11ShaderResourceView*, 24> views = {}, battle_views = {};
  for (int run = 0; run < weathers; ++run) {
    if (run < 3) {  // the puff's own pictures: the later weathers keep the third's
      Release(&buffers, &views);
      fixture.Inputs(run, true, 1.f, false, &buffers, &views);
    }
    // W1's weathers have at least 1 / 1024 of fog before every puff, below which the shader leaves it as it is; W2's are any.
    const bool first_part = run < 2;
    Weather weather;
    for (float& channel : weather.colour) channel = Range(0.2f, 1.f);
    weather.start = Range(0.f, 0.9f);
    weather.strength = Range(0.1f, 0.95f);
    weather.scale = Range(first_part ? 0.2f : 0.f, 1.f);
    weather.bottom = Range(-20.f, 10.f);
    weather.top = weather.bottom + Range(first_part ? 90.f : 20.f, 150.f);
    weather.height_strength = Range(first_part ? 0.3f : 0.f, 1.f);
    weather.blend = Range(0.05f, 0.8f);
    weather.clear = first_part ? Range(0.5f, 4.f) : Range(0.5f, 300.f);
    for (float& channel : weather.sun) channel = Range(60.f, 160.f);
    weather.sun_height = -Range(0.3f, 1.f);
    std::vector<float> camera(36 * 4);
    for (float& value : camera) value = Range(0.02f, 1.f);
    for (int axis = 0; axis < 3; ++axis) {
      camera[axis] = EYE[axis];
      camera[(4 * 4) + axis] = EYE[axis] + FIRST[axis];
      camera[(12 * 4) + axis] = SPAN[axis];
      // battlefog00's world out of its clip place, whatever the depth: the same places.
      const float turn = (axis == 1) ? -0.5f : 0.5f;
      const std::array<float, 4> column = {(axis == 1) ? 0.f : (turn * SPAN[axis]), (axis == 1) ? (turn * SPAN[axis]) : 0.f, 0.f, EYE[axis] + FIRST[axis] + (0.5f * SPAN[axis])};
      std::copy(column.begin(), column.end(), camera.begin() + ((21 + axis) * 4));
    }
    const std::array<float, 4> last_column = {0.f, 0.f, 0.f, 1.f}, screen = {float(W), float(H), 1.f / W, 1.f / H};
    std::copy(last_column.begin(), last_column.end(), camera.begin() + (24 * 4));
    std::copy(screen.begin(), screen.end(), camera.begin() + (27 * 4));
    camera[28 * 4] = 0.f;
    std::vector<float> emitters(512 * 4, 0.f);
    for (int element = 0; element < 512; ++element) emitters[element * 4] = std::bit_cast<float>(0x01020000u);  // in fog, with a picture; unlit, no shine
    const uint32_t sky_seed = 9900 + run;
    const auto take = [](auto** place, auto* made_new) {
      if (*place != nullptr) (*place)->Release();
      *place = made_new;
    };
    take(&buffers[0], MakeConstants(camera));
    take(&buffers[emitter_slot], MakeConstants(emitters));
    take(&buffers[fog_slot], weather.Fog());
    take(&buffers[lighting_slot], weather.Lighting(1.f));
    take(&views[sky_slot], MakeTexture(D3D_SRV_DIMENSION_TEXTURECUBE, sky_seed));
    // The replacement beside a store of `share` and STORED; `state`: the first word of its constants.
    const auto beside = [&](float share, bool alone, uint32_t state, ID3D11Buffer* settings) {
      const std::array<ID3D11ShaderResourceView*, 4> store = {MakeStore(alone ? std::array<float, 4>{share * 0.75f, 0.75f, 0.f, 0.f} : std::array<float, 4>{STORED[0], STORED[1], STORED[2], share * 0.75f}),
                                                              nullptr, alone ? nullptr : MakeStore({0.5f, 0.75f, 0.f, 0.f}), age};
      context->PSSetShaderResources(43, 4, store.data());
      std::vector<float> view(28);
      const std::array<uint32_t, 4> words = {state | (alone ? 8u : 0u), 0u, 0u, 1u + run}, cells = {1u, 1u, 2u, 0u};
      const std::array<float, 4> grid = {0.1f, 800.f, 2.f, 0.5f};
      std::memcpy(view.data(), words.data(), sizeof(words));
      std::copy(grid.begin(), grid.end(), view.begin() + 4);
      view[19] = 100.f;  // every place at 100 m, the middle of the picture
      std::memcpy(view.data() + 20, cells.data(), sizeof(cells));
      ID3D11Buffer* constants = MakeConstants(view);
      context->PSSetConstantBuffers(10, 1, &constants);
      auto got = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, settings, glow);
      ID3D11Buffer* const nothing = nullptr;
      context->PSSetConstantBuffers(10, 1, &nothing);
      constants->Release();
      const std::array<ID3D11ShaderResourceView*, 4> unbound = {};
      context->PSSetShaderResources(43, 4, unbound.data());
      for (ID3D11ShaderResourceView* each : {store[0], store[2]}) {
        if (each != nullptr) each->Release();
      }
      return got;
    };
    // `each` (index of its first value, its cover, the fog's opacity there) for every pixel that is drawn.
    const auto each_pixel = [&](const std::vector<float>& drawn, const auto& each) {
      for (size_t i = 0; i + 3 < drawn.size(); i += 4) {
        if (drawn[i + 3] == SENTINEL) continue;
        const double u = (double((i / 4) % W) + 0.5) / W, v = (double((i / 4) / W) + 0.5) / H;
        const double x = FIRST[0] + (SPAN[0] * u), y = FIRST[1] + (SPAN[1] * v), z = FIRST[2] + (SPAN[2] * u);
        each(i, double(drawn[i + 3]), weather.Opacity(std::sqrt((x * x) + (y * y) + (z * z)), std::hypot(x, z), EYE[1] + y));
      }
    };
    if (first_part) {
      std::vector<float> lit;
      for (const float share : {1.f, SHARE, 0.f}) {
        ID3D11Buffer* const dimmed = weather.Lighting(0.2f + (0.8f * share));
        ID3D11ShaderResourceView* const sky = MakeTexture(D3D_SRV_DIMENSION_TEXTURECUBE, sky_seed, NAN, -1, false, 0.65f + (0.35f * share));
        auto wanted_buffers = buffers;
        auto wanted_views = views;
        wanted_buffers[lighting_slot] = dimmed;
        wanted_views[sky_slot] = sky;
        const auto wanted = fixture.Draw(game, wanted_buffers, wanted_views, nullptr, nullptr);
        dimmed->Release();
        sky->Release();
        for (const bool alone : {false, true}) {
          const auto got = beside(share, alone, 4u | 16u, nullptr);
          for (size_t i = 0; i < wanted.size(); ++i) same.Add(got[i], wanted[i]);
          if (share == 1.f) {
            const auto without = beside(share, alone, 4u, nullptr);
            for (size_t i = 0; i < wanted.size(); ++i) whole.Add(got[i], without[i]);
          }
          if (share != SHARE || alone) continue;
          const auto torches = beside(share, false, 2u | 4u | 16u, nullptr);
          each_pixel(got, [&](size_t i, double cover, double opacity) {
            for (size_t channel = 0; channel < 3; ++channel) {
              const double added = opacity * cover * weather.colour[channel] * light[channel] * GLOW * 1.5 * 0.004;
              const double off = std::fabs(double(torches[i + channel]) - got[i + channel] - added);
              ++torch_values;
              // The two pictures are floats about 1: their last bits are 1e-6 of it. A few covers of the random inputs are under 0.
              if (!(off <= (0.01 * std::fabs(added)) + 2e-6)) ++torch_misses;
              if (added > 2e-3) torch_worst = std::max(torch_worst, off / added);
            }
          });
        }
        if (share == 1.f) lit = wanted;
        if (share == SHARE) {
          for (size_t i = 0; i < wanted.size(); ++i) control.Add(wanted[i], lit[i]);
        }
      }
    }
    // W2.
    ID3D11Buffer* const black_puff = black_puffs[run % FOG_STRENGTHS.size()];
    take(&views[sky_slot], MakeTexture(D3D_SRV_DIMENSION_TEXTURECUBE, sky_seed, NAN, -1, false, 1.f, true));
    battle_buffers[0] = buffers[0];
    battle_buffers[battle_lighting] = buffers[lighting_slot];
    battle_buffers[battle_fog] = buffers[fog_slot];
    battle_views[battle_sky] = views[sky_slot];
    std::vector<float> march(size_t(W / 2) * (H / 2) * 4);
    for (size_t i = 0; i < march.size(); ++i) march[i] = (i % 4 == 3) ? SHARE : light[i % 4];
    const D3D11_SUBRESOURCE_DATA march_data = {march.data(), (W / 2) * 16, 0};
    const D3D11_TEXTURE2D_DESC march_desc = {W / 2, H / 2, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11Texture2D* march_texture = nullptr;
    ID3D11ShaderResourceView* march_view = nullptr;
    device->CreateTexture2D(&march_desc, &march_data, &march_texture);
    device->CreateShaderResourceView(march_texture, nullptr, &march_view);
    std::vector<float> march_words(28);
    const std::array<uint32_t, 4> march_state = {1u, 0u, 0u, 1u}, march_size = {W, H, W / 2, H / 2};
    std::memcpy(march_words.data(), march_state.data(), sizeof(march_state));
    std::memcpy(march_words.data() + 24, march_size.data(), sizeof(march_size));
    ID3D11Buffer* march_constants = MakeConstants(march_words);
    context->PSSetShaderResources(44, 1, &march_view);
    context->PSSetConstantBuffers(10, 1, &march_constants);
    const auto behind = battle_fixture.Draw(battle, battle_buffers, battle_views, nullptr, nullptr, W, H, black_puff, glow);
    ID3D11ShaderResourceView* const no_view = nullptr;
    ID3D11Buffer* const no_buffer = nullptr;
    context->PSSetShaderResources(44, 1, &no_view);
    context->PSSetConstantBuffers(10, 1, &no_buffer);
    march_constants->Release();
    march_view->Release();
    march_texture->Release();
    const auto before = beside(SHARE, false, 2u | 4u | 16u, black_puff);
    const auto before_off = beside(SHARE, false, 2u | 4u, black_puff);
    for (size_t i = 0; i + 3 < before.size(); i += 4) {
      const double cover = before[i + 3];
      if (before[i + 3] == SENTINEL || cover < 0.25) continue;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double wanted = double(behind[i + channel]) * behind[i + 3];
        const double off = std::fabs((before[i + channel] / cover) - wanted);
        ++behind_values;
        if (!(off <= 1.0 / 1024.0)) {
          ++behind_misses;
          ++strength_misses[run % FOG_STRENGTHS.size()];
        }
        behind_worst = std::max(behind_worst, off);
        off_apart += std::fabs((before_off[i + channel] / cover) - wanted);
        off_sum += wanted;
      }
    }
    context->Flush();
  }
  Release(&buffers, &views);
  for (IUnknown* object : {static_cast<IUnknown*>(glow), static_cast<IUnknown*>(age), static_cast<IUnknown*>(game), static_cast<IUnknown*>(replacement), static_cast<IUnknown*>(battle)}) object->Release();
  std::printf("%s: the fog before a puff\n", build.name);
  same.Print("W1 a store of one share vs the game's with its sun and sky dimmed");
  whole.Print("W1 a share of 1 vs the word without 16");
  control.Print("W1 CONTROL a share of 0.3 vs 1 (misses > 0)");
  std::printf("  W1 the torches' light: values %llu, misses %llu, the worst %.3f %%\n", (unsigned long long)torch_values, (unsigned long long)torch_misses, torch_worst * 100.0);
  std::printf("  W2 the fog before a puff vs behind it, %d weathers: values %llu, misses %llu (%llu, %llu and %llu at Fog Strength 1, 0.5 and 2), at most %.6f off (bar 0.000977); CONTROL without 16: %.1f %% off (over 5)\n", weathers,
              (unsigned long long)behind_values, (unsigned long long)behind_misses, (unsigned long long)strength_misses[0], (unsigned long long)strength_misses[1], (unsigned long long)strength_misses[2], behind_worst, 100.0 * off_apart / std::max(off_sum, 1e-30));
  const bool ok = same.Same() && same.values > 0 && whole.Same() && control.misses > 0 && torch_values > 0 && torch_misses == 0 && behind_values > 0 && behind_misses == 0 && off_apart > 0.05 * off_sum;
  std::printf("  %s\n", ok ? "PASSED" : "FAILED");
  return ok;
}

// The battle fog: A, G, H (above).
static bool CheckFog(const Build& build, const std::string& dump, const std::string& built) {
  const auto game_code = Load(dump + "/" + build.game);
  ID3D11PixelShader* game = Shader(game_code);
  ID3D11PixelShader* replacement = Shader(Load(built + "/" + build.built));
  Fixture fixture;
  if (game == nullptr || replacement == nullptr || !fixture.Make(game_code)) {
    std::printf("%s: shaders not loaded (%s, %s)\n  FAILED\n", build.name, build.game, build.built);
    return false;
  }
  Tally a;
  uint64_t written = 0, rgb_moved = 0, alpha_moved = 0, alpha_up = 0, smooth_moved = 0;
  for (int run = 0; run < 12; ++run) {
    std::array<ID3D11Buffer*, 8> buffers = {};
    std::array<ID3D11ShaderResourceView*, 24> views = {};
    fixture.Inputs(run, true, 1.f, false, &buffers, &views);
    const auto game_out = fixture.Draw(game, buffers, views, nullptr, nullptr);
    const auto replacement_out = fixture.Draw(replacement, buffers, views, nullptr, nullptr);
    const auto half_out = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, fog_half);
    const auto smooth_out = fixture.Draw(replacement, buffers, views, nullptr, nullptr, W, H, sky_smooth);
    for (size_t i = 0; i < game_out.size(); ++i) {
      a.Add(replacement_out[i], game_out[i]);
      if (game_out[i] != SENTINEL && game_out[i] != 0.f) ++written;
      if (i % 4 == 3) {
        if (half_out[i] != replacement_out[i]) ++alpha_moved;
        if (half_out[i] > replacement_out[i]) ++alpha_up;
      } else {
        if (std::memcmp(&half_out[i], &replacement_out[i], 4) != 0) ++rgb_moved;
        if (smooth_out[i] != replacement_out[i]) ++smooth_moved;
      }
    }
    Release(&buffers, &views);
    context->Flush();
  }
  MemoryLine(build.name);
  std::printf("%s: %s / %s (written %llu of %llu values)\n", build.name, build.game, build.built, (unsigned long long)written, (unsigned long long)a.values);
  a.Print("A rows at the game's vs the game's");
  std::printf("  G Fog Strength 0.5: rgb moved %llu (0), alpha moved %llu (CONTROL > 0), alpha above A's %llu (0)\n", (unsigned long long)rgb_moved,
              (unsigned long long)alpha_moved, (unsigned long long)alpha_up);
  std::printf("  H Fog & Sky Smoothing Medium: rgb moved %llu (CONTROL > 0)\n", (unsigned long long)smooth_moved);
  const bool ok = a.Same() && written > 0 && rgb_moved == 0 && alpha_moved > 0 && alpha_up == 0 && smooth_moved > 0;
  std::printf("  %s\n", ok ? "PASSED" : "FAILED");
  return ok;
}

// One draw through stream output (nothing rasterized): `vs` with the game's input layout (`layout_code`'s input signature, a
// float4 an input in one vertex buffer: `vertices`), through `hs` / `ds` (patches of three) when given; the last stage's
// `semantic` / `index` as float4s, as many vertices as it wrote.
struct Stages {
  const std::vector<uint8_t>* layout_code;
  const std::vector<uint8_t>* vs;
  const std::vector<uint8_t>* hs = nullptr;
  const std::vector<uint8_t>* ds = nullptr;
  std::array<ID3D11Buffer*, 5> constants = {};  // b0-b4 of every stage
  ID3D11ShaderResourceView* ds_texture = nullptr;
  ID3D11SamplerState* ds_sampler = nullptr;
  std::array<ID3D11ShaderResourceView*, 4> vs_views = {};  // t0-t3 of the vertex shader
  ID3D11SamplerState* vs_sampler = nullptr;
  UINT vertex_count = 0;  // a vertex shader without inputs (SV_VertexID alone): this many vertices, no layout
};

static UINT InputCount(const std::vector<uint8_t>& code) {
  ID3D11ShaderReflection* reflection = nullptr;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&reflection)))) return 0;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  UINT count = 0;
  for (UINT i = 0; i < desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(i, &parameter);
    count += parameter.SystemValueType == D3D_NAME_UNDEFINED ? 1 : 0;
  }
  reflection->Release();
  return count;
}

static std::vector<float> StreamOut(const Stages& stages, const std::vector<float>& vertices, D3D11_PRIMITIVE_TOPOLOGY topology, const char* semantic,
                                    UINT index, BYTE components = 4) {
  std::vector<float> out;
  ID3D11ShaderReflection* reflection = nullptr;
  if (FAILED(D3DReflect(stages.layout_code->data(), stages.layout_code->size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&reflection)))) return out;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (UINT i = 0; i < desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(i, &parameter);
    if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
    elements.push_back({parameter.SemanticName, parameter.SemanticIndex, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, UINT(elements.size() * 16),
                        D3D11_INPUT_PER_VERTEX_DATA, 0});
  }
  const UINT stride = UINT(elements.size() * 16);
  const bool laid_out = !elements.empty();
  const UINT count = laid_out ? UINT(vertices.size() * 4 / stride) : stages.vertex_count;
  const auto& last = stages.ds != nullptr ? *stages.ds : *stages.vs;
  const D3D11_SO_DECLARATION_ENTRY entry = {0, semantic, index, 0, components, 0};
  const UINT out_stride = components * 4;
  const UINT room = count * 64;  // a tessellated patch's vertices
  const D3D11_BUFFER_DESC vertex_desc = {UINT(vertices.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA vertex_data = {vertices.data(), 0, 0};
  const D3D11_BUFFER_DESC out_desc = {room * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0};
  const D3D11_BUFFER_DESC read_desc = {room * 16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  const D3D11_QUERY_DESC query_desc = {D3D11_QUERY_SO_STATISTICS, 0};
  ID3D11InputLayout* layout = nullptr;
  ID3D11Buffer* vertex_buffer = nullptr;
  ID3D11VertexShader* vs = nullptr;
  ID3D11HullShader* hs = nullptr;
  ID3D11DomainShader* ds = nullptr;
  ID3D11GeometryShader* gs = nullptr;
  ID3D11Buffer* output = nullptr;
  ID3D11Buffer* read = nullptr;
  ID3D11Query* query = nullptr;
  const bool made = (!laid_out
                     || (SUCCEEDED(device->CreateInputLayout(elements.data(), UINT(elements.size()), stages.layout_code->data(), stages.layout_code->size(), &layout))
                         && SUCCEEDED(device->CreateBuffer(&vertex_desc, &vertex_data, &vertex_buffer))))
                    && SUCCEEDED(device->CreateVertexShader(stages.vs->data(), stages.vs->size(), nullptr, &vs))
                    && (stages.hs == nullptr || SUCCEEDED(device->CreateHullShader(stages.hs->data(), stages.hs->size(), nullptr, &hs)))
                    && (stages.ds == nullptr || SUCCEEDED(device->CreateDomainShader(stages.ds->data(), stages.ds->size(), nullptr, &ds)))
                    && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(last.data(), last.size(), &entry, 1, &out_stride, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                             nullptr, &gs))
                    && SUCCEEDED(device->CreateBuffer(&out_desc, nullptr, &output)) && SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, &read))
                    && SUCCEEDED(device->CreateQuery(&query_desc, &query));
  if (made) {
    const UINT offset = 0;
    context->IASetInputLayout(layout);
    context->IASetVertexBuffers(0, 1, &vertex_buffer, &stride, &offset);
    context->IASetPrimitiveTopology(topology);
    context->VSSetShader(vs, nullptr, 0);
    context->HSSetShader(hs, nullptr, 0);
    context->DSSetShader(ds, nullptr, 0);
    context->GSSetShader(gs, nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);
    context->VSSetConstantBuffers(0, 5, stages.constants.data());
    context->HSSetConstantBuffers(0, 5, stages.constants.data());
    context->DSSetConstantBuffers(0, 5, stages.constants.data());
    context->VSSetShaderResources(0, 4, stages.vs_views.data());
    context->VSSetSamplers(0, 1, &stages.vs_sampler);
    context->DSSetShaderResources(0, 1, &stages.ds_texture);
    context->DSSetSamplers(0, 1, &stages.ds_sampler);
    context->SOSetTargets(1, &output, &offset);
    context->Begin(query);
    context->Draw(count, 0);
    context->End(query);
    context->SOSetTargets(0, nullptr, nullptr);
    const std::array<ID3D11ShaderResourceView*, 4> no_views = {};
    context->VSSetShaderResources(0, 4, no_views.data());
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    D3D11_QUERY_DATA_SO_STATISTICS statistics = {};
    while (context->GetData(query, &statistics, sizeof(statistics), 0) == S_FALSE) {}
    const UINT written = UINT(std::min<UINT64>(statistics.NumPrimitivesWritten * (topology == D3D11_PRIMITIVE_TOPOLOGY_POINTLIST ? 1 : 3), room));
    context->CopyResource(read, output);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(read, 0, D3D11_MAP_READ, 0, &mapped))) {
      const float* data = static_cast<const float*>(mapped.pData);
      out.assign(data, data + size_t(written) * components);
      context->Unmap(read, 0);
    }
  }
  for (IUnknown* object : std::initializer_list<IUnknown*>{layout, vertex_buffer, vs, hs, ds, gs, output, read, query, reflection}) {
    if (object != nullptr) object->Release();
  }
  return out;
}

// A camera_VS_PS (b0): camera_position, view (c1-c4), projection (c5-c8), view_projection (c9-c12), inv_view (c13-c16), each
// matrix by its rows acting on column vectors (the shaders' dot(r, m._m0i_m1i_m2i_m3i) with column-major registers).
struct Camera {
  std::array<double, 3> position = {};
  std::array<std::array<double, 4>, 4> view = {}, projection = {}, inv_view = {};
  std::vector<float> Constants() const {
    std::vector<float> values(36 * 4, 0.f);
    for (int axis = 0; axis < 3; ++axis) values[axis] = float(position[axis]);
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 4; ++column) {
        double combined = 0.0;
        for (int k = 0; k < 4; ++k) combined += projection[row][k] * view[k][column];
        values[(1 + row) * 4 + column] = float(view[row][column]);
        values[(5 + row) * 4 + column] = float(projection[row][column]);
        values[(9 + row) * 4 + column] = float(combined);
        values[(13 + row) * 4 + column] = float(inv_view[row][column]);
      }
    }
    return values;
  }
};

// A camera at `position` looking along a random direction: view a rotation and translation, inv_view its inverse, a perspective.
static Camera MakeCamera(const std::array<double, 3>& position) {
  Camera camera;
  camera.position = position;
  // A random rotation (Gram-Schmidt of two random vectors).
  std::array<double, 3> forward = {Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f)};
  std::array<double, 3> up = {Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f)};
  const auto normalize = [](std::array<double, 3>* v) {
    const double length = std::sqrt((*v)[0] * (*v)[0] + (*v)[1] * (*v)[1] + (*v)[2] * (*v)[2]);
    for (double& c : *v) c /= length;
  };
  normalize(&forward);
  const double along = up[0] * forward[0] + up[1] * forward[1] + up[2] * forward[2];
  for (int axis = 0; axis < 3; ++axis) up[axis] -= along * forward[axis];
  normalize(&up);
  const std::array<double, 3> right = {up[1] * forward[2] - up[2] * forward[1], up[2] * forward[0] - up[0] * forward[2], up[0] * forward[1] - up[1] * forward[0]};
  const std::array<std::array<double, 3>, 3> rows = {right, up, forward};
  for (int row = 0; row < 3; ++row) {
    double translation = 0.0;
    for (int axis = 0; axis < 3; ++axis) {
      camera.view[row][axis] = rows[row][axis];
      camera.inv_view[axis][row] = rows[row][axis];
      translation -= rows[row][axis] * position[axis];
    }
    camera.view[row][3] = translation;
    camera.inv_view[row][3] = position[row];
  }
  camera.view[3][3] = 1.0;
  camera.inv_view[3][3] = 1.0;
  const double focal = 1.5, near_plane = 0.5, far_plane = 5000.0;
  camera.projection[0][0] = focal;
  camera.projection[1][1] = focal * 16.0 / 9.0;
  camera.projection[2][2] = far_plane / (far_plane - near_plane);
  camera.projection[2][3] = -near_plane * far_plane / (far_plane - near_plane);
  camera.projection[3][2] = 1.0;
  return camera;
}

// Random rows of a placement (POSITION1-3 / the instance's world rows): turned and scaled within `turn`, moved within `move`.
static std::array<std::array<float, 4>, 3> MakeRows(float turn, float move) {
  std::array<std::array<float, 4>, 3> rows = {};
  for (auto& row : rows) row = {Range(-turn, turn), Range(-turn, turn), Range(-turn, turn), Range(-move, move)};
  return rows;
}

static bool SameBits(const float* a, const float* b, size_t count) { return std::memcmp(a, b, count * 4) == 0; }

// The rays' captures of draws no trace has shown (Rarer Objects in the Rays: addon.cpp SCENE_SHADERS' held_row):
// T. the tessellated rigid 9AEE504E (3-control-point patches; HS 0A3E0133, DS 1C0B3B3A), 64 patches, each its placement:
//    T1 rt_capture_rigid_sm41's TEXCOORD0 (a triangle list, no hull or domain shader: rt_core.hpp SceneShader::patch_triangles)
//       equals the game vertex shader's world position (its TEXCOORD0) bit for bit, w 1;
//    T2 motion_record_rigid_sm41's rows (TEXCOORD0-2) are the vertices' POSITION1-3 bit for bit;
//    T3 the game's whole chain (Tessellation 4, displacement 0.1) with the camera 17 km away (past 20 m: no tessellation, the
//       displacement faded out) streams out the capture's triangles, patch for patch, their corners bit for bit;
//    T4 CONTROL: with the camera among the patches (under 5 m: Tessellation 4 in full, the displacement in full) the chain's
//       triangles leave the capture's plane, by at most the displacement (what the rays leave out within 20 m).
// R. the rope 8D0D26B9: rt_capture_rope_sm3's TEXCOORD0 equals the game's world position (its TEXCOORD5) bit for bit.
// Q. the placed rope 3926A823 (turned to the camera in view space): rt_capture_rope_rigid_sm3's TEXCOORD0 through the game's
//    view and projection is the game's SV_Position within 1e-4 x |w|; CONTROL: its TEXCOORD5 (the rope's middle) is not.
static bool CheckCaptures(const std::string& dump, const std::string& built) {
  const auto rigid_game = Load(dump + "/0x9AEE504E.vs_5_0.cso");
  const auto hull = Load(dump + "/0x0A3E0133.hs_5_0.cso");
  const auto domain = Load(dump + "/0x1C0B3B3A.ds_5_0.cso");
  const auto rigid_capture = Load(built + "/rt_capture_rigid_sm41.cso");
  const auto rigid_rows = Load(built + "/motion_record_rigid_sm41.cso");
  const auto rope_game = Load(dump + "/0x8D0D26B9.vs_4_0.cso");
  const auto rope_capture = Load(built + "/rt_capture_rope_sm3.cso");
  const auto placed_rope_game = Load(dump + "/0x3926A823.vs_4_0.cso");
  const auto placed_rope_capture = Load(built + "/rt_capture_rope_rigid_sm3.cso");
  for (const auto* code : {&rigid_game, &hull, &domain, &rigid_capture, &rigid_rows, &rope_game, &rope_capture, &placed_rope_game, &placed_rope_capture}) {
    if (code->empty()) {
      std::printf("captures: a shader is missing\n  FAILED\n");
      return false;
    }
  }
  bool ok = true;

  // T: 64 patches, each its own placement; POSITION0 and the rows small (the world within 1.25 m of the origin).
  constexpr UINT PATCHES = 64;
  const UINT inputs = InputCount(rigid_game);  // POSITION0, TEXCOORD0, NORMAL0-2, COLOR0, POSITION1-7
  std::vector<float> vertices;
  for (UINT patch = 0; patch < PATCHES; ++patch) {
    const auto rows = MakeRows(0.5f, 0.5f);
    for (int corner = 0; corner < 3; ++corner) {
      for (UINT input = 0; input < inputs; ++input) {
        if (input == 0) {
          vertices.insert(vertices.end(), {Range(-0.5f, 0.5f), Range(-0.5f, 0.5f), Range(-0.5f, 0.5f), 1.f});
        } else if (input >= 6 && input <= 8) {
          vertices.insert(vertices.end(), rows[input - 6].begin(), rows[input - 6].end());
        } else {
          vertices.insert(vertices.end(), {Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f)});
        }
      }
    }
  }
  // rigid_config_PS: g_tesselation_factor 4, g_tesselation_displacement_scale 0.1; wind_VS 0. The HS culls patches facing away
  // from cb0[3]: 0 (NaN: none culled).
  ID3D11Buffer* config = MakeConstants({0.f, 0.f, 0.f, 0.f, 0.f, 4.f, 0.1f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f});
  ID3D11Buffer* wind = MakeConstants(std::vector<float>(4, 0.f));
  Camera far_camera = MakeCamera({1e4, 1e4, 1e4});
  Camera near_camera = MakeCamera({0.0, 0.0, 0.0});
  auto far_constants = far_camera.Constants();
  auto near_constants = near_camera.Constants();
  for (int k = 0; k < 4; ++k) far_constants[12 + k] = near_constants[12 + k] = 0.f;
  ID3D11Buffer* far_buffer = MakeConstants(far_constants);
  ID3D11Buffer* near_buffer = MakeConstants(near_constants);
  ID3D11ShaderResourceView* displacement = MakeTexture(D3D_SRV_DIMENSION_TEXTURE2D, 77);
  const D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP,
                                           0.f, 1, D3D11_COMPARISON_NEVER, {0.f, 0.f, 0.f, 0.f}, 0.f, D3D11_FLOAT32_MAX};
  ID3D11SamplerState* sampler = nullptr;
  device->CreateSamplerState(&sampler_desc, &sampler);
  const Stages game_vs = {.layout_code = &rigid_game, .vs = &rigid_game, .constants = {far_buffer, config, wind}};
  const Stages capture = {.layout_code = &rigid_game, .vs = &rigid_capture, .constants = {far_buffer, config, wind}};
  const Stages record = {.layout_code = &rigid_game, .vs = &rigid_rows, .constants = {far_buffer, config, wind}};
  Stages chain = {.layout_code = &rigid_game, .vs = &rigid_game, .hs = &hull, .ds = &domain, .constants = {far_buffer, config, wind},
                  .ds_texture = displacement, .ds_sampler = sampler};
  const auto captured = StreamOut(capture, vertices, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "TEXCOORD", 0);
  // The game's TEXCOORD0 is its xyz.
  const auto world = StreamOut(game_vs, vertices, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "TEXCOORD", 0, 3);
  uint64_t t1_differ = 0, t1_w = 0;
  for (size_t v = 0; v < PATCHES * 3 && captured.size() == PATCHES * 12 && world.size() == PATCHES * 9; ++v) {
    t1_differ += SameBits(&captured[v * 4], &world[v * 3], 3) ? 0 : 1;
    t1_w += captured[v * 4 + 3] == 1.f ? 0 : 1;
  }
  const bool t1 = captured.size() == PATCHES * 12 && world.size() == PATCHES * 9 && t1_differ == 0 && t1_w == 0;
  std::printf("T tessellated rigid 9AEE504E (%u patches)\n  T1 capture vs the game's world position: %zu / %zu vertices, %llu differ, %llu w not 1 (0, 0)\n", PATCHES,
              captured.size() / 4, world.size() / 3, (unsigned long long)t1_differ, (unsigned long long)t1_w);
  uint64_t t2_differ = 0;
  for (UINT row = 0; row < 3; ++row) {
    const auto rows = StreamOut(record, vertices, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST, "TEXCOORD", row);
    for (size_t v = 0; v < PATCHES * 3; ++v) {
      t2_differ += (rows.size() == PATCHES * 12 && SameBits(&rows[v * 4], &vertices[(v * inputs + 6 + row) * 4], 4)) ? 0 : 1;
    }
  }
  std::printf("  T2 rows vs POSITION1-3: %llu of %u differ (0)\n", (unsigned long long)t2_differ, PATCHES * 9);
  const auto far_chain = StreamOut(chain, vertices, D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST, "TEXCOORD", 0);
  uint64_t t3_differ = 0;
  // Corner order within a triangle is the tessellator's: compared as sets.
  const auto sorted = [](const float* triangle) {
    std::array<std::array<uint32_t, 3>, 3> corners = {};
    for (int c = 0; c < 3; ++c) std::memcpy(corners[c].data(), triangle + c * 4, 12);
    std::sort(corners.begin(), corners.end());
    return corners;
  };
  for (UINT patch = 0; patch < PATCHES && far_chain.size() == captured.size(); ++patch) {
    t3_differ += sorted(&far_chain[patch * 12]) == sorted(&captured[patch * 12]) ? 0 : 1;
  }
  const bool t3 = far_chain.size() == captured.size() && t3_differ == 0;
  std::printf("  T3 the game's chain 17 km away: %zu triangles (%u), %llu differ from the capture's (0)\n", far_chain.size() / 12, PATCHES,
              (unsigned long long)t3_differ);
  chain.constants[0] = near_buffer;
  const auto near_chain = StreamOut(chain, vertices, D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST, "TEXCOORD", 0);
  const size_t per_patch = near_chain.size() / 12 / PATCHES;
  double largest = 0.0;
  uint64_t off_plane = 0;
  for (UINT patch = 0; patch < PATCHES && per_patch > 0 && near_chain.size() == per_patch * PATCHES * 12; ++patch) {
    const float* a = &captured[patch * 12];
    const std::array<double, 3> e1 = {double(a[4]) - a[0], double(a[5]) - a[1], double(a[6]) - a[2]};
    const std::array<double, 3> e2 = {double(a[8]) - a[0], double(a[9]) - a[1], double(a[10]) - a[2]};
    std::array<double, 3> n = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (double& c : n) c /= length;
    for (size_t v = patch * per_patch * 3; v < (patch + 1) * per_patch * 3; ++v) {
      const float* p = &near_chain[v * 4];
      const double distance = std::fabs((p[0] - a[0]) * n[0] + (p[1] - a[1]) * n[1] + (p[2] - a[2]) * n[2]);
      largest = std::max(largest, distance);
      off_plane += distance > 1e-3 ? 1 : 0;
    }
  }
  const bool t4 = per_patch > 1 && near_chain.size() == per_patch * PATCHES * 12 && off_plane > 0 && largest <= 0.1 + 1e-4;
  std::printf("  T4 CONTROL the chain among the patches: %zu triangles a patch (> 1), %llu of %zu corners off the capture's plane (> 0), at most %.4f (<= 0.1)\n",
              per_patch, (unsigned long long)off_plane, near_chain.size() / 4, largest);
  const bool t2 = t2_differ == 0;
  std::printf("  %s\n", t1 && t2 && t3 && t4 ? "PASSED" : "FAILED");
  ok = ok && t1 && t2 && t3 && t4;
  for (IUnknown* object : std::initializer_list<IUnknown*>{config, wind, far_buffer, near_buffer, displacement, sampler}) {
    if (object != nullptr) object->Release();
  }

  // R and Q: 300 vertices a rope, the camera 30-60 m away.
  constexpr UINT ROPE_VERTICES = 300;
  const Camera rope_camera = MakeCamera({Range(30.f, 60.f), Range(5.f, 20.f), Range(-60.f, -30.f)});
  ID3D11Buffer* rope_constants = MakeConstants(rope_camera.Constants());
  for (const bool placed : {false, true}) {
    const auto& game_code = placed ? placed_rope_game : rope_game;
    const UINT rope_inputs = InputCount(game_code);  // POSITION0, NORMAL0, TEXCOORD0-2 (and POSITION1-6 placed)
    std::vector<float> rope;
    for (UINT v = 0; v < ROPE_VERTICES; ++v) {
      const auto rows = MakeRows(1.f, 10.f);
      for (UINT input = 0; input < rope_inputs; ++input) {
        if (input == 0) {
          rope.insert(rope.end(), {Range(-10.f, 10.f), Range(0.f, 10.f), Range(-10.f, 10.f), 1.f});
        } else if (input == 1) {
          rope.insert(rope.end(), {Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f), 0.f});
        } else if (input == 3) {
          rope.insert(rope.end(), {Range(0.02f, 0.2f), Range(0.f, 1.f), 0.f, 0.f});  // the width, the uv's v
        } else if (input >= 5 && input <= 7) {
          rope.insert(rope.end(), rows[input - 5].begin(), rows[input - 5].end());
        } else {
          rope.insert(rope.end(), {Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f)});
        }
      }
    }
    const Stages game_stages = {.layout_code = &game_code, .vs = &game_code, .constants = {rope_constants}};
    const Stages capture_stages = {.layout_code = &game_code, .vs = placed ? &placed_rope_capture : &rope_capture, .constants = {rope_constants}};
    const auto rope_world = StreamOut(capture_stages, rope, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "TEXCOORD", 0);
    const auto game_world = StreamOut(game_stages, rope, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "TEXCOORD", 5);
    const bool counted = rope_world.size() == ROPE_VERTICES * 4 && game_world.size() == ROPE_VERTICES * 4;
    if (!placed) {
      // CONTROL: the game's from another camera (the ribbon turns to it).
      ID3D11Buffer* other_constants = MakeConstants(MakeCamera({-40.0, 30.0, 50.0}).Constants());
      const Stages other_stages = {.layout_code = &game_code, .vs = &game_code, .constants = {other_constants}};
      const auto other_world = StreamOut(other_stages, rope, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "TEXCOORD", 5);
      other_constants->Release();
      uint64_t differ = 0, control_differ = 0;
      for (UINT v = 0; v < ROPE_VERTICES && counted && other_world.size() == ROPE_VERTICES * 4; ++v) {
        differ += SameBits(&rope_world[v * 4], &game_world[v * 4], 4) ? 0 : 1;
        control_differ += SameBits(&rope_world[v * 4], &other_world[v * 4], 4) ? 0 : 1;
      }
      const bool r = counted && other_world.size() == ROPE_VERTICES * 4 && differ == 0 && control_differ > ROPE_VERTICES / 2;
      std::printf("R rope 8D0D26B9: capture vs the game's world position: %zu vertices, %llu differ (0); CONTROL the game's from another camera: %llu differ (> %u)\n  %s\n",
                  rope_world.size() / 4, (unsigned long long)differ, (unsigned long long)control_differ, ROPE_VERTICES / 2, r ? "PASSED" : "FAILED");
      ok = ok && r;
      continue;
    }
    const auto game_clip = StreamOut(game_stages, rope, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "SV_Position", 0);
    const auto clip_of = [&rope_camera](const float* world) {
      std::array<double, 4> view = {}, clip = {};
      for (int row = 0; row < 4; ++row) {
        for (int k = 0; k < 4; ++k) view[row] += rope_camera.view[row][k] * double(k < 3 ? world[k] : 1.f);
      }
      for (int row = 0; row < 4; ++row) {
        for (int k = 0; k < 4; ++k) clip[row] += rope_camera.projection[row][k] * view[k];
      }
      return clip;
    };
    uint64_t misses = 0, control_misses = 0;
    for (UINT v = 0; v < ROPE_VERTICES && counted && game_clip.size() == ROPE_VERTICES * 4; ++v) {
      const auto ours = clip_of(&rope_world[v * 4]);
      const auto middle = clip_of(&game_world[v * 4]);
      const double tolerance = 1e-4 * std::max(1.0, std::fabs(double(game_clip[v * 4 + 3])));
      bool miss = false, control_miss = false;
      for (int c = 0; c < 4; ++c) {
        miss = miss || std::fabs(ours[c] - game_clip[v * 4 + c]) > tolerance;
        control_miss = control_miss || std::fabs(middle[c] - game_clip[v * 4 + c]) > tolerance;
      }
      misses += miss ? 1 : 0;
      control_misses += control_miss ? 1 : 0;
    }
    const bool q = counted && game_clip.size() == ROPE_VERTICES * 4 && misses == 0 && control_misses > ROPE_VERTICES / 2;
    std::printf("Q placed rope 3926A823: capture through view and projection vs the game's SV_Position: %llu of %u miss (0); CONTROL the rope's middle: %llu miss (> %u)\n  %s\n",
                (unsigned long long)misses, ROPE_VERTICES, (unsigned long long)control_misses, ROPE_VERTICES / 2, q ? "PASSED" : "FAILED");
    ok = ok && q;
  }
  rope_constants->Release();
  return ok;
}

// S. The particles' vertex shaders (Smoke Shadows' and Particle Resolution's draws, rt_scene.hpp PARTICLE_VERTEX_SHADERS):
// A3966664 (vs40_main, Shader Model 4 / 4.1: its sorted list a 2D texture, g_sorted_data_tex_width wide) streams out what
// A7F257B5 (vs50_main, Shader Model 5: the list a structured buffer) does for the same particles, every output (the
// records rt_core's CaptureParticles keeps: SV_POSITION, COLOR0, TEXCOORD3, TEXCOORD0), within 1e-4 x the value (another
// shader model's code); CONTROL: the list laid at another width differs.
static bool CheckParticles(const std::string& dump) {
  const auto shader_5 = Load(dump + "/0xA7F257B5.vs_5_0.cso");
  const auto shader_4 = Load(dump + "/0xA3966664.vs_4_0.cso");
  if (shader_5.empty() || shader_4.empty()) {
    std::printf("S particles: a shader is missing\n  FAILED\n");
    return false;
  }
  constexpr UINT EMITTER_WIDTH = 8, PARTICLE_WIDTH = 16, SORTED_WIDTH = 16, SLICES = 8, PARTICLES = 256, ALIVE = 200;
  const auto array_texture = [](UINT width, const std::vector<float>& texels) {
    const D3D11_TEXTURE2D_DESC desc = {width, width, 1, SLICES, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    std::vector<D3D11_SUBRESOURCE_DATA> init(SLICES);
    for (UINT slice = 0; slice < SLICES; ++slice) init[slice] = {texels.data() + size_t(slice) * width * width * 4, width * 16, 0};
    ID3D11Texture2D* texture = nullptr;
    ID3D11ShaderResourceView* view = nullptr;
    if (SUCCEEDED(device->CreateTexture2D(&desc, init.data(), &texture))) {
      device->CreateShaderResourceView(texture, nullptr, &view);
      texture->Release();
    }
    return view;
  };
  const auto random_texels = [](UINT width) {
    std::vector<float> texels(size_t(width) * width * SLICES * 4);
    for (float& texel : texels) texel = Range(0.f, 1.f);
    return texels;
  };
  const auto whole = [](UINT limit) { return float(std::uniform_int_distribution<UINT>(0, limit - 1)(rng)); };
  // g_emitter_instances: slice 2 w its visibility (above 0.01), slice 3 x its constants' index, y its scale.
  auto emitters = random_texels(EMITTER_WIDTH);
  for (UINT texel = 0; texel < EMITTER_WIDTH * EMITTER_WIDTH; ++texel) {
    emitters[(2 * EMITTER_WIDTH * EMITTER_WIDTH + texel) * 4 + 3] = Range(0.1f, 1.f);
    emitters[(3 * EMITTER_WIDTH * EMITTER_WIDTH + texel) * 4 + 0] = whole(64);
    emitters[(3 * EMITTER_WIDTH * EMITTER_WIDTH + texel) * 4 + 1] = Range(0.5f, 2.f);
  }
  // g_particle_instances: slice 0 x its emitter, slice 1 its position.
  auto particles = random_texels(PARTICLE_WIDTH);
  for (UINT texel = 0; texel < PARTICLE_WIDTH * PARTICLE_WIDTH; ++texel) {
    particles[texel * 4 + 0] = whole(EMITTER_WIDTH * EMITTER_WIDTH);
    for (int axis = 0; axis < 3; ++axis) particles[(PARTICLE_WIDTH * PARTICLE_WIDTH + texel) * 4 + axis] = Range(-50.f, 50.f);
  }
  ID3D11ShaderResourceView* emitter_view = array_texture(EMITTER_WIDTH, emitters);
  ID3D11ShaderResourceView* particle_view = array_texture(PARTICLE_WIDTH, particles);
  ID3D11ShaderResourceView* constants_view = array_texture(16, random_texels(16));
  // The sorted list (distance, particle), as Shader Model 5's structured buffer and 4's texture (texel i % width, i / width).
  std::vector<float> sorted(size_t(PARTICLES) * 2);
  std::vector<float> sorted_texels(size_t(SORTED_WIDTH) * SORTED_WIDTH * 4, 0.f);
  for (UINT entry = 0; entry < PARTICLES; ++entry) {
    sorted[entry * 2] = Range(0.f, 100.f);
    sorted[entry * 2 + 1] = whole(PARTICLES);
    sorted_texels[entry * 4] = sorted[entry * 2];
    sorted_texels[entry * 4 + 1] = sorted[entry * 2 + 1];
  }
  const D3D11_BUFFER_DESC structured_desc = {PARTICLES * 8, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 8};
  const D3D11_SUBRESOURCE_DATA structured_data = {sorted.data(), 0, 0};
  ID3D11Buffer* structured = nullptr;
  ID3D11ShaderResourceView* structured_view = nullptr;
  D3D11_SHADER_RESOURCE_VIEW_DESC structured_view_desc = {};
  structured_view_desc.Format = DXGI_FORMAT_UNKNOWN;
  structured_view_desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
  structured_view_desc.Buffer.NumElements = PARTICLES;
  if (SUCCEEDED(device->CreateBuffer(&structured_desc, &structured_data, &structured))) {
    device->CreateShaderResourceView(structured, &structured_view_desc, &structured_view);
  }
  const D3D11_TEXTURE2D_DESC sorted_desc = {SORTED_WIDTH, SORTED_WIDTH, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA sorted_data = {sorted_texels.data(), SORTED_WIDTH * 16, 0};
  ID3D11Texture2D* sorted_texture = nullptr;
  ID3D11ShaderResourceView* sorted_view = nullptr;
  if (SUCCEEDED(device->CreateTexture2D(&sorted_desc, &sorted_data, &sorted_texture))) device->CreateShaderResourceView(sorted_texture, nullptr, &sorted_view);
  // b0 the camera's position; b1 cb_vfx_shared (the widths, the particles alive); b2 cb_vfx (the camera's axes, view 0);
  // b3 behaviour_mask (w the view: 0); b4 the emitters' culling distances, rotation, scroll, atlas (floats), cells and
  // animation (small integers and flags), animation (floats).
  std::vector<float> camera(36 * 4, 0.f);
  camera[1] = 2.f;
  const auto shared_for = [](UINT sorted_width) {
    return MakeConstants({float(EMITTER_WIDTH), float(PARTICLE_WIDTH), float(sorted_width), float(ALIVE)});
  };
  const std::vector<float> axes = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  std::vector<float> behaviours(512 * 4, 0.f);
  for (UINT emitter = 0; emitter < 512; ++emitter) {
    const uint32_t mask[4] = {std::uniform_int_distribution<uint32_t>(0, 31)(rng), std::uniform_int_distribution<uint32_t>(0, 3)(rng),
                              std::uniform_int_distribution<uint32_t>(0, 3)(rng), 0u};
    std::memcpy(&behaviours[emitter * 4], mask, 16);
  }
  std::vector<float> emitter_constants(3584 * 4, 0.f);
  for (UINT emitter = 0; emitter < 512; ++emitter) {
    const float culling[4] = {Range(0.f, 2.f), Range(2.f, 5.f), Range(200.f, 300.f), Range(300.f, 400.f)};
    std::memcpy(&emitter_constants[emitter * 4], culling, 16);
    for (UINT block : {512u, 1024u, 3072u}) {
      for (int k = 0; k < 4; ++k) emitter_constants[(block + emitter) * 4 + k] = Range(-1.f, 1.f);
    }
    const float atlas[4] = {Range(0.25f, 1.f), Range(0.25f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f)};
    std::memcpy(&emitter_constants[(1536 + emitter) * 4], atlas, 16);
    const uint32_t cells[4] = {std::uniform_int_distribution<uint32_t>(1, 4)(rng), std::uniform_int_distribution<uint32_t>(1, 4)(rng),
                               std::uniform_int_distribution<uint32_t>(1, 16)(rng), std::uniform_int_distribution<uint32_t>(0, 1)(rng)};
    std::memcpy(&emitter_constants[(2048 + emitter) * 4], cells, 16);
    uint32_t animation[4];
    for (uint32_t& flag : animation) flag = std::uniform_int_distribution<uint32_t>(0, 1)(rng);
    std::memcpy(&emitter_constants[(2560 + emitter) * 4], animation, 16);
  }
  ID3D11Buffer* camera_buffer = MakeConstants(camera);
  ID3D11Buffer* shared_buffer = shared_for(SORTED_WIDTH);
  ID3D11Buffer* shared_other = shared_for(SORTED_WIDTH / 2);
  ID3D11Buffer* axes_buffer = MakeConstants(axes);
  ID3D11Buffer* behaviours_buffer = MakeConstants(behaviours);
  ID3D11Buffer* emitter_buffer = MakeConstants(emitter_constants);
  const D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                           0.f, 1, D3D11_COMPARISON_NEVER, {0.f, 0.f, 0.f, 0.f}, 0.f, D3D11_FLOAT32_MAX};
  ID3D11SamplerState* sampler = nullptr;
  device->CreateSamplerState(&sampler_desc, &sampler);
  const Stages stages_5 = {.layout_code = &shader_5, .vs = &shader_5,
                           .constants = {camera_buffer, shared_buffer, axes_buffer, behaviours_buffer, emitter_buffer},
                           .vs_views = {emitter_view, particle_view, structured_view, constants_view}, .vs_sampler = sampler, .vertex_count = ALIVE};
  Stages stages_4 = stages_5;
  stages_4.layout_code = &shader_4;
  stages_4.vs = &shader_4;
  stages_4.vs_views[2] = sorted_view;
  Stages control = stages_4;
  control.constants[1] = shared_other;
  struct Output {
    const char* semantic;
    UINT index;
    BYTE components;
  };
  constexpr std::array<Output, 9> OUTPUTS = {{{"SV_POSITION", 0, 4}, {"COLOR", 0, 4}, {"TEXCOORD", 0, 4}, {"TEXCOORD", 1, 4}, {"TEXCOORD", 2, 4},
                                              {"TEXCOORD", 3, 4}, {"TEXCOORD", 4, 4}, {"TEXCOORD", 5, 3}, {"TEXCOORD", 6, 3}}};
  Tally s;
  Tally c;
  uint64_t counted = 0, drawn = 0;
  for (const Output& output : OUTPUTS) {
    const auto ours = StreamOut(stages_4, {}, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST, output.semantic, output.index, output.components);
    const auto theirs = StreamOut(stages_5, {}, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST, output.semantic, output.index, output.components);
    const auto other = StreamOut(control, {}, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST, output.semantic, output.index, output.components);
    counted += (ours.size() == size_t(ALIVE) * output.components && theirs.size() == ours.size() && other.size() == ours.size()) ? 1 : 0;
    for (size_t i = 0; i < ours.size() && i < theirs.size() && i < other.size(); ++i) {
      s.Add(ours[i], theirs[i]);
      c.Add(other[i], theirs[i]);
    }
    if (std::string(output.semantic) == "COLOR") {
      for (size_t i = 3; i < theirs.size(); i += 4) drawn += theirs[i] != 0.f ? 1 : 0;
    }
  }
  std::printf("S particles A3966664 (sm_4_0) vs A7F257B5 (sm_5_0): %u particles, 9 outputs streamed %llu of 9, %llu with colour alpha\n", ALIVE,
              (unsigned long long)counted, (unsigned long long)drawn);
  s.Print("every output vs Shader Model 5's");
  c.Print("CONTROL the list at another width");
  const bool ok = counted == OUTPUTS.size() && drawn > ALIVE / 4 && s.Same() && c.misses > 0;
  std::printf("  %s\n", ok ? "PASSED" : "FAILED");
  for (IUnknown* object : std::initializer_list<IUnknown*>{emitter_view, particle_view, constants_view, structured, structured_view, sorted_texture, sorted_view,
                                                           camera_buffer, shared_buffer, shared_other, axes_buffer, behaviours_buffer, emitter_buffer, sampler}) {
    if (object != nullptr) object->Release();
  }
  return ok;
}

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("usage: tests.exe <the game's dumped csos> <the add-on's built csos> <VFX Brightness's float in b13> <Fog Strength's (-1 none)> <Stronger Torch Light on Smoke's (-1 none)> [builds | all]\n");
    return 2;
  }
  const std::string dump = argv[1];
  const std::string built = argv[2];
  const int brightness = std::atoi(argv[3]);
  const int fog_strength = std::atoi(argv[4]);
  const int torch_row = std::atoi(argv[5]);
  const std::string mode = argc > 6 ? argv[6] : "";
  const bool all = mode == "builds" || mode == "all";
  D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;
  // VFX Brightness and (Attila's two after it: weather, snow) at 1, Fog Strength 1 and Fog & Sky Smoothing off (the float
  // before Fog Strength is its strength, the one before that the smoothing; shared.h): the game's look. Then the others.
  std::vector<float> settings(256 * 4, 0.f);
  for (int k = 0; k < 3; ++k) settings[brightness + k] = 1.f;
  if (fog_strength >= 2) settings[fog_strength] = 1.f;
  injection = MakeConstants(settings);
  if (fog_strength >= 2) {
    settings[fog_strength] = 0.5f;
    fog_half = MakeConstants(settings);
    settings[fog_strength] = 1.f;
    settings[fog_strength - 2] = 2.f;
    settings[fog_strength - 1] = 1.f;
    sky_smooth = MakeConstants(settings);
    settings[fog_strength - 2] = 0.f;
    settings[fog_strength - 1] = 0.f;
  }
  if (torch_row >= 0) {
    settings[torch_row] = 1.f;
    torch_level = MakeConstants(settings);
    settings[torch_row] = 0.f;
  }
  settings[brightness] = 0.f;
  if (fog_strength >= 2) {
    for (size_t index = 0; index < FOG_STRENGTHS.size(); ++index) {
      settings[fog_strength] = FOG_STRENGTHS[index];
      black_puffs[index] = MakeConstants(settings);
    }
    settings[fog_strength] = 1.f;
  }
  settings[brightness] = 2.f;
  brighter_2 = MakeConstants(settings);
  settings[brightness] = 3.f;
  brighter_3 = MakeConstants(settings);
  constexpr std::array<Build, 13> BUILDS = {{
      {"vfx00 high quality, gather 5.0, sm_5_0", "0xACE33D5D.ps_5_0.cso", "0xACE33D5D.cso", Kind::COMPARISON_SAMPLER, ""},
      {"high quality, gather 4.1, sm_4_1", "0xF5F73B79.ps_4_1.cso", "0xF5F73B79.cso", Kind::SHADOW_TEXTURE, ""},
      {"high quality, software, sm_5_0", "0x79A71E7B.ps_5_0.cso", "0x79A71E7B.cso", Kind::SHADOW_TEXTURE, "0x905429B6.ps_5_0.cso"},
      {"high quality, software, sm_4_0", "0x1F60E59D.ps_4_0.cso", "0x1F60E59D.cso", Kind::SHADOW_TEXTURE, "0x2F66954B.ps_4_0.cso"},
      {"high quality, pcf, sm_5_0", "0x905429B6.ps_5_0.cso", "0x905429B6.cso", Kind::SHADOW_TEXTURE, "0xDF0F041A.ps_5_0.cso"},
      {"high quality, pcf, sm_4_0", "0x2F66954B.ps_4_0.cso", "0x2F66954B.cso", Kind::SHADOW_TEXTURE, "0x3A12A66D.ps_4_0.cso"},
      {"high quality, fetch4, sm_5_0", "0xDF0F041A.ps_5_0.cso", "0xDF0F041A.cso", Kind::SHADOW_TEXTURE, "0x79A71E7B.ps_5_0.cso"},
      {"high quality, fetch4, sm_4_0", "0x3A12A66D.ps_4_0.cso", "0x3A12A66D.cso", Kind::SHADOW_TEXTURE, "0x1F60E59D.ps_4_0.cso"},
      {"high quality, no shadows, sm_5_0", "0xF9D9D3FB.ps_5_0.cso", "0xF9D9D3FB.cso", Kind::NO_SHADOW_MAP, ""},
      {"high quality, no shadows, sm_4_0", "0xEA5AB372.ps_4_0.cso", "0xEA5AB372.cso", Kind::NO_SHADOW_MAP, ""},
      {"vfx01 ps_main, sm_5_0", "0xF5379F78.ps_5_0.cso", "0xF5379F78.cso", Kind::PS_MAIN, ""},
      {"ps_main, sm_4_0", "0x2CA01137.ps_4_0.cso", "0x2CA01137.cso", Kind::PS_MAIN, ""},
      {"ps_main, gather 4.1, sm_4_1", "0x6DCB7DA0.ps_4_1.cso", "0x6DCB7DA0.cso", Kind::PS_MAIN, ""},
  }};
  int passed = 0, checked = 0;
  // RENODX_TW_TEST_ONLY=<text>: only the builds whose name holds it ("battlefog": the fog's two; the captures and particles
  // skipped), for a look at a few.
  char only_text[64] = {};
  const std::string only = GetEnvironmentVariableA("RENODX_TW_TEST_ONLY", only_text, sizeof(only_text)) != 0 ? only_text : "";
  const bool torch_alone = GetEnvironmentVariableW(L"RENODX_TW_TEST_TORCH", nullptr, 0) != 0;
  const bool fog_alone = GetEnvironmentVariableW(L"RENODX_TW_TEST_FOG", nullptr, 0) != 0;
  const bool sliders_alone = GetEnvironmentVariableW(L"RENODX_TW_TEST_SLIDERS", nullptr, 0) != 0;
  if (!torch_alone && !fog_alone && (sliders_alone || only.empty())) {
    ++checked;
    std::printf("part V1: the lists of the effects' pictures\n");
    passed += CheckLists(built) ? 1 : 0;
  }
  for (const Build& build : BUILDS) {
    if (!only.empty() && std::string(build.name).find(only) == std::string::npos) continue;
    if (!all && !std::ifstream(built + "/" + build.built).good()) {
      std::printf("%s: not in this add-on (skipped)\n", build.name);
      continue;
    }
    ++checked;
    if (sliders_alone) {
      passed += CheckSliders(build, dump, built, brightness, torch_row >= 0) ? 1 : 0;
      continue;
    }
    bool ok = fog_alone || ((torch_alone || Check(build, dump, built)) && CheckTorch(build, dump, built));
    // Part W where the row's shader reads the store (Attila alone, as Stronger Torch Light on Smoke): 64 weathers of W2 once, 4 for the other builds.
    if (torch_row >= 0 && !torch_alone) ok = CheckFogBefore(build, dump, built, (build.kind == Kind::COMPARISON_SAMPLER) ? 64 : 4) && ok;
    // Attila alone has the two sliders beside the base one.
    if (!torch_alone && !fog_alone) ok = CheckSliders(build, dump, built, brightness, torch_row >= 0) && ok;
    passed += ok ? 1 : 0;
  }
  constexpr std::array<Build, 2> FOG_BUILDS = {{
      {"battlefog00, sm_3_0", "0xA6A0F887.ps_4_0.cso", "0xA6A0F887.cso", Kind::PS_MAIN, ""},
      {"battlefog01 MSAA, sm_4_1", "0xA538288B.ps_4_1.cso", "0xA538288B.cso", Kind::PS_MAIN, ""},
  }};
  for (const Build& build : FOG_BUILDS) {
    if (fog_strength < 2 || torch_alone || fog_alone || sliders_alone) break;
    if (!only.empty() && std::string(build.name).find(only) == std::string::npos) continue;
    if (!all && !std::ifstream(built + "/" + build.built).good()) {
      std::printf("%s: not in this add-on (skipped)\n", build.name);
      continue;
    }
    ++checked;
    passed += CheckFog(build, dump, built) ? 1 : 0;
  }
  if (!only.empty()) {
    std::printf("RENODX_TW_TEST_ONLY=%s: captures and particles skipped\n", only.c_str());
  } else if (torch_alone || fog_alone || sliders_alone) {
    std::printf("%s alone\n", torch_alone ? "RENODX_TW_TEST_TORCH: part L" : fog_alone ? "RENODX_TW_TEST_FOG: part W" : "RENODX_TW_TEST_SLIDERS: part V");
  } else {
    if (mode == "all" || std::ifstream(built + "/rt_capture_rope_sm3.cso").good()) {
      ++checked;
      passed += CheckCaptures(dump, built) ? 1 : 0;
    } else {
      std::printf("captures: not in this add-on (skipped)\n");
    }
    ++checked;
    passed += CheckParticles(dump) ? 1 : 0;
  }
  std::printf("peak private bytes %.2f GB\n", tw_test::PrivateGb(true));
  std::printf("%s: %d of %d (%s%s%s)\n", passed == checked && checked > 0 ? "PASS" : "FAIL", passed, checked,
              ("the smoke bar, " + std::to_string(smoke_only_builds) + " passed on it alone").c_str(),
              only.empty() ? "" : "; RENODX_TW_TEST_ONLY=", only.c_str());
  return passed == checked && checked > 0 ? 0 : 1;
}
