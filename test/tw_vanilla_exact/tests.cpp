// R13 (hdr-review-rules.md, "Vanilla exact first"): every replaced shader's Vanilla path (Rendering Mode SDR; Off where
// a mod's Vanilla is its own) on the GPU against the game's own bytes, on the same inputs, every draw over the 3840 x 2160
// screen (R-631). Every comparison runs on the GPU (Compare).
// vanilla_exact.exe <manifest> [--no-mutants] [--dump <part of a name>]: one shader a line, tab-separated: game, shader,
// the game's cso, the add-on's cso (the build's flags, its reflection kept), settings (name=value,...: the add-on's
// shader_injection members on top of BASE_SETTINGS), constant registers (GameConstants). run.ps1 writes it from its table
// of games.
// Inputs from the game's reflection: each texture by its name (the scene: 64 colours x 48 exposures over the screen,
// tw_divinity1's; bloom; depth; the auto exposure's black / white points; an S-curve; masks), each constant by its name (screen size,
// gamma 2.0, a near-identity colour matrix, debug and editor switches off; the rest fixed noise), 4 samples where a
// texture is multisampled; pixel shaders on a full-screen triangle whose outputs are their inputs, vertex shaders on
// points through stream output, compute shaders (R-775) one thread a screen texel, their outputs every RWTexture2D and
// buffer they write (an append buffer's elements sorted, as the threads append them in any order, its count printed
// and > 0). The add-on's own bindings: shader_injection from the settings, the rest unbound (its
// features off). Two input sets:
//   exact: bloom textures flat, bright passes (bloom*) at their source's size: the bloom smoothing (audit R6) is exact
//          by construction there;
//   full:  bloom textures varied, bright passes at a quarter of their source.
// Binds (a manifest's ninth field, MakeBinds): the add-on's own inputs bound (a switch, or a texture read in place of one
// of the game's, which the game then reads at its slot); their check: they change the add-on's output.
// Inputs (the tenth field, VertexShaderFor): a pixel shader's interpolants given their own values ("TEXCOORD2=0.5,0.5,0,1;
// ..."), where the generated ones would discard nearly every pixel (a particle's depth behind the scene's).
// Each shader: EXACT (the full set within TOLERANCE of the game's output or of its 8-bit target's clamp), accepted (R6:
// the exact set within, the full set not, a shader that adds or makes bloom: the bloom smoothing, accepted by ATN as
// intended 2026-11-16, its size reported), FAIL. Never accepted: the manifest's StockBloom "stock" (the 14th field;
// R-2337d S12), tone mappers whose Rendering Mode SDR reads the bloom with the game's own tap (Attila's t00, t09) and
// the high passes that make it with the game's own tap there (Attila's bloom00, bloom01): the full set not within is FAIL.
// The manifest's WarpGate "warp" (the 13th field; ATN's one rule, 12-04): a driver-class shader, exact on WARP at 4K
// but not on a GPU (the hardware's 8-bit filter weights against float math, a texel centre's uv rounded at 4K). WARP is
// its gate (its bars as every shader's); on a GPU its FAIL is INFO where its smoke bars hold: a finite worst (Compare's
// rules, e.g. no discard apart from the game's, no NaN or infinity of ours where the game's value is finite; a game NaN
// against a finite value of ours counts as that value), its control caught.
// Control (must fail): the game's bytes with each write to an output reading other components (x <-> y, or the next
// component) against the game's own. Report: the game's float constants (arithmetic only) x 1.02 one at a time, how many the exact set sees.
// Gamma Correction (games whose manifest line names their frame's gamma: Attila, Thrones of Britannia, Rome II, Warhammer
// I / II / III (its g_gamma_output 2.0 here, below), Troy, Pharaoh): the add-on's shader alone, in every Rendering Mode
// (the manifest's list: 0 - 3, Warhammer II / III, Troy and Pharaoh 0 - 4 with Extended) at Paper White = UI and at
// twice UI, Gamma Correction off at the Peak the tone
// mappers then take (Peak^(1 / 1.1) of Paper White) and on at Peak. Where it acts, on decoded at 2.2 must be
// Paper White x (off decoded at the frame's gamma / Paper White)^1.1 at every texel as the swap chain proxy shows it (in
// BT.2020, below 0 clipped: a colour the grade or Extended leaves outside BT.2020; GAMMA_TOLERANCE of its brightest
// channel; not where off itself jumps with its Peak 2e-6 up or down, nor near black, under 1e-4 of Paper White:
// PsychoV30's black cut-off and gamut candidates fall either side for such bits): a 2.2 display's decode of the game's
// gamma 2.0 picture, Peak landing on Peak; where that is past Peak in BT.2020 (a saturated highlight the power lifted),
// within Peak at its luminance. On's Peak^(1 / 1.1) in the shader is not off's to the bit (Troy's grade bridge: on's
// peak 1 bit above off's, D1 12-04), and off moves with such bits, from one bit to the next, not once (Troy t01's
// texel 3541198: two greens 2.5e-4 apart): each draw is checked, every texel by its measure from off itself, against
// off at one of its Peak's bits 0, +1, +2 (k, bits of the Peak in nits, printed; the first within the bar, else the
// lowest), a frame-wide constant as on's. Control (must fail): on = off (no 2.2 decode) at the scene's grey texel, its
// brightest channel.
#include <windows.h>
#include <psapi.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_tiles.hpp"
#include "test/tw_vanilla_exact/mutants.h"

using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;

#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

constexpr UINT WIDTH = tw_test::SCREEN_WIDTH;  // run.ps1's screen constants (its $screen) are these
constexpr UINT HEIGHT = tw_test::SCREEN_HEIGHT;
constexpr UINT COLUMNS = 64;    // the scene's colours across the screen
constexpr UINT ROWS = 48;       // its exposures down the screen
constexpr UINT GREY_ROW = 20;   // the scene's 0.18
constexpr UINT SAMPLES = 4;
constexpr UINT BLOOM_SCALE = 4;  // bloom textures and the full set's bright-pass targets: a quarter of the screen
constexpr UINT VERTICES = 64;    // vertex shaders' points
constexpr UINT APPEND_ELEMENTS = WIDTH * HEIGHT / 8;  // an append buffer's room (a compute shader's elements past it: FAIL)
constexpr UINT LAYERS = 8;       // pixel shaders that read their target's slice (Unreal's LUT builders): slices drawn
// A difference the game's targets can't store: under a quarter of a 10-bit code (relative above 1). Float reordering
// in the recompiled decompile stays below it; the table prints each difference, 0 bit-exact.
constexpr double TOLERANCE = 2.4e-4;
constexpr uint32_t SENTINEL = 0xC0DEDBADu;  // a target texel no draw wrote (discard)

// The add-on's settings for its Vanilla path where it has them: Rendering Mode SDR (Divinity 2: Off), every multiplier at
// the game's 1, Paper White = UI (no scale), Gamma Correction off: it is a display emulation (the TW games from Rome II
// to Pharaoh decode their gamma 2.0 frame as a 2.2 display in every mode: the Gamma Correction check).
constexpr std::pair<std::string_view, float> BASE_SETTINGS[] = {
    {"hdr", 0.f}, {"tonemap_type", 0.f}, {"peak_white_nits", 1000.f}, {"diffuse_white_nits", 203.f},
    {"graphics_white_nits", 203.f}, {"gamma_correction", 0.f}, {"swap_chain_encoding", 0.f}, {"bloom", 1.f},
    {"lensflare", 1.f}, {"lens_flare", 1.f}, {"vignette", 1.f}, {"dof", 1.f}, {"depth_of_field", 1.f}, {"uvdistort", 1.f},
    {"godrays", 1.f}, {"sun_shafts", 1.f}, {"filmgrain", 1.f}, {"film_grain", 1.f}, {"chromaticaberration", 1.f},
    {"chromatic_aberration", 1.f}, {"sharpening", 1.f}, {"exposure", 1.f}, {"highlights", 1.f}, {"shadows", 1.f},
    {"contrast", 1.f}, {"saturation", 1.f}, {"lut", 1.f}, {"ui", 1.f}, {"whiteclip", 1.f}, {"fog_strength", 1.f},
    {"someindicators", 1.f}, {"cone_response_exponent", 1.f}, {"highlight_expansion", 1.f}, {"motion_blur", 1.f},
    {"motion_blur_camera", 1.f}, {"motion_blur_object", 1.f},
};

// The Gamma Correction check's HDR modes on top: PsychoV30 / V31 / V35 at their defaults (twattila/psycho35_settings.hpp,
// Attila's ApplyHDRPreset), Extended's grading (Warhammer II, Troy, Pharaoh) at identity.
constexpr std::pair<std::string_view, float> HDR_SETTINGS[] = {
    {"purity_scale", 1.f}, {"hue_shift", 0.f}, {"v31_exposure", 1.f}, {"v31_highlights", 1.f}, {"v31_shadows", 1.f},
    {"v31_contrast", 1.f}, {"v31_highlight_contrast", 1.f}, {"v31_shadow_contrast", 1.f}, {"v31_saturation", 1.f},
    {"v31_highlight_saturation", 0.7f}, {"v31_roll_off", 1.f}, {"v31_gamut_compression", 1.f},
    {"v31_gamut_compression_mode", 1.f}, {"v31_highlight_hue_shift", 0.04f}, {"v35_exposure", 1.f}, {"v35_highlights", 1.f},
    {"v35_shadows", 1.f}, {"v35_contrast", 1.f}, {"v35_highlight_contrast", 1.f}, {"v35_shadow_contrast", 1.f},
    {"v35_saturation", 1.f}, {"v35_roll_off", 1.f}, {"v35_gamut_compression", 1.f}, {"v35_highlight_saturation", 1.f},
    {"exposure_tpm", 1.f}, {"highlights_tpm", 1.f}, {"shadows_tpm", 1.f}, {"contrast_tpm", 1.f}, {"saturation_tpm", 1.f},
};
constexpr double GAMMA_TOLERANCE = 1e-4;  // relative: the decodes' float rounding, the Peaks' last bit

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static bool layer_output = false;  // a vertex shader may write SV_RenderTargetArrayIndex (D3D11.3)

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static std::string Lower(std::string_view text) {
  std::string lower(text);
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower;
}

static bool Has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

// Fixed noise in [0, 1).
static float Noise(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du ^ (d + 1u) * 0x27D4EB2Fu;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return static_cast<float>(h >> 8) * (1.f / 16777216.f);
}

static std::array<float, 3> Hue(float hue) {
  const auto channel = [hue](float n) {
    const float k = std::fmod(n + hue * 6.f, 6.f);
    return 1.f - std::max(0.f, std::min({k, 4.f - k, 1.f}));
  };
  return {channel(5.f), channel(3.f), channel(1.f)};
}

// tw_divinity1's scene colours: grey, 48 hues, fire, orange, sky, skin, foliage, near-greys, black.
static std::array<float, 3> SceneColour(UINT column) {
  if (column == 0) return {1.f, 1.f, 1.f};
  if (column <= 48) return Hue((column - 1) / 48.f);
  constexpr std::array<std::array<float, 3>, 5> NAMED = {{{1.f, 0.4f, 0.1f}, {1.f, 0.6f, 0.2f}, {0.35f, 0.6f, 1.f}, {0.8f, 0.55f, 0.4f}, {0.2f, 0.5f, 0.1f}}};
  if (column <= 53) return NAMED[column - 49];
  if (column < 63) return {0.5f + 0.05f * (column - 54), 0.5f, 0.5f - 0.05f * (column - 54)};
  return {0.f, 0.f, 0.f};
}

// What a texture holds, by its name (volume textures: a colour LUT; VALUE: one value everywhere, the manifest's Textures).
enum class Kind { SCENE, BLOOM, FLAT, MASK, DEPTH, POINTS, CURVE, EXPOSURE, LUT, VALUE };

static Kind KindOf(std::string_view name, bool full) {
  const std::string lower = Lower(name);
  if (Has(lower, "black_and_white") || Has(lower, "black_white")) return Kind::POINTS;
  if (Has(lower, "curve")) return Kind::CURVE;
  if (Has(lower, "exposure") || Has(lower, "adapt")) return Kind::EXPOSURE;
  if (Has(lower, "bloom") || Has(lower, "glow")) return full ? Kind::BLOOM : Kind::FLAT;
  if (Has(lower, "depth") || Has(lower, "gbuffer_channel_4")) return Kind::DEPTH;
  if (Has(lower, "lummap")) return Kind::EXPOSURE;
  if (Has(lower, "hdr") || Has(lower, "frame") || Has(lower, "scene") || Has(lower, "god_ray") || Has(lower, "input") || Has(lower, "basemap")
      || Has(lower, "colour") || Has(lower, "color")) {
    return Kind::SCENE;
  }
  return Kind::MASK;
}

// One texel (x, y of a width x height texture, z its slice, face or sample), linear.
static Float4 Texel(Kind kind, UINT x, UINT y, UINT z, UINT width, UINT height) {
  switch (kind) {
    case Kind::SCENE:
    case Kind::BLOOM: {
      const UINT column = x * COLUMNS / width;
      const UINT row = y * ROWS / height;
      const auto colour = SceneColour((column + 7 * z) % COLUMNS);
      float scale = 0.18f * std::exp2((static_cast<float>(row) - GREY_ROW) * 0.4f);
      if (kind == Kind::BLOOM) scale *= 0.1f + 0.4f * Noise(x, y, z, 11);
      // Alpha: the luminance (Warscape's bright passes read the scene's as such), x 0.5 - 1.5.
      const float luminance = (0.2126f * colour[0] + 0.7152f * colour[1] + 0.0722f * colour[2]) * scale;
      return {colour[0] * scale, colour[1] * scale, colour[2] * scale, luminance * (0.5f + Noise(x, y, z, 3))};
    }
    case Kind::FLAT:
      return {0.6f, 0.45f, 0.3f, 0.5f};
    case Kind::DEPTH: {
      const float depth = 0.1f + 0.4f * (1.f + std::sin(0.11f * x + 0.07f * y + 0.3f * z));
      return {depth, depth, depth, 1.f};
    }
    case Kind::POINTS:
      return {0.035f, 2.4f, 0.5f, 1.f};
    case Kind::CURVE: {
      const float u = (x + 0.5f) / width;
      const float s = u * u * (3.f - 2.f * u);
      return {u + (s - u) * 0.6f, u + (s - u) * 0.7f, u + (s - u) * 0.8f, 1.f};
    }
    case Kind::EXPOSURE:
      return {1.25f, 0.5f, 0.75f, 0.1f};
    case Kind::LUT:
      // Near identity, slightly warm; alpha 0 as the game's SDR LUT (the Unreal and Divinity 2 add-ons tag their HDR
      // LUT's alpha 1).
      return {std::pow(x / (width - 1.f), 0.95f), y / (height - 1.f), std::pow(z / (width - 1.f), 1.05f), 0.f};
    case Kind::MASK:
    default: {
      Float4 texel = {};
      for (UINT c = 0; c < 4; ++c) {
        texel[c] = 0.5f + 0.4f * std::sin(0.37f * x + 1.1f * c + z) * std::cos(0.23f * y + 0.7f * c) + 0.05f * Noise(x, y, z, c);
      }
      return texel;
    }
  }
}

struct Shader {
  std::vector<uint8_t> code;
  ComPtr<ID3D11ShaderReflection> reflection;
  bool vertex = false;
  bool compute = false;
};

static Shader LoadShader(const std::filesystem::path& path) {
  Shader shader{.code = ReadFile(path)};
  if (shader.code.empty() || FAILED(D3DReflect(shader.code.data(), shader.code.size(), IID_PPV_ARGS(&shader.reflection)))) return {};
  D3D11_SHADER_DESC desc = {};
  shader.reflection->GetDesc(&desc);
  shader.vertex = D3D11_SHVER_GET_TYPE(desc.Version) == D3D11_SHVER_VERTEX_SHADER;
  shader.compute = D3D11_SHVER_GET_TYPE(desc.Version) == D3D11_SHVER_COMPUTE_SHADER;
  return shader;
}

static std::vector<D3D11_SHADER_INPUT_BIND_DESC> Bindings(ID3D11ShaderReflection* reflection) {
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_SHADER_INPUT_BIND_DESC> bindings(desc.BoundResources);
  for (UINT i = 0; i < desc.BoundResources; ++i) reflection->GetResourceBindingDesc(i, &bindings[i]);
  return bindings;
}

static std::vector<D3D11_SIGNATURE_PARAMETER_DESC> Signature(ID3D11ShaderReflection* reflection, bool outputs) {
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_SIGNATURE_PARAMETER_DESC> elements(outputs ? desc.OutputParameters : desc.InputParameters);
  for (UINT i = 0; i < elements.size(); ++i) {
    if (outputs) {
      reflection->GetOutputParameterDesc(i, &elements[i]);
    } else {
      reflection->GetInputParameterDesc(i, &elements[i]);
    }
  }
  return elements;
}

static bool IsConstant(D3D_SHADER_INPUT_TYPE type) { return type == D3D_SIT_CBUFFER; }
static bool IsView(D3D_SHADER_INPUT_TYPE type) {
  return type == D3D_SIT_TEXTURE || type == D3D_SIT_STRUCTURED || type == D3D_SIT_BYTEADDRESS || type == D3D_SIT_TBUFFER;
}

// A binding's register class: 0 constant buffer, 1 view, 2 sampler, 3 other (UAV).
static int SlotClass(D3D_SHADER_INPUT_TYPE type) { return IsConstant(type) ? 0 : (IsView(type) ? 1 : (type == D3D_SIT_SAMPLER ? 2 : 3)); }

// The (class, slot)s a program declares (dcl_constantbuffer, dcl_resource*, dcl_sampler): Unreal strips its shaders'
// reflection.
static std::vector<std::pair<int, UINT>> DeclaredSlots(const std::vector<uint8_t>& code) {
  const twattila::dxbc::Program program = twattila::dxbc::Read(code);
  std::vector<std::pair<int, UINT>> slots;
  if (program.tokens.empty()) return slots;
  size_t temps_at = 0;
  const size_t first = twattila::dxbc::internal::FirstInstruction(program.tokens, &temps_at);
  for (size_t at = 2; at < first;) {
    const size_t length = twattila::dxbc::Length(program.tokens, at);
    if (length == 0) break;
    const uint32_t opcode = program.tokens[at] & 0x7FF;
    const int slot_class = (opcode == 89) ? 0 : ((opcode == 88 || opcode == 161 || opcode == 162) ? 1 : (opcode == 90 ? 2 : -1));
    twattila::dxbc::Operand operand;
    if (slot_class >= 0
        && twattila::dxbc::ParseOperand(program.tokens, twattila::dxbc::internal::FirstOperand(program.tokens, at), at + length, &operand) != 0) {
      slots.emplace_back(slot_class, operand.index[0]);
    }
    at += length;
  }
  return slots;
}

// The draw's sizes: the screen the game's constants describe, the target the draw writes.
struct Frame {
  UINT screen_width = WIDTH, screen_height = HEIGHT, target_width = WIDTH, target_height = HEIGHT, samples = 1;
  bool full = false;
};

// `value`: Kind::VALUE's. Each texture made once a run (at 4K its texels take a CPU ~0.3 s; every draw of a shader binds
// the same ones).
static ComPtr<ID3D11ShaderResourceView> UploadTexture(const D3D11_SHADER_INPUT_BIND_DESC& bind, Kind kind, UINT width, UINT height,
                                                      UINT depth, std::string* note, float value = 0.f) {
  if (bind.Dimension != D3D_SRV_DIMENSION_TEXTURE1D && bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D
      && bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2DARRAY && bind.Dimension != D3D_SRV_DIMENSION_TEXTURECUBE
      && bind.Dimension != D3D_SRV_DIMENSION_TEXTURE3D) {
    *note += std::string(" unbound:") + bind.Name;
    return {};
  }
  const bool integer = bind.ReturnType == D3D_RETURN_TYPE_UINT || bind.ReturnType == D3D_RETURN_TYPE_SINT;
  const DXGI_FORMAT format = (bind.ReturnType == D3D_RETURN_TYPE_UINT)   ? DXGI_FORMAT_R32G32B32A32_UINT
                             : (bind.ReturnType == D3D_RETURN_TYPE_SINT) ? DXGI_FORMAT_R32G32B32A32_SINT
                                                                         : DXGI_FORMAT_R32G32B32A32_FLOAT;
  static std::map<std::tuple<Kind, UINT, UINT, UINT, D3D_SRV_DIMENSION, DXGI_FORMAT, float>, ComPtr<ID3D11ShaderResourceView>> made;
  const auto key = std::tuple(kind, width, height, depth, bind.Dimension, format, value);
  if (const auto found = made.find(key); found != made.end()) return found->second;
  std::vector<uint32_t> words;
  words.reserve(size_t{width} * height * depth * 4);
  for (UINT z = 0; z < depth; ++z) {
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const Float4 texel = (kind == Kind::VALUE) ? Float4{value, value, value, value} : Texel(kind, x, y, z, width, height);
        for (UINT c = 0; c < 4; ++c) words.push_back(integer ? static_cast<uint32_t>(Noise(x, y, z, c) * 256.f) : std::bit_cast<uint32_t>(texel[c]));
      }
    }
  }
  ComPtr<ID3D11ShaderResourceView> view;
  const UINT pitch = width * 16;
  switch (bind.Dimension) {
    case D3D_SRV_DIMENSION_TEXTURE1D: {
      const D3D11_TEXTURE1D_DESC desc = {width, 1, 1, format, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {words.data(), 0, 0};
      ComPtr<ID3D11Texture1D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture1D(&desc, &init, &texture)));
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
      break;
    }
    case D3D_SRV_DIMENSION_TEXTURE2D:
    case D3D_SRV_DIMENSION_TEXTURE2DARRAY:
    case D3D_SRV_DIMENSION_TEXTURECUBE: {
      const bool cube = bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE;
      const D3D11_TEXTURE2D_DESC desc = {width, height, 1, depth, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                                         cube ? static_cast<UINT>(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0u};
      std::vector<D3D11_SUBRESOURCE_DATA> init(depth);
      for (UINT z = 0; z < depth; ++z) init[z] = {words.data() + size_t{z} * width * height * 4, pitch, 0};
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, init.data(), &texture)));
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {format, D3D11_SRV_DIMENSION_TEXTURECUBE};
      view_desc.TextureCube = {0, 1};
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), cube ? &view_desc : nullptr, &view)));
      break;
    }
    case D3D_SRV_DIMENSION_TEXTURE3D: {
      const D3D11_TEXTURE3D_DESC desc = {width, height, depth, 1, format, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {words.data(), pitch, pitch * height};
      ComPtr<ID3D11Texture3D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture3D(&desc, &init, &texture)));
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
      break;
    }
    default:
      break;
  }
  made.emplace(key, view);
  return view;
}

// A multisampled texture: its samples drawn from a texture array of one slice a sample.
// Each kind made once a run, as UploadTexture's.
static ComPtr<ID3D11ShaderResourceView> MultisampledTexture(const D3D11_SHADER_INPUT_BIND_DESC& bind, Kind kind) {
  static std::map<Kind, ComPtr<ID3D11ShaderResourceView>> made;
  if (const auto found = made.find(kind); found != made.end()) return found->second;
  std::string unused;
  D3D11_SHADER_INPUT_BIND_DESC array_bind = bind;
  array_bind.Dimension = D3D_SRV_DIMENSION_TEXTURE2DARRAY;
  array_bind.ReturnType = D3D_RETURN_TYPE_FLOAT;
  const auto slices = UploadTexture(array_bind, kind, WIDTH, HEIGHT, SAMPLES, &unused);
  // 32-bit float where the device multisamples it, else 16-bit.
  UINT levels = 0;
  device->CheckMultisampleQualityLevels(DXGI_FORMAT_R32G32B32A32_FLOAT, SAMPLES, &levels);
  const DXGI_FORMAT format = (levels > 0) ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, format, {SAMPLES, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)));
  ComPtr<ID3D11RenderTargetView> target;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &target)));
  static ComPtr<ID3D11VertexShader> vertex;
  static ComPtr<ID3D11PixelShader> pixel;
  if (!pixel) {
    constexpr char VERTEX[] = "float4 main(uint id : SV_VertexID) : SV_Position { float2 uv = float2((id << 1) & 2, id & 2);"
                              " return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
    constexpr char PIXEL[] = "Texture2DArray<float4> t : register(t0);"
                             "float4 main(float4 p : SV_Position, uint s : SV_SampleIndex) : SV_Target { return t.Load(int4(p.xy, s, 0)); }";
    ComPtr<ID3DBlob> code;
    REQUIRE(SUCCEEDED(D3DCompile(VERTEX, sizeof(VERTEX) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr)));
    REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex)));
    REQUIRE(SUCCEEDED(D3DCompile(PIXEL, sizeof(PIXEL) - 1, nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &code, nullptr)));
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &pixel)));
  }
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->PSSetShader(pixel.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, slices.GetAddressOf());
  const D3D11_VIEWPORT viewport = {0.f, 0.f, WIDTH, HEIGHT, 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  made.emplace(kind, view);
  return view;
}

// The manifest's Textures entry of `name` ("<name>=<value>[,<value>...];..."): its values, none where not given.
static std::vector<float> GivenValues(std::string_view name, std::string_view textures, std::string* note) {
  const std::string entry = ";" + std::string(name) + "=";
  const size_t given = (";" + std::string(textures)).find(entry);
  if (given == std::string::npos) return {};
  const size_t start = given + entry.size() - 1;  // in `textures`
  *note += " value:" + std::string(name);
  std::vector<float> values;
  std::stringstream list(std::string(textures.substr(start, textures.find(';', start) - start)));
  for (std::string value; std::getline(list, value, ',');) values.push_back(std::stof(value));
  return values;
}

// A buffer of `values` repeated (GivenValues), else of `kind`'s texels, VERTICES elements (a byte-address buffer 4096
// bytes, an append buffer APPEND_ELEMENTS, those past VERTICES 0); an unordered-access one (a compute shader's RWStructuredBuffer, AppendStructuredBuffer, RWByteAddressBuffer)
// also bound for unordered access.
static ComPtr<ID3D11Buffer> MakeBuffer(const D3D11_SHADER_INPUT_BIND_DESC& bind, Kind kind, const std::vector<float>& values) {
  const bool raw = bind.Type == D3D_SIT_BYTEADDRESS || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS;
  const bool structured = bind.Type == D3D_SIT_STRUCTURED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_APPEND_STRUCTURED;
  const UINT stride = structured ? std::max<UINT>(bind.NumSamples, 4) : 16;
  const UINT size = raw ? 4096 : stride * ((bind.Type == D3D_SIT_UAV_APPEND_STRUCTURED) ? APPEND_ELEMENTS : VERTICES);
  std::vector<uint32_t> words(size / 4);
  for (UINT i = 0; i < std::min<size_t>(words.size(), stride * VERTICES / 4); ++i) {
    const UINT element = i * 4 / stride;
    const UINT component = i % (stride / 4);
    const float value = values.empty() ? Texel(kind, element, 0, 0, VERTICES, 1)[component % 4] : values[i % values.size()];
    words[i] = std::bit_cast<uint32_t>(value);
  }
  const bool unordered = SlotClass(bind.Type) == 3;
  D3D11_BUFFER_DESC desc = {size, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | (unordered ? D3D11_BIND_UNORDERED_ACCESS : 0u), 0, 0,
                            structured ? stride : 0};
  if (structured) desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
  if (raw) desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
  const D3D11_SUBRESOURCE_DATA init = {words.data(), 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, &buffer)));
  return buffer;
}

// `textures` (the manifest's "<name>=<value>;..."): those textures one value everywhere, at the size their kind by name
// gives; a buffer those values repeated.
static ComPtr<ID3D11ShaderResourceView> MakeView(const D3D11_SHADER_INPUT_BIND_DESC& bind, const Frame& frame, std::string_view textures,
                                                 std::string* note) {
  const Kind kind = (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D) ? Kind::LUT : KindOf(bind.Name, frame.full);
  const std::vector<float> given = GivenValues(bind.Name, textures, note);
  if (bind.Type != D3D_SIT_TEXTURE || bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
    const ComPtr<ID3D11Buffer> buffer = MakeBuffer(bind, kind, given);
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
    if ((desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS) != 0) {
      view_desc.Format = DXGI_FORMAT_R32_TYPELESS;
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
      view_desc.BufferEx = {0, desc.ByteWidth / 4, D3D11_BUFFEREX_SRV_FLAG_RAW};
    } else {
      const bool structured = desc.StructureByteStride != 0;
      view_desc.Format = structured ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32G32B32A32_FLOAT;
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
      view_desc.Buffer = {{0}, {desc.ByteWidth / (structured ? desc.StructureByteStride : 16)}};
    }
    ComPtr<ID3D11ShaderResourceView> view;
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), &view_desc, &view)));
    return view;
  }
  if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) return MultisampledTexture(bind, kind);
  // Masks and noise at the screen's size, as the scene (Rome Remastered's dither wraps its coordinates at 64: inside it).
  UINT width = WIDTH, height = HEIGHT, depth = 1;
  if (kind == Kind::POINTS || kind == Kind::EXPOSURE) width = height = 1;
  if (kind == Kind::CURVE) width = 256, height = 1;
  if (kind == Kind::BLOOM || kind == Kind::FLAT) width /= BLOOM_SCALE, height /= BLOOM_SCALE;
  if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) depth = 4;
  if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) width = height = 16, depth = 6;
  if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D) width = height = depth = 16;
  if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE1D && kind != Kind::CURVE) width = 64;
  if (!given.empty()) return UploadTexture(bind, Kind::VALUE, width, height, depth, note, given[0]);
  return UploadTexture(bind, kind, width, height, depth, note);
}

// A constant by its name: the screen and target sizes, the game's gamma 2.0, a near-identity colour matrix, sane
// auto exposure points; nullopt: noise (floats) or 1 (integers).
static std::optional<std::vector<float>> Override(std::string_view name, const Frame& frame) {
  const auto size = [](float w, float h) { return std::vector<float>{w, h, 1.f / w, 1.f / h}; };
  const float sw = static_cast<float>(frame.screen_width), sh = static_cast<float>(frame.screen_height);
  const float tw = static_cast<float>(frame.target_width), th = static_cast<float>(frame.target_height);
  if (name == "g_screen_size" || name == "screen_size" || name == "g_viewport_dimensions") return size(sw, sh);
  if (name == "g_render_target_dimensions") return size(tw, th);
  if (name == "g_render_target_recip_size") return std::vector<float>{1.f / tw, 1.f / th};
  if (name == "g_viewport_origin" || name == "g_vpos_texel_offset") return std::vector<float>{0.f, 0.f, 0.f, 0.f};
  if (name == "g_viewport_offset_scale") return std::vector<float>{0.f, 0.f, 1.f, 1.f};  // the whole screen (offset, scale)
  if (name == "g_num_of_samples") return std::vector<float>{static_cast<float>(frame.samples)};
  if (name == "g_supersampling") return std::vector<float>{1.f};
  // At any other scale the mirror pass takes a texel for one whole pixel, on purpose (f27bdc711): tw_reflect_blur's and tw_thrones_ssr's.
  if (name == "g_buffers_scale") return std::vector<float>{1.f};
  if (name == "g_gamma_output") return std::vector<float>{2.f};
  if (name == "g_inv_gamma_output") return std::vector<float>{0.5f};
  if (name == "g_brightness") return std::vector<float>{1.f};  // menu Brightness 10, the default
  if (name == "g_hdr_display") return std::vector<float>{0.f};  // the game's own HDR output off (Shogun 2)
  if (name == "overscan") return std::vector<float>{1.f, 1.f, 1.f, 1.f};  // Warhammer III's render scale: 100%
  if (name == "colour_matrix") {
    return std::vector<float>{1.04f, -0.03f, 0.01f, 0.01f, 0.02f, 0.98f, -0.02f, 0.005f, -0.01f, 0.02f, 1.03f, -0.004f, 0.f, 0.f, 0.f, 1.f};
  }
  if (Has(name, "time")) return std::vector<float>{3.25f};
  if (name == "g_luma_black_point" || name == "g_black_point") return std::vector<float>{0.035f};
  if (name == "g_luma_white_point" || name == "g_white_point") return std::vector<float>{2.4f};
  if (name == "g_log_Y_black_point") return std::vector<float>{std::log(0.035f)};
  if (name == "g_log_Y_white_point") return std::vector<float>{std::log(2.4f)};
  if (name == "g_whiteout_start") return std::vector<float>{1.5f};
  if (name == "g_whiteout_end") return std::vector<float>{4.f};
  // Shogun 2's tone map (data.pack's TONE_MAPPING) and its colour grading near neutral.
  if (name == "g_tone_mapping_film_slope") return std::vector<float>{0.88f};
  if (name == "g_tone_mapping_film_toe") return std::vector<float>{0.5f};
  if (name == "g_tone_mapping_film_shoulder") return std::vector<float>{0.135f};
  if (name == "g_tone_mapping_film_black_clip") return std::vector<float>{0.f};
  if (name == "g_tone_mapping_film_white_clip") return std::vector<float>{0.04f};
  if (name == "g_tone_mapping_brightness" || name == "g_tone_mapping_brightness_fade") return std::vector<float>{1.1f};
  if (name == "cg_color_temp") return std::vector<float>{6200.f};
  if (name.starts_with("cg_") && (name.ends_with("_saturation") || name.ends_with("_contrast") || name.ends_with("_gamma") || name.ends_with("_gain"))) {
    return std::vector<float>{1.03f, 0.98f, 1.01f, 1.02f};
  }
  if (name.starts_with("cg_") && name.ends_with("_offset")) return std::vector<float>{0.004f, -0.002f, 0.003f, 0.f};
  if (name == "cg_shadows_max") return std::vector<float>{0.09f};
  if (name == "cg_mids_max") return std::vector<float>{0.5f};
  if (name == "cg_highlights_max") return std::vector<float>{0.5f};
  return std::nullopt;
}

static ComPtr<ID3D11Buffer> ConstantBuffer(const std::vector<uint32_t>& words) {
  const D3D11_BUFFER_DESC desc = {static_cast<UINT>((words.size() * 4 + 15) / 16 * 16), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  std::vector<uint32_t> padded(desc.ByteWidth / 4);
  std::copy(words.begin(), words.end(), padded.begin());
  const D3D11_SUBRESOURCE_DATA init = {padded.data(), 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, &buffer)));
  return buffer;
}

// The game's constant buffer: fixed noise (0.25 - 0.75), integers 1, debug / editor / disable switches 0, Override, then
// the manifest's registers for buffers without names ("cb0[1]=2.2,1,1,0.1;...", u: an integer; Feral's Rome Remastered).
static std::vector<uint32_t> GameConstants(ID3D11ShaderReflection* reflection, const char* name, UINT slot, const Frame& frame,
                                           std::string_view registers) {
  ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(name);
  D3D11_SHADER_BUFFER_DESC desc = {};
  if (FAILED(buffer->GetDesc(&desc))) return {};
  std::vector<uint32_t> words(desc.Size / 4);
  for (UINT i = 0; i < words.size(); ++i) words[i] = std::bit_cast<uint32_t>(0.25f + 0.5f * Noise(slot, i, 7, 0));
  for (UINT v = 0; v < desc.Variables; ++v) {
    ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(v);
    D3D11_SHADER_VARIABLE_DESC variable_desc = {};
    D3D11_SHADER_TYPE_DESC type_desc = {};
    variable->GetDesc(&variable_desc);
    variable->GetType()->GetDesc(&type_desc);
    const UINT first = variable_desc.StartOffset / 4;
    const UINT count = std::min<UINT>(variable_desc.Size / 4, static_cast<UINT>(words.size()) - first);
    const bool integer = type_desc.Type == D3D_SVT_INT || type_desc.Type == D3D_SVT_UINT || type_desc.Type == D3D_SVT_BOOL;
    const std::string lower = Lower(variable_desc.Name);
    const bool off = Has(lower, "debug") || Has(lower, "editor") || Has(lower, "disable");
    const auto values = Override(variable_desc.Name, frame);
    for (UINT i = 0; i < count; ++i) {
      if (off) {
        words[first + i] = 0;
      } else if (values && i < values->size()) {
        words[first + i] = integer ? static_cast<uint32_t>((*values)[i]) : std::bit_cast<uint32_t>((*values)[i]);
      } else if (integer) {
        words[first + i] = 1;
      }
    }
  }
  std::stringstream entries{std::string(registers)};
  std::string entry;
  while (std::getline(entries, entry, ';')) {
    const size_t open = entry.find('[');
    const size_t equals = entry.find("]=");
    if (open == std::string::npos || equals == std::string::npos || entry.substr(0, open) != name) continue;
    size_t at = std::stoul(entry.substr(open + 1, equals - open - 1)) * 4;
    std::stringstream values(entry.substr(equals + 2));
    std::string value;
    for (; std::getline(values, value, ',') && at < words.size(); ++at) {
      words[at] = (value[0] == 'u') ? static_cast<uint32_t>(std::stoul(value.substr(1))) : std::bit_cast<uint32_t>(std::stof(value));
    }
  }
  return words;
}

using Settings = std::vector<std::pair<std::string, float>>;

// The add-on's shader_injection: every member by name from `settings`, the rest 0.
static std::vector<uint32_t> InjectionConstants(ID3D11ShaderReflection* reflection, const char* name, const Settings& settings) {
  ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(name);
  D3D11_SHADER_BUFFER_DESC desc = {};
  if (FAILED(buffer->GetDesc(&desc)) || desc.Variables == 0) return {};
  std::vector<uint32_t> words(desc.Size / 4);
  ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(0);
  D3D11_SHADER_VARIABLE_DESC variable_desc = {};
  variable->GetDesc(&variable_desc);
  ID3D11ShaderReflectionType* type = variable->GetType();
  D3D11_SHADER_TYPE_DESC type_desc = {};
  type->GetDesc(&type_desc);
  for (UINT m = 0; m < type_desc.Members; ++m) {
    D3D11_SHADER_TYPE_DESC member = {};
    type->GetMemberTypeByIndex(m)->GetDesc(&member);
    const std::string_view member_name = type->GetMemberTypeName(m);
    for (const auto& [key, value] : settings) {
      const UINT at = (variable_desc.StartOffset + member.Offset) / 4;
      if (key == member_name && at < words.size()) words[at] = std::bit_cast<uint32_t>(value);
    }
  }
  return words;
}

// Everything one draw binds, for both shaders alike.
struct Setup {
  Frame frame;
  std::vector<std::pair<UINT, ComPtr<ID3D11ShaderResourceView>>> views;
  std::vector<std::pair<UINT, ComPtr<ID3D11Buffer>>> constants;
  std::vector<std::pair<UINT, ComPtr<ID3D11SamplerState>>> samplers;
  std::vector<std::pair<UINT, ComPtr<ID3D11Texture2D>>> uavs;  // RWTexture2D's texels before the draw (a copy each draw)
  // A compute shader's buffer UAVs before the dispatch (a copy each dispatch): RWStructuredBuffer, AppendStructuredBuffer,
  // RWByteAddressBuffer.
  struct BufferUav {
    UINT slot = 0;
    ComPtr<ID3D11Buffer> contents;
    bool append = false;  // its count from 0, its elements in the threads' order: compared sorted (DrawCompute)
  };
  std::vector<BufferUav> buffer_uavs;
  std::string note;
  bool bloom = false;  // a texture of the bloom (or glow) bound
};

static Setup MakeSetup(const Shader& game, const Shader& addon, const Settings& settings, std::string_view registers,
                       std::string_view textures, bool full, bool bright_pass) {
  Setup setup;
  setup.frame.full = full;
  // The game's bindings: its reflection's, else the add-on's at the slots the game's program declares (with that
  // reflection's names and layouts).
  std::vector<std::pair<D3D11_SHADER_INPUT_BIND_DESC, ID3D11ShaderReflection*>> game_bindings;
  for (const auto& bind : Bindings(game.reflection.Get())) game_bindings.emplace_back(bind, game.reflection.Get());
  if (game_bindings.empty()) {
    const auto declared = DeclaredSlots(game.code);
    for (const auto& bind : Bindings(addon.reflection.Get())) {
      if (std::find(declared.begin(), declared.end(), std::pair(SlotClass(bind.Type), bind.BindPoint)) != declared.end()) {
        game_bindings.emplace_back(bind, addon.reflection.Get());
      }
    }
  }
  for (const auto& [bind, unused] : game_bindings) {
    if (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) setup.frame.samples = SAMPLES;
    if (IsView(bind.Type) && KindOf(bind.Name, true) == Kind::BLOOM) setup.bloom = true;
  }
  if (bright_pass && full) setup.frame.target_width = WIDTH / BLOOM_SCALE, setup.frame.target_height = HEIGHT / BLOOM_SCALE;
  for (const auto& [bind, reflection] : game_bindings) {
    for (UINT slot = bind.BindPoint; slot < bind.BindPoint + std::max<UINT>(bind.BindCount, 1); ++slot) {
      if (IsConstant(bind.Type)) {
        setup.constants.emplace_back(slot, ConstantBuffer(GameConstants(reflection, bind.Name, slot, setup.frame, registers)));
      } else if (IsView(bind.Type)) {
        setup.views.emplace_back(slot, MakeView(bind, setup.frame, textures, &setup.note));
      } else if (bind.Type == D3D_SIT_SAMPLER) {
        const bool compare = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
        const bool point = Has(Lower(bind.Name), "point");
        const D3D11_FILTER filter = compare ? (point ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR)
                                            : (point ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR);
        const D3D11_SAMPLER_DESC desc = {filter, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1,
                                         compare ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_NEVER, {}, 0, D3D11_FLOAT32_MAX};
        ComPtr<ID3D11SamplerState> sampler;
        REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, &sampler)));
        setup.samplers.emplace_back(slot, sampler);
      } else if (bind.Type == D3D_SIT_UAV_RWTYPED && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D) {
        // A RWTexture2D (R-210: Pharaoh's DOF composite reads the frame there and writes it back; R-775: a compute shader's
        // outputs): its texels by its name as a texture's, each draw on a copy, that copy one of the draw's outputs.
        REQUIRE(bind.ReturnType == D3D_RETURN_TYPE_FLOAT);  // UnorderedViews' view and Compare: float values
        D3D11_SHADER_INPUT_BIND_DESC texture_bind = bind;
        texture_bind.Type = D3D_SIT_TEXTURE;
        ComPtr<ID3D11Resource> texels;
        MakeView(texture_bind, setup.frame, textures, &setup.note)->GetResource(&texels);
        ComPtr<ID3D11Texture2D> texture;
        REQUIRE(SUCCEEDED(texels.As(&texture)));
        setup.uavs.emplace_back(slot, texture);
      } else if (game.compute
                 && (bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_APPEND_STRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS)) {
        // R-775: its contents by its name (the manifest's Textures values repeated, else MakeBuffer's texels).
        setup.buffer_uavs.push_back({.slot = slot,
                                     .contents = MakeBuffer(bind, KindOf(bind.Name, full), GivenValues(bind.Name, textures, &setup.note)),
                                     .append = bind.Type == D3D_SIT_UAV_APPEND_STRUCTURED});
      } else {
        setup.note += std::string(" unbound:") + bind.Name;
      }
    }
  }
  // The add-on's own: shader_injection; the rest (render scale, debug views) unbound as with those features off.
  for (const auto& bind : Bindings(addon.reflection.Get())) {
    const bool shared = std::any_of(game_bindings.begin(), game_bindings.end(), [&](const auto& other) {
      return other.first.BindPoint == bind.BindPoint && SlotClass(other.first.Type) == SlotClass(bind.Type);
    });
    if (shared) continue;
    if (IsConstant(bind.Type) && std::string_view(bind.Name) == "shader_injection") {
      std::vector<std::pair<std::string, float>> all;
      for (const auto& [key, value] : BASE_SETTINGS) all.emplace_back(std::string(key), value);
      all.insert(all.end(), settings.begin(), settings.end());  // later entries win (InjectionConstants writes in order)
      setup.constants.emplace_back(bind.BindPoint, ConstantBuffer(InjectionConstants(addon.reflection.Get(), bind.Name, all)));
    } else if (std::string_view(bind.Name) != "render_scale") {
      setup.note += std::string(" addon-only:") + bind.Name;
    }
  }
  return setup;
}

// The manifest's binds ("t120=1;t41>t5"), for an add-on input the game has none of: `t<slot>=<value>` a WIDTH x HEIGHT
// float texture of that value at the add-on's slot (a switch); `t<addon>>t<game>` one of BIND_VALUE at the add-on's slot
// and in the game's slot's place, so the add-on's read in place of the game's input is checked against the game reading
// the same. Uniform: the interpolants here are not texel centres (VertexShaderFor), so a varied texture would compare
// an add-on's Load with the game's filtered Sample; the scene's own input there is varied, so the bind still acts.
// The scene ramp at alpha 1 in the game's and the add-on's slot both, for an input whose name gives a 0 - 1 mask:
// `t<slot>~sdr` clipped to 0 - 1, as an 8-bit target holds it (Warhammer II's FXAA: the add-on writes alpha 1, the game
// its input's); `t<slot>~scene_inf` unclipped (its bright rows past 2) with its last texel's rgb +infinity, for a pass
// that guards non-finite values (Divinity 2's autoexposure00: the control's swap lands on that guard); `t<slot>~srgb`
// clipped, sRGB-encoded to 8 bits, the game's slot an sRGB view of it (the hardware decodes), the add-on's the same
// codes / 255 in a float texture (the FP16 clone of an upgraded sRGB target holds the encoded values; the add-on
// decodes by hand: Ryse's TAA and upscale).
constexpr float BIND_VALUE = 0.37f;
struct Binds {
  std::vector<std::pair<UINT, ComPtr<ID3D11ShaderResourceView>>> addon;  // added to the add-on's bindings
  std::vector<std::pair<UINT, ComPtr<ID3D11ShaderResourceView>>> game;   // in place of the game's at these slots
};

// A WIDTH x HEIGHT texture of `texels` (texel_bytes each).
static ComPtr<ID3D11ShaderResourceView> BindTexture(DXGI_FORMAT format, const void* texels, UINT texel_bytes) {
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels, WIDTH * texel_bytes, 0};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &init, &texture)));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

static Binds MakeBinds(const std::string& text) {
  Binds binds;
  std::stringstream entries(text);
  for (std::string entry; std::getline(entries, entry, ';');) {
    if (entry.size() < 3 || entry[0] != 't') continue;
    const size_t alias = entry.find(">t");
    const size_t equals = entry.find('=');
    const size_t tilde = entry.find('~');
    if (tilde != std::string::npos) {
      const bool srgb = entry.ends_with("~srgb");
      const bool unclipped = entry.ends_with("~scene_inf");
      std::vector<float> texels;
      std::vector<uint8_t> codes;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const Float4 texel = Texel(Kind::SCENE, x, y, 0, WIDTH, HEIGHT);
          for (UINT c = 0; c < 4; ++c) {
            float value = (c == 3) ? 1.f : (unclipped ? texel[c] : std::clamp(texel[c], 0.f, 1.f));
            if (srgb) {
              const float encoded = (value <= 0.0031308f) ? 12.92f * value : 1.055f * std::pow(value, 1.f / 2.4f) - 0.055f;
              codes.push_back(static_cast<uint8_t>(std::lround(encoded * 255.f)));
              value = codes.back() / 255.f;
            }
            texels.push_back(value);
          }
        }
      }
      if (unclipped) std::fill(texels.end() - 4, texels.end() - 1, INFINITY);
      const auto view = BindTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data(), 16);
      const UINT slot = static_cast<UINT>(std::stoul(entry.substr(1, tilde - 1)));
      binds.addon.emplace_back(slot, view);
      binds.game.emplace_back(slot, srgb ? BindTexture(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, codes.data(), 4) : view);
    } else if (alias != std::string::npos) {
      const std::vector<float> texels(size_t{WIDTH} * HEIGHT * 4, BIND_VALUE);
      const auto view = BindTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data(), 16);
      binds.addon.emplace_back(static_cast<UINT>(std::stoul(entry.substr(1, alias - 1))), view);
      binds.game.emplace_back(static_cast<UINT>(std::stoul(entry.substr(alias + 2))), view);
    } else if (equals != std::string::npos) {
      const std::vector<float> texels(size_t{WIDTH} * HEIGHT * 4, std::stof(entry.substr(equals + 1)));
      binds.addon.emplace_back(static_cast<UINT>(std::stoul(entry.substr(1, equals - 1))), BindTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data(), 16));
    }
  }
  return binds;
}

// `setup` with the binds' textures: the add-on's added, the game's in place of its own at those slots.
static Setup WithBinds(Setup setup, const Binds& binds, bool for_game) {
  if (for_game) {
    for (const auto& [slot, view] : binds.game) {
      for (auto& [bound_slot, bound] : setup.views) {
        if (bound_slot == slot) bound = view;
      }
    }
  } else {
    setup.views.insert(setup.views.end(), binds.addon.begin(), binds.addon.end());
  }
  return setup;
}

enum class Stage { VERTEX, PIXEL, COMPUTE };

static void Bind(const Setup& setup, Stage stage) {
  for (const auto& [slot, view] : setup.views) {
    switch (stage) {
      case Stage::VERTEX:  context->VSSetShaderResources(slot, 1, view.GetAddressOf()); break;
      case Stage::PIXEL:   context->PSSetShaderResources(slot, 1, view.GetAddressOf()); break;
      case Stage::COMPUTE: context->CSSetShaderResources(slot, 1, view.GetAddressOf()); break;
    }
  }
  for (const auto& [slot, buffer] : setup.constants) {
    switch (stage) {
      case Stage::VERTEX:  context->VSSetConstantBuffers(slot, 1, buffer.GetAddressOf()); break;
      case Stage::PIXEL:   context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf()); break;
      case Stage::COMPUTE: context->CSSetConstantBuffers(slot, 1, buffer.GetAddressOf()); break;
    }
  }
  for (const auto& [slot, sampler] : setup.samplers) {
    switch (stage) {
      case Stage::VERTEX:  context->VSSetSamplers(slot, 1, sampler.GetAddressOf()); break;
      case Stage::PIXEL:   context->PSSetSamplers(slot, 1, sampler.GetAddressOf()); break;
      case Stage::COMPUTE: context->CSSetSamplers(slot, 1, sampler.GetAddressOf()); break;
    }
  }
}

// LAYERS slices where the pixel shader reads its target's slice and the device lets a vertex shader write it, else 1.
static UINT Layers(ID3D11ShaderReflection* pixel) {
  const auto inputs = Signature(pixel, false);
  const bool layered = std::any_of(inputs.begin(), inputs.end(), [](const auto& e) { return e.SystemValueType == D3D_NAME_RENDER_TARGET_ARRAY_INDEX; });
  return (layered && layer_output) ? LAYERS : 1;
}

// A vertex shader whose outputs are `pixel`'s inputs (same order, so the same registers): the full-screen triangle's
// position, the instance as the target's slice, every other input a linear function of the screen's uv (integers
// constant). `screen_uv` (the manifest's screen_uv=1: a full-screen pass whose texcoord addresses the screen, as its
// game's vertex shader gives it at 100%): the first float input the screen's uv itself. `inputs` (the manifest's
// "<semantic><index>=x,y,z,w;..."): those float inputs constant at those values.
static ComPtr<ID3D11VertexShader> VertexShaderFor(ID3D11ShaderReflection* pixel, bool screen_uv, const std::string& inputs) {
  auto elements = Signature(pixel, false);
  std::sort(elements.begin(), elements.end(), [](const auto& a, const auto& b) {
    return std::pair(a.Register, std::countr_zero(static_cast<unsigned>(a.Mask))) < std::pair(b.Register, std::countr_zero(static_cast<unsigned>(b.Mask)));
  });
  std::string fields;
  std::string writes;
  bool position = false;
  UINT last_register = ~0u;
  UINT next_component = 0;
  for (UINT k = 0; k < elements.size(); ++k) {
    const auto& element = elements[k];
    const std::string field = "f" + std::to_string(k);
    if (element.SystemValueType == D3D_NAME_POSITION) {
      fields += "float4 " + field + " : SV_Position; ";
      writes += "o." + field + " = position; ";
      position = true;
      continue;
    }
    if (element.SystemValueType == D3D_NAME_RENDER_TARGET_ARRAY_INDEX && Layers(pixel) > 1) {
      fields += "uint " + field + " : SV_RenderTargetArrayIndex; ";
      writes += "o." + field + " = instance; ";
      continue;
    }
    if (element.SystemValueType != D3D_NAME_UNDEFINED) continue;  // the rasterizer's (front face, sample index)
    if (element.Register != last_register) next_component = 0, last_register = element.Register;
    const UINT last = 31 - std::countl_zero(static_cast<unsigned>(element.Mask));
    const UINT width = last + 1 - next_component;
    next_component = last + 1;
    const std::string base = (element.ComponentType == D3D_REGISTER_COMPONENT_UINT32)   ? "uint"
                             : (element.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? "int"
                                                                                        : "float";
    const std::string type = base + (width > 1 ? std::to_string(width) : "");
    const std::string swizzle = std::string(".xyzw").substr(0, width + 1);
    const std::string semantic = element.SemanticName + std::to_string(element.SemanticIndex);
    fields += type + " " + field + " : " + semantic + "; ";
    const size_t given = (";" + inputs).find(";" + semantic + "=");
    if (base == "float" && given != std::string::npos) {
      const size_t start = given + semantic.size() + 1;
      writes += "o." + field + " = float4(" + inputs.substr(start, inputs.find(';', start) - start) + ")" + swizzle + "; ";
    } else if (base == "float" && screen_uv) {
      writes += "o." + field + " = float4(uv, 0, 1)" + swizzle + "; ";
      screen_uv = false;
    } else if (base == "float") {
      writes += "o." + field + " = (float4(uv, 1 - 0.5 * uv.x, 0.25 + 0.5 * uv.y) * " + std::to_string(0.9 + 0.1 * k) + " + "
                + std::to_string(0.03 * k) + ")" + swizzle + "; ";
    } else {
      writes += "o." + field + " = " + base + "4(" + std::to_string(k + 1) + ", 2, 3, 0)" + swizzle + "; ";
    }
  }
  if (!position) fields += "float4 position : SV_Position; ", writes += "o.position = position; ";
  const std::string source = "struct O { " + fields + "}; O main(uint id : SV_VertexID, uint instance : SV_InstanceID) { float2 uv = float2((id << 1) & 2, id & 2);"
                             " float4 position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); O o; " + writes + "return o; }";
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, &errors))) {
    std::printf("vertex shader for the inputs failed: %s\n%s\n", source.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return {};
  }
  ComPtr<ID3D11VertexShader> shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)));
  return shader;
}

// A draw's outputs on the GPU: every target (its slices) or the stream output's values (one row of texels, 4 values
// each), as R32G32B32A32 bits; each a float unless `integer`.
struct Output {
  std::vector<ComPtr<ID3D11Texture2D>> targets;
  std::vector<bool> integer;
  std::vector<UINT> appended;  // each append buffer's count (CopyStructureCount)
};

constexpr DXGI_FORMAT OUTPUT_FORMAT = DXGI_FORMAT_R32G32B32A32_TYPELESS;  // read as its bits (UINT) by Compare

// A target's texels, every slice (the Gamma Correction check, --dump).
static std::vector<uint32_t> ReadBack(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const UINT slices = desc.ArraySize;
  const size_t row_words = size_t{desc.Width} * 4;
  desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ, desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), texture);
  std::vector<uint32_t> words(row_words * desc.Height * slices);
  for (UINT slice = 0; slice < slices; ++slice) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), slice, D3D11_MAP_READ, 0, &mapped)));
    for (UINT row = 0; row < desc.Height; ++row) {
      std::memcpy(words.data() + row_words * (size_t{desc.Height} * slice + row),
                  static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, row_words * 4);
    }
    context->Unmap(staging.Get(), slice);
  }
  return words;
}

// A buffer's values as texels of 4 (the last one's missing values 0 in every draw alike) in rows of D3D11's widest
// texture, for Compare; of an
// append buffer only its first `appended` elements, sorted by their words (the threads' order is not the shader's).
static ComPtr<ID3D11Texture2D> BufferTexels(ID3D11Buffer* buffer, std::optional<UINT> appended = std::nullopt) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const D3D11_BUFFER_DESC staging_desc = {desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<uint32_t> words((desc.ByteWidth / 4 + 3) / 4 * 4);
  std::memcpy(words.data(), mapped.pData, desc.ByteWidth / 4 * 4);
  context->Unmap(staging.Get(), 0);
  if (appended) {
    const size_t record = desc.StructureByteStride / 4;
    std::vector<size_t> order(std::min<size_t>(*appended, desc.ByteWidth / desc.StructureByteStride));
    for (size_t i = 0; i < order.size(); ++i) order[i] = i * record;
    std::ranges::sort(order, [&](size_t a, size_t b) {
      return std::lexicographical_compare(words.begin() + a, words.begin() + a + record, words.begin() + b, words.begin() + b + record);
    });
    std::vector<uint32_t> sorted;
    for (const size_t first : order) sorted.insert(sorted.end(), words.begin() + first, words.begin() + first + record);
    sorted.resize(std::max<size_t>((sorted.size() + 3) / 4 * 4, 4));
    words = std::move(sorted);
  }
  const UINT width = std::min<UINT>(static_cast<UINT>(words.size() / 4), D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);
  const UINT height = static_cast<UINT>((words.size() / 4 + width - 1) / width);
  words.resize(size_t{width} * height * 4);
  const D3D11_TEXTURE2D_DESC texels_desc = {width, height, 1, 1, OUTPUT_FORMAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA texels_init = {words.data(), width * 16, 0};
  ComPtr<ID3D11Texture2D> texels;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&texels_desc, &texels_init, &texels)));
  return texels;
}

// A draw's unordered-access views from `first_slot` (D3D11: a pixel shader's start past its render targets), each a
// copy of the setup's: every RWTexture2D one of the draw's outputs (added to `output` here), every buffer one after
// the draw (`buffers`, BufferTexels; a byte-address one's words integers), an append buffer from count 0 (`appends`).
struct UnorderedViews {
  std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> views = {};
  std::array<UINT, D3D11_1_UAV_SLOT_COUNT> counts = {};  // the append buffers' initial counts (0), the rest ignored
  std::vector<ComPtr<ID3D11UnorderedAccessView>> kept;
  std::vector<std::pair<ComPtr<ID3D11Buffer>, bool>> buffers;  // with integer
  std::vector<std::pair<ComPtr<ID3D11Buffer>, ID3D11UnorderedAccessView*>> appends;  // the view one of `kept`
  UINT end = 0;  // past the last slot
};

static UnorderedViews MakeUnorderedViews(const Setup& setup, UINT first_slot, Output* output) {
  UnorderedViews unordered;
  const auto keep = [&](UINT slot, ID3D11Resource* resource, const D3D11_UNORDERED_ACCESS_VIEW_DESC& view_desc) {
    REQUIRE(slot >= first_slot && slot < unordered.views.size());
    ComPtr<ID3D11UnorderedAccessView> view;
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(resource, &view_desc, &view)));
    unordered.views[slot] = view.Get();
    unordered.end = std::max(unordered.end, slot + 1);
    unordered.kept.push_back(view);
  };
  for (const auto& [slot, texels] : setup.uavs) {
    D3D11_TEXTURE2D_DESC desc = {};
    texels->GetDesc(&desc);
    desc.Format = OUTPUT_FORMAT;
    desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)));
    context->CopyResource(texture.Get(), texels.Get());
    keep(slot, texture.Get(), {DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_UAV_DIMENSION_TEXTURE2D});
    output->targets.push_back(texture);
    output->integer.push_back(false);
  }
  for (const Setup::BufferUav& uav : setup.buffer_uavs) {
    D3D11_BUFFER_DESC desc = {};
    uav.contents->GetDesc(&desc);
    ComPtr<ID3D11Buffer> buffer;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &buffer)));
    context->CopyResource(buffer.Get(), uav.contents.Get());
    const bool raw = (desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS) != 0;
    D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN, D3D11_UAV_DIMENSION_BUFFER};
    view_desc.Buffer = {0, raw ? desc.ByteWidth / 4 : desc.ByteWidth / desc.StructureByteStride,
                        raw ? static_cast<UINT>(D3D11_BUFFER_UAV_FLAG_RAW) : (uav.append ? static_cast<UINT>(D3D11_BUFFER_UAV_FLAG_APPEND) : 0u)};
    keep(uav.slot, buffer.Get(), view_desc);
    if (uav.append) {
      unordered.appends.emplace_back(buffer, unordered.kept.back().Get());
    } else {
      unordered.buffers.emplace_back(buffer, raw);
    }
  }
  return unordered;
}

static Output DrawPixel(ID3D11PixelShader* pixel, ID3D11ShaderReflection* game, ID3D11VertexShader* vertex, const Setup& setup) {
  // The outputs (4K targets, readback copies) released since the last draw go now: D3D11 destroys an object only past
  // ClearState and Flush (14:32: ~40 GB of private bytes without it).
  context->ClearState();
  context->Flush();
  Output output;
  std::array<ID3D11RenderTargetView*, 8> views = {};
  std::vector<ComPtr<ID3D11RenderTargetView>> keep;
  UINT count = 0;
  for (const auto& element : Signature(game, true)) {
    if (element.SystemValueType != D3D_NAME_TARGET || element.SemanticIndex >= 8) continue;
    const bool integer = element.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32;
    const DXGI_FORMAT format = (element.ComponentType == D3D_REGISTER_COMPONENT_UINT32)   ? DXGI_FORMAT_R32G32B32A32_UINT
                               : (element.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? DXGI_FORMAT_R32G32B32A32_SINT
                                                                                          : DXGI_FORMAT_R32G32B32A32_FLOAT;
    const D3D11_TEXTURE2D_DESC desc = {setup.frame.target_width, setup.frame.target_height, 1, Layers(game), OUTPUT_FORMAT, {1, 0},
                                       D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)));
    D3D11_RENDER_TARGET_VIEW_DESC view_desc = {format, D3D11_RTV_DIMENSION_TEXTURE2DARRAY};
    view_desc.Texture2DArray = {0, 0, desc.ArraySize};
    ComPtr<ID3D11RenderTargetView> view;
    REQUIRE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), &view_desc, &view)));
    // Float targets start at SENTINEL's bits (a discarded pixel keeps them), integer ones at 0.
    const float clear = integer ? 0.f : std::bit_cast<float>(SENTINEL);
    const std::array<float, 4> colour = {clear, clear, clear, clear};
    context->ClearRenderTargetView(view.Get(), colour.data());
    views[element.SemanticIndex] = view.Get();
    count = std::max(count, element.SemanticIndex + 1);
    output.targets.push_back(texture);
    keep.push_back(view);
    output.integer.push_back(integer);
  }
  // The RWTexture2Ds after the targets (D3D11: UAV slots start past the render targets').
  const UnorderedViews unordered = MakeUnorderedViews(setup, count, &output);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex, nullptr, 0);
  context->PSSetShader(pixel, nullptr, 0);
  Bind(setup, Stage::PIXEL);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(setup.frame.target_width), static_cast<float>(setup.frame.target_height), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  if (unordered.end == 0) {
    context->OMSetRenderTargets(count, views.data(), nullptr);
  } else {
    context->OMSetRenderTargetsAndUnorderedAccessViews(count, views.data(), nullptr, count, unordered.end - count,
                                                       unordered.views.data() + count, nullptr);
  }
  context->DrawInstanced(3, Layers(game), 0, 0);
  context->ClearState();
  return output;
}

// Compute shaders (R-775): one thread a target texel, as the game's dispatch over its screen (Shogun 2's dofcoc), its
// outputs every RWTexture2D and buffer it writes (MakeUnorderedViews).
static Output DrawCompute(ID3D11ComputeShader* compute, ID3D11ShaderReflection* game, const Setup& setup) {
  // The outputs released since the last dispatch go now (DrawPixel's).
  context->ClearState();
  context->Flush();
  Output output;
  const UnorderedViews unordered = MakeUnorderedViews(setup, 0, &output);
  context->CSSetShader(compute, nullptr, 0);
  Bind(setup, Stage::COMPUTE);
  context->CSSetUnorderedAccessViews(0, unordered.end, unordered.views.data(), unordered.counts.data());
  UINT group_x = 1, group_y = 1, group_z = 1;
  game->GetThreadGroupSize(&group_x, &group_y, &group_z);
  context->Dispatch((setup.frame.target_width + group_x - 1) / group_x, (setup.frame.target_height + group_y - 1) / group_y, 1);
  context->ClearState();
  for (const auto& [buffer, integer] : unordered.buffers) {
    output.targets.push_back(BufferTexels(buffer.Get()));
    output.integer.push_back(integer);
  }
  // An append buffer: its count, its elements as a multiset (BufferTexels sorts them).
  for (const auto& [buffer, view] : unordered.appends) {
    const D3D11_BUFFER_DESC count_desc = {16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    ComPtr<ID3D11Buffer> count;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&count_desc, nullptr, &count)));
    context->CopyStructureCount(count.Get(), 0, view);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(count.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    output.appended.push_back(*static_cast<const UINT*>(mapped.pData));
    context->Unmap(count.Get(), 0);
    output.targets.push_back(BufferTexels(buffer.Get(), output.appended.back()));
    output.integer.push_back(false);
  }
  return output;
}

// Vertex shaders: VERTICES points of fixed noise through stream output, every output of the game's signature.
static Output DrawVertex(const std::vector<uint8_t>& code, const Shader& game, const Setup& setup) {
  // The outputs released since the last draw go now: D3D11 destroys an object only past
  // ClearState and Flush (14:32: ~40 GB of private bytes without it).
  context->ClearState();
  context->Flush();
  ComPtr<ID3D11VertexShader> vertex;
  if (FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, &vertex))) return {};
  std::vector<D3D11_INPUT_ELEMENT_DESC> layout;
  UINT stride = 0;
  const auto inputs = Signature(game.reflection.Get(), false);
  for (const auto& element : inputs) {
    if (element.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const DXGI_FORMAT format = (element.ComponentType == D3D_REGISTER_COMPONENT_UINT32)   ? DXGI_FORMAT_R32G32B32A32_UINT
                               : (element.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? DXGI_FORMAT_R32G32B32A32_SINT
                                                                                          : DXGI_FORMAT_R32G32B32A32_FLOAT;
    layout.push_back({element.SemanticName, element.SemanticIndex, format, 0, stride, D3D11_INPUT_PER_VERTEX_DATA, 0});
    stride += 16;
  }
  std::vector<uint32_t> vertices(std::max<UINT>(stride, 16) / 4 * VERTICES);
  for (UINT i = 0; i < vertices.size(); ++i) vertices[i] = std::bit_cast<uint32_t>(Noise(i, 5, 9, 1));
  std::vector<D3D11_SO_DECLARATION_ENTRY> declaration;
  UINT out_stride = 0;
  for (const auto& element : Signature(game.reflection.Get(), true)) {
    const auto first = static_cast<BYTE>(std::countr_zero(static_cast<unsigned>(element.Mask)));
    const auto components = static_cast<BYTE>(std::popcount(static_cast<unsigned>(element.Mask)));
    declaration.push_back({0, element.SemanticName, element.SemanticIndex, first, components, 0});
    out_stride += components * 4;
  }
  ComPtr<ID3D11GeometryShader> stream;
  if (FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), declaration.data(), static_cast<UINT>(declaration.size()),
                                                          &out_stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &stream))) {
    return {};
  }
  ComPtr<ID3D11InputLayout> input_layout;
  if (!layout.empty()) REQUIRE(SUCCEEDED(device->CreateInputLayout(layout.data(), static_cast<UINT>(layout.size()), game.code.data(), game.code.size(), &input_layout)));
  const D3D11_BUFFER_DESC vertex_desc = {static_cast<UINT>(vertices.size() * 4), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA vertex_init = {vertices.data(), 0, 0};
  ComPtr<ID3D11Buffer> vertex_buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&vertex_desc, &vertex_init, &vertex_buffer)));
  std::vector<uint32_t> sentinel(out_stride / 4 * VERTICES, SENTINEL);
  const D3D11_BUFFER_DESC out_desc = {out_stride * VERTICES, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA out_init = {sentinel.data(), 0, 0};
  ComPtr<ID3D11Buffer> out_buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&out_desc, &out_init, &out_buffer)));
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->IASetInputLayout(input_layout.Get());
  const UINT offset = 0;
  const UINT vertex_stride = std::max<UINT>(stride, 16);
  context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &vertex_stride, &offset);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->GSSetShader(stream.Get(), nullptr, 0);
  Bind(setup, Stage::VERTEX);
  context->SOSetTargets(1, out_buffer.GetAddressOf(), &offset);
  context->Draw(VERTICES, 0);
  context->ClearState();
  return {.targets = {BufferTexels(out_buffer.Get())}, .integer = {false}};
}

// The worst difference of `test` from `reference` (the game's): each float relative above 1, on an 8-bit target the
// better of the game's own value and its clamp; `clamped`: with both clamped to 0 - 1 (equal there, apart above 1
// only).
struct Difference {
  double worst = 0.0;
  double clamped = 0.0;
  size_t outliers = 0;  // texels (4 values) past TOLERANCE
  size_t texels = 0;
  bool valid = false;
};

// Within TOLERANCE, or apart at a few single texels by at most one 8-bit code: a sample that falls between texels, its
// bilinear weight rounded to 1/256 on one side of an ulp of its coordinate and not the other (Shogun 2's heat haze).
static bool Exact(const Difference& difference) {
  return difference.valid
         && (difference.worst <= TOLERANCE || (difference.outliers <= std::max<size_t>(2, difference.texels / 500) && difference.worst <= 1.0 / 255.0));
}

// Difference on the GPU (a 4K target's 33 million values a draw, every constant mutant's): each value in doubles as the
// CPU compared them before (R-622; tests at 64 x 48 on WARP gave the same report): equal bits 0; an integer, a SENTINEL
// or the game's value against NaN its own rules; else the relative |ours - game| / max(1, |game|), on an 8-bit target
// (`eight_bit`: it holds the game's value clamped) the smaller of it and |ours - clamp(game, 0, 1)|. A NaN relative
// (the game's +-infinity) takes the clamp term, on a float target infinite (ktv_1204 SHOULD-1 / 2: before, no worst).
// A texel is an outlier where a value is past TOLERANCE and no earlier value of it is past TOLERANCE by its relative
// difference alone. Each group of 16 x 16 texels writes its worst and clamped (their doubles' bits), the largest of
// them read here. main checks these rules on crafted texels first.
// `own_alpha`: the add-on's alpha is not the game's (Case::own_alpha): red, green and blue alone.
static Difference Compare(const Output& reference, const Output& test, bool eight_bit, bool own_alpha = false) {
  Difference difference;
  if (reference.targets.empty() || reference.targets.size() != test.targets.size()) return difference;
  static ComPtr<ID3D11ComputeShader> shader;
  static ComPtr<ID3D11Buffer> outliers;
  static ComPtr<ID3D11UnorderedAccessView> outliers_view;
  static ComPtr<ID3D11Buffer> outliers_staging;
  static ComPtr<ID3D11Buffer> worst;  // a uint4 a group
  static ComPtr<ID3D11UnorderedAccessView> worst_view;
  static ComPtr<ID3D11Buffer> worst_staging;
  static UINT worst_groups = 0;
  if (!shader) {
    constexpr char SOURCE[] = R"(
Texture2DArray<uint4> reference : register(t0);
Texture2DArray<uint4> test : register(t1);
RWByteAddressBuffer outliers : register(u0);
RWStructuredBuffer<uint4> worst_of_group : register(u1);
cbuffer Target : register(b0) {
  uint2 size; uint2 groups; uint first_group; uint integer; uint2 tolerance_bits; uint eight_bit; uint own_alpha;
};
static const uint SENTINEL = 0xC0DEDBADu;
groupshared uint4 group_worst[256];
groupshared uint group_outliers;
double Max(double a, double b) { return (a < b) ? b : a; }
double Clamp01(double v) { return (v < 0.0L) ? 0.0L : ((1.0L < v) ? 1.0L : v); }
double Abs(double v) { return (v < 0.0L) ? -v : v; }
bool IsNaN(uint bits) { return (bits & 0x7FFFFFFFu) > 0x7F800000u; }
uint4 Bits(double worst, double clamped) {
  uint4 bits;
  asuint(worst, bits.x, bits.y);
  asuint(clamped, bits.z, bits.w);
  return bits;
}
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
  if (index == 0) group_outliers = 0;
  GroupMemoryBarrierWithGroupSync();
  const double TOLERANCE = asdouble(tolerance_bits.x, tolerance_bits.y);
  const double INFINITE = asdouble(0u, 0x7FF00000u);
  double worst = 0.0L;
  double clamped_worst = 0.0L;
  if (all(id.xy < size)) {
    const uint4 a = reference.Load(int4(id, 0));
    const uint4 b = test.Load(int4(id, 0));
    bool earlier_past = false;
    uint texel_outliers = 0;
    [unroll] for (uint c = 0; c < 4; ++c) {
      if (a[c] == b[c] || (own_alpha != 0 && c == 3)) continue;
      const double game = asfloat(a[c]);
      const double ours = asfloat(b[c]);
      const double relative = Abs(ours - game) / Max(1.0L, Abs(game));
      double error = INFINITE;
      double clamped = INFINITE;
      if (integer != 0 || a[c] == SENTINEL || b[c] == SENTINEL) {
      } else if (IsNaN(a[c]) || IsNaN(b[c])) {
        if (IsNaN(a[c]) == IsNaN(b[c])) error = clamped = 0.0L;
        if (IsNaN(a[c]) && !IsNaN(b[c])) error = clamped = Abs(ours);
      } else {
        const double clamp_term = (eight_bit != 0) ? Abs(ours - Clamp01(game)) : INFINITE;
        error = (relative <= clamp_term) ? relative : clamp_term;
        clamped = Abs(Clamp01(ours) - Clamp01(game));
      }
      if (error > TOLERANCE && !earlier_past) ++texel_outliers;
      earlier_past = earlier_past || !(relative <= TOLERANCE);
      worst = Max(worst, error);
      clamped_worst = Max(clamped_worst, clamped);
    }
    if (texel_outliers != 0) InterlockedAdd(group_outliers, texel_outliers);
  }
  group_worst[index] = Bits(worst, clamped_worst);
  GroupMemoryBarrierWithGroupSync();
  [unroll] for (uint step = 128; step > 0; step >>= 1) {
    if (index < step) {
      const uint4 mine = group_worst[index];
      const uint4 other = group_worst[index + step];
      group_worst[index] = Bits(Max(asdouble(mine.x, mine.y), asdouble(other.x, other.y)),
                                Max(asdouble(mine.z, mine.w), asdouble(other.z, other.w)));
    }
    GroupMemoryBarrierWithGroupSync();
  }
  if (index == 0) {
    worst_of_group[first_group + group.x + groups.x * (group.y + groups.y * group.z)] = group_worst[0];
    outliers.InterlockedAdd(0, group_outliers);
  }
})";
    // IEEE strictness keeps the comparisons' NaN order (no !(a <= b) -> a > b); where fxc emits dmax, it returns the
    // non-NaN operand (D3D11.3 22.14.2): the ternary's value.
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT compiled = D3DCompile(SOURCE, sizeof(SOURCE) - 1, "compare", nullptr, nullptr, "main", "cs_5_0",
                                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_IEEE_STRICTNESS, 0, &code, &errors);
    if (FAILED(compiled)) std::printf("compare shader: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    REQUIRE(SUCCEEDED(compiled));
    REQUIRE(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)));
    const D3D11_BUFFER_DESC outliers_desc = {16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&outliers_desc, nullptr, &outliers)));
    D3D11_UNORDERED_ACCESS_VIEW_DESC outliers_view_desc = {DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER};
    outliers_view_desc.Buffer = {0, 4, D3D11_BUFFER_UAV_FLAG_RAW};
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(outliers.Get(), &outliers_view_desc, &outliers_view)));
    const D3D11_BUFFER_DESC staging_desc = {16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &outliers_staging)));
  }
  struct TargetConstants {
    std::array<UINT, 2> size, groups;
    UINT first_group = 0, integer = 0;
    std::array<uint32_t, 2> tolerance_bits = std::bit_cast<std::array<uint32_t, 2>>(TOLERANCE);
    UINT eight_bit = 0;
    UINT own_alpha = 0;
    std::array<UINT, 2> padding = {};  // a constant buffer: whole 16 bytes
  };
  std::vector<TargetConstants> targets;
  UINT groups = 0;
  for (size_t t = 0; t < reference.targets.size(); ++t) {
    D3D11_TEXTURE2D_DESC desc = {};
    D3D11_TEXTURE2D_DESC test_desc = {};
    reference.targets[t]->GetDesc(&desc);
    test.targets[t]->GetDesc(&test_desc);
    if (desc.Width != test_desc.Width || desc.Height != test_desc.Height || desc.ArraySize != test_desc.ArraySize) return {.valid = false};
    const std::array<UINT, 2> target_groups = {(desc.Width + 15) / 16, (desc.Height + 15) / 16};
    targets.push_back({.size = {desc.Width, desc.Height}, .groups = target_groups, .first_group = groups,
                       .integer = reference.integer[t] ? 1u : 0u, .eight_bit = eight_bit ? 1u : 0u, .own_alpha = own_alpha ? 1u : 0u});
    groups += target_groups[0] * target_groups[1] * desc.ArraySize;
    difference.texels += size_t{desc.Width} * desc.Height * desc.ArraySize;
  }
  if (groups > worst_groups) {
    worst_groups = groups;
    const D3D11_BUFFER_DESC worst_desc = {groups * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                                          D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&worst_desc, nullptr, &worst)));
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(worst.Get(), nullptr, &worst_view)));
    const D3D11_BUFFER_DESC staging_desc = {groups * 16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &worst_staging)));
  }
  constexpr std::array<UINT, 4> ZERO = {};
  context->ClearUnorderedAccessViewUint(outliers_view.Get(), ZERO.data());
  context->CSSetShader(shader.Get(), nullptr, 0);
  const std::array<ID3D11UnorderedAccessView*, 2> access = {outliers_view.Get(), worst_view.Get()};
  context->CSSetUnorderedAccessViews(0, 2, access.data(), nullptr);
  for (size_t t = 0; t < targets.size(); ++t) {
    D3D11_TEXTURE2D_DESC desc = {};
    reference.targets[t]->GetDesc(&desc);
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {DXGI_FORMAT_R32G32B32A32_UINT, D3D11_SRV_DIMENSION_TEXTURE2DARRAY};
    view_desc.Texture2DArray = {0, 1, 0, desc.ArraySize};
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(reference.targets[t].Get(), &view_desc, &views[0])));
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(test.targets[t].Get(), &view_desc, &views[1])));
    const std::array<ID3D11ShaderResourceView*, 2> bound = {views[0].Get(), views[1].Get()};
    const D3D11_BUFFER_DESC constants_desc = {sizeof(TargetConstants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA constants_init = {&targets[t], 0, 0};
    ComPtr<ID3D11Buffer> constants;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&constants_desc, &constants_init, &constants)));
    context->CSSetShaderResources(0, 2, bound.data());
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->Dispatch(targets[t].groups[0], targets[t].groups[1], desc.ArraySize);
  }
  context->ClearState();
  context->CopyResource(outliers_staging.Get(), outliers.Get());
  context->CopyResource(worst_staging.Get(), worst.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(outliers_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  difference.outliers = *static_cast<const uint32_t*>(mapped.pData);
  context->Unmap(outliers_staging.Get(), 0);
  REQUIRE(SUCCEEDED(context->Map(worst_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  const auto* group_worst = static_cast<const std::array<double, 2>*>(mapped.pData);
  for (UINT g = 0; g < groups; ++g) {
    difference.worst = std::max(difference.worst, group_worst[g][0]);
    difference.clamped = std::max(difference.clamped, group_worst[g][1]);
  }
  context->Unmap(worst_staging.Get(), 0);
  difference.valid = true;
  return difference;
}

struct Case {
  std::string game, shader, game_path, addon_path;
  Settings settings;
  std::string registers;     // GameConstants' registers
  float frame_gamma = 0.f;   // the frame's gamma without Gamma Correction: the Gamma Correction check (0: none)
  std::vector<float> modes = {0.f, 1.f, 2.f, 3.f};  // its Rendering Modes, PsychoV35 last
  std::string binds;         // MakeBinds' (none: the add-on's own inputs unbound)
  std::string inputs;        // VertexShaderFor's given interpolants (none: every one generated)
  std::string textures;      // MakeView's textures of one value (none: each by its kind)
  bool float_target = false;  // the manifest's Target "float": the game's target holds values past 0 - 1 (Compare)
  bool warp_gate = false;     // the manifest's WarpGate "warp" (the header): WARP its gate, a GPU's FAIL INFO
  bool stock_bloom = false;   // the manifest's StockBloom "stock" (the header): the bloom smoothing is no excuse
  bool own_alpha = false;     // the manifest's OwnAlpha "alpha" (run.ps1): the colours alone are the game's
};

static std::vector<Case> ReadManifest(const std::filesystem::path& path) {
  std::vector<Case> cases;
  std::ifstream file(path);
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> fields;
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, '\t')) fields.push_back(field);
    if (fields.size() < 4) continue;
    Case entry{.game = fields[0], .shader = fields[1], .game_path = fields[2], .addon_path = fields[3]};
    if (fields.size() >= 5) {
      std::stringstream settings(fields[4]);
      std::string pair;
      while (std::getline(settings, pair, ',')) {
        const size_t equals = pair.find('=');
        if (equals != std::string::npos) entry.settings.emplace_back(pair.substr(0, equals), std::stof(pair.substr(equals + 1)));
      }
    }
    if (fields.size() >= 6) entry.registers = fields[5];
    if (fields.size() >= 7 && !fields[6].empty()) entry.frame_gamma = std::stof(fields[6]);
    if (fields.size() >= 8 && !fields[7].empty()) {
      entry.modes.clear();
      std::stringstream modes(fields[7]);
      std::string mode;
      while (std::getline(modes, mode, ',')) entry.modes.push_back(std::stof(mode));
    }
    if (fields.size() >= 9) entry.binds = fields[8];
    if (fields.size() >= 10) entry.inputs = fields[9];
    if (fields.size() >= 11) entry.textures = fields[10];
    if (fields.size() >= 12) entry.float_target = fields[11] == "float";
    if (fields.size() >= 13) entry.warp_gate = fields[12] == "warp";
    if (fields.size() >= 14) entry.stock_bloom = fields[13] == "stock";
    if (fields.size() >= 15) entry.own_alpha = fields[14] == "alpha";
    cases.push_back(entry);
  }
  return cases;
}

// --dump: the worst texels of `test` against `reference` (target, x, y, layer, channel: the game's, the add-on's), read back,
// by Compare's measure: the relative difference, on an 8-bit target at most |ours - clamp(game, 0, 1)|, a discard or a NaN
// on one side infinite.
static void DumpWorst(const char* label, const Output& reference, const Output& test, bool eight_bit) {
  using Worst = std::tuple<double, size_t, size_t>;  // error, target, value
  std::vector<Worst> worst;
  const auto keep_eight = [&worst] {
    std::partial_sort(worst.begin(), worst.begin() + std::min<size_t>(worst.size(), 8), worst.end(), std::greater<>());
    worst.resize(std::min<size_t>(worst.size(), 8));
  };
  std::vector<std::vector<uint32_t>> game_words;
  std::vector<std::vector<uint32_t>> test_words;
  size_t differ = 0;
  for (size_t t = 0; t < reference.targets.size() && t < test.targets.size(); ++t) {
    game_words.push_back(ReadBack(reference.targets[t].Get()));
    test_words.push_back(ReadBack(test.targets[t].Get()));
    for (size_t i = 0; i < game_words[t].size() && i < test_words[t].size(); ++i) {
      if (game_words[t][i] == test_words[t][i]) continue;
      const double a = std::bit_cast<float>(game_words[t][i]);
      const double b = std::bit_cast<float>(test_words[t][i]);
      double error = std::abs(a - b) / std::max(1.0, std::abs(a));
      if (eight_bit) error = std::min(error, std::abs(b - std::clamp(a, 0.0, 1.0)));
      if (std::isnan(a) != std::isnan(b) || game_words[t][i] == SENTINEL || test_words[t][i] == SENTINEL) error = INFINITY;
      if (!(error > 0.0)) continue;
      ++differ;
      worst.emplace_back(error, t, i);
      if (worst.size() >= 4096) keep_eight();
    }
  }
  keep_eight();
  D3D11_TEXTURE2D_DESC desc = {};
  if (!reference.targets.empty()) reference.targets[0]->GetDesc(&desc);
  std::printf("   %s: %zu values differ", label, differ);
  if (!game_words.empty() && desc.Height > 1) {
    const size_t at = 4 * (size_t{desc.Width} * (desc.Height / 2) + desc.Width / 2);
    std::printf(" (the game's texel %u, %u: %.6g %.6g %.6g %.6g)", desc.Width / 2, desc.Height / 2, std::bit_cast<float>(game_words[0][at]),
                std::bit_cast<float>(game_words[0][at + 1]), std::bit_cast<float>(game_words[0][at + 2]), std::bit_cast<float>(game_words[0][at + 3]));
  }
  std::printf("\n");
  for (const auto& [error, t, i] : worst) {
    D3D11_TEXTURE2D_DESC target_desc = {};
    reference.targets[t]->GetDesc(&target_desc);
    const size_t width = target_desc.Width;
    const size_t texel = i / 4;
    const auto value = [&](const std::vector<std::vector<uint32_t>>& words, size_t c) { return std::bit_cast<float>(words[t][texel * 4 + c]); };
    std::printf("     target %zu x %zu y %zu layer %zu .%c: game (%.6g %.6g %.6g %.6g), test (%.6g %.6g %.6g %.6g)\n", t, texel % width,
                (texel / width) % target_desc.Height, texel / (width * target_desc.Height), "xyzw"[i % 4], value(game_words, 0),
                value(game_words, 1), value(game_words, 2), value(game_words, 3), value(test_words, 0), value(test_words, 1),
                value(test_words, 2), value(test_words, 3));
  }
}

static std::string Number(double value) {
  if (!std::isfinite(value)) return "inf";
  if (value == 0.0) return "0";
  char text[32];
  std::snprintf(text, sizeof(text), "%.2g", value);
  return text;
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 2);
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                      &device, nullptr, &context)));
  DXGI_ADAPTER_DESC1 adapter_desc = {};
  REQUIRE(SUCCEEDED(adapter->GetDesc1(&adapter_desc)));
  const bool warp = (adapter_desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
  // Compare's doubles (ddiv).
  D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
  REQUIRE(SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options))) && options.ExtendedDoublesShaderInstructions);
  // Compare's rules on crafted texels (ktv_1204 SHOULD-5), on the run's own device (the 5090's doubles): two WIDTH x
  // HEIGHT targets of 0 but a case's texels (at the corners and the middle: other groups), its worst, clamped and
  // outliers by hand. Silent when they hold; the run stops when one does not.
  {
    constexpr uint32_t INF = 0x7F800000u;
    constexpr uint32_t NEGATIVE_INF = 0xFF800000u;
    constexpr uint32_t NAN_BITS = 0x7FC00000u;
    constexpr auto F = [](float value) { return std::bit_cast<uint32_t>(value); };
    struct Crafted {
      const char* name;
      bool integer, eight_bit;
      std::vector<std::array<uint32_t, 8>> texels;  // the game's 4 values, then ours
      double worst, clamped;
      size_t outliers;
      double slack = 0.0;  // a float32 denormal: ftod may flush it (D3D11.3 22.17.2)
    };
    const Crafted cases[] = {
        {"equal bits (NaN, SENTINEL)", false, true,
         {{NAN_BITS, F(2.f), SENTINEL, F(-1.f), NAN_BITS, F(2.f), SENTINEL, F(-1.f)}}, 0.0, 0.0, 0},
        {"+0 / -0", false, true, {{0u, 0u, 0u, 0u, 0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u}}, 0.0, 0.0, 0},
        {"a denormal", false, true, {{1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}}, 0.0, 0.0, 0, 1.5e-45},
        {"NaN both", false, true, {{NAN_BITS, 0u, 0u, 0u, 0xFFC00001u, 0u, 0u, 0u}}, 0.0, 0.0, 0},
        {"the game's NaN", false, true, {{NAN_BITS, 0u, 0u, 0u, F(0.5f), 0u, 0u, 0u}}, 0.5, 0.5, 1},
        {"our NaN", false, true, {{F(0.5f), 0u, 0u, 0u, NAN_BITS, 0u, 0u, 0u}}, INFINITY, INFINITY, 1},
        {"SENTINEL", false, true, {{SENTINEL, 0u, 0u, 0u, 0u, 0u, 0u, 0u}}, INFINITY, INFINITY, 1},
        {"an integer target", true, true, {{1u, 0u, 0u, 0u, 2u, 0u, 0u, 0u}}, INFINITY, INFINITY, 1},
        {"the game's +inf, 8-bit", false, true,
         {{INF, 0u, 0u, 0u, F(1.f), 0u, 0u, 0u}, {0u, INF, 0u, 0u, 0u, F(0.25f), 0u, 0u}}, 0.75, 0.75, 1},
        {"the game's -inf, float", false, false, {{0u, 0u, NEGATIVE_INF, 0u, 0u, 0u, F(-1e30f), 0u}}, INFINITY, 0.0, 1},
        {"past 1, 8-bit", false, true, {{F(1.5f), 0u, 0u, 0u, F(1.f), 0u, 0u, 0u}}, 0.0, 0.0, 0},
        {"past 1, float", false, false, {{F(1.5f), 0u, 0u, 0u, F(1.f), 0u, 0u, 0u}}, 0.5 / 1.5, 0.0, 1},
        {"below 0, float", false, false, {{F(-5.f), 0u, 0u, 0u, 0u, 0u, 0u, 0u}}, 1.0, 0.0, 1},
        // An earlier value past TOLERANCE by its relative difference: the texel no outlier for its later one.
        {"the outlier rule", false, true,
         {{F(1.5f), F(0.5f), 0u, 0u, F(1.f), F(0.75f), 0u, 0u}, {0u, F(0.5f), 0u, 0u, 0u, F(0.75f), 0u, 0u}},
         0.25, 0.25, 1},
        {"the worst of the groups", false, true,
         {{F(0.25f), 0u, 0u, 0u, F(0.5f), 0u, 0u, 0u}, {0u, 0u, 0u, F(0.f), 0u, 0u, 0u, F(0.75f)},
          {0u, 0u, F(0.5f), 0u, 0u, 0u, F(0.5001f), 0u}},
         0.75, 0.75, 2},
    };
    static constexpr std::array<std::array<UINT, 2>, 3> AT = {
        {{0, 0}, {WIDTH - 1, HEIGHT - 1}, {WIDTH / 2 + 7, HEIGHT / 2 + 9}}};
    const std::vector<uint32_t> zero(size_t{WIDTH} * HEIGHT * 4);
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                       .Format = OUTPUT_FORMAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA init = {.pSysMem = zero.data(), .SysMemPitch = WIDTH * 16};
    std::array<ComPtr<ID3D11Texture2D>, 2> sides;  // the game's, ours
    for (auto& side : sides) REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &init, &side)));
    const auto write = [](ID3D11Texture2D* texture, size_t t, const uint32_t* texel) {
      const D3D11_BOX box = {.left = AT[t][0], .top = AT[t][1], .front = 0,
                             .right = AT[t][0] + 1, .bottom = AT[t][1] + 1, .back = 1};
      context->UpdateSubresource(texture, 0, &box, texel, 16, 16);
    };
    for (const Crafted& crafted : cases) {
      for (size_t side = 0; side < 2; ++side) {
        for (size_t t = 0; t < crafted.texels.size(); ++t) {
          write(sides[side].Get(), t, crafted.texels[t].data() + 4 * side);
        }
      }
      const Difference difference = Compare({.targets = {sides[0]}, .integer = {crafted.integer}},
                                            {.targets = {sides[1]}, .integer = {crafted.integer}}, crafted.eight_bit);
      const auto matches = [&](double value, double expected) {
        return value == expected || std::abs(value - expected) <= crafted.slack;
      };
      const bool held = difference.valid && matches(difference.worst, crafted.worst)
                        && matches(difference.clamped, crafted.clamped) && difference.outliers == crafted.outliers;
      if (!held) {
        std::printf("Compare's check '%s': worst %.17g clamped %.17g outliers %zu\n", crafted.name, difference.worst,
                    difference.clamped, difference.outliers);
      }
      REQUIRE(held);
      for (const auto& side : sides) {
        for (size_t t = 0; t < crafted.texels.size(); ++t) write(side.Get(), t, zero.data());
      }
    }
  }
  D3D11_FEATURE_DATA_D3D11_OPTIONS3 options3 = {};
  layer_output = SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS3, &options3, sizeof(options3)))
                 && options3.VPAndRTArrayIndexFromAnyShaderFeedingRasterizer;
  // Private bytes after every row and mutant: past RENODX_TW_TEST_MAX_PRIVATE_GB (16 by default) the run stops ("FAIL
  // setup") before Windows' commit limit stops it and the shared ticket's other holders with it (14:32).
  double max_private_gb = 16.0;
  if (char value[32] = {}; GetEnvironmentVariableA("RENODX_TW_TEST_MAX_PRIVATE_GB", value, sizeof(value)) > 0) {
    max_private_gb = std::atof(value);
  }
  const auto memory_gb = [&](const std::string& at) {
    PROCESS_MEMORY_COUNTERS_EX counters = {.cb = sizeof(counters)};
    REQUIRE(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                 sizeof(counters)));
    const std::array<double, 2> gb = {counters.PrivateUsage / 1073741824.0, counters.PeakPagefileUsage / 1073741824.0};
    if (gb[0] > max_private_gb) {
      std::printf("FAIL setup: %s: private %.1f GB past RENODX_TW_TEST_MAX_PRIVATE_GB %.1f\n", at.c_str(), gb[0],
                  max_private_gb);
      std::exit(2);
    }
    return gb;
  };
  bool run_mutants = true;
  std::string dump;  // --dump <parts of shader names, comma-separated>: their worst texels
  for (int a = 2; a < argc; ++a) {
    if (std::string_view(argv[a]) == "--no-mutants") run_mutants = false;
    if (std::string_view(argv[a]) == "--dump" && a + 1 < argc) dump = argv[++a];
  }
  int exact = 0, r6 = 0, info = 0, failed = 0, blind = 0, gamma_checked = 0, gamma_failed = 0;
  std::vector<std::string> gamma_lines;
  std::printf("%-12s %-34s %-8s %-9s %-9s %-9s %-9s %s\n", "game", "shader", "result", "exact", "full", "control", "mutants", "notes");
  for (const Case& entry : ReadManifest(argv[1])) {
    const Shader game = LoadShader(entry.game_path);
    const Shader addon = LoadShader(entry.addon_path);
    if (!game.reflection || !addon.reflection) {
      std::printf("%-12s %-34s FAIL   (%s missing)\n", entry.game.c_str(), entry.shader.c_str(), game.reflection ? "add-on cso" : "game cso");
      ++failed;
      continue;
    }
    const bool bright_pass = Lower(entry.shader).starts_with("bloom");
    // The manifest's screen_uv=1: a full-screen pass whose texcoord addresses the screen (the game's quad at 100%).
    const bool screen_uv = std::ranges::any_of(entry.settings, [](const auto& setting) { return setting.first == "screen_uv" && setting.second != 0.f; });
    const ComPtr<ID3D11VertexShader> vertex =
        (game.vertex || game.compute) ? ComPtr<ID3D11VertexShader>() : VertexShaderFor(game.reflection.Get(), screen_uv, entry.inputs);
    const auto run = [&](const std::vector<uint8_t>& code, const Setup& setup) {
      if (game.vertex) return DrawVertex(code, game, setup);
      if (game.compute) {
        ComPtr<ID3D11ComputeShader> compute;
        if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, &compute))) return Output{};
        return DrawCompute(compute.Get(), game.reflection.Get(), setup);
      }
      ComPtr<ID3D11PixelShader> pixel;
      if (!vertex || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel))) return Output{};
      return DrawPixel(pixel.Get(), game.reflection.Get(), vertex.Get(), setup);
    };
    const Binds binds = MakeBinds(entry.binds);
    const bool eight_bit = !entry.float_target;
    const Setup exact_setup = WithBinds(MakeSetup(game, addon, entry.settings, entry.registers, entry.textures, false, bright_pass), binds, true);
    const Output reference = run(game.code, exact_setup);
    const Output exact_output = run(addon.code, WithBinds(MakeSetup(game, addon, entry.settings, entry.registers, entry.textures, false, bright_pass), binds, false));
    const Difference exact_difference = Compare(reference, exact_output, eight_bit, entry.own_alpha);
    // A / A: the game's bytes drawn again (R-641: a driver may compile a draw's shader in variants). Not 0: noted; not
    // exact: the control's catch may be that, so the control counts as missed.
    const Difference again = Compare(reference, run(game.code, exact_setup), eight_bit);
    // The binds' check: on the game's own constants (no registers) the add-on with its binds differs from it without them.
    bool binds_acted = true;
    if (!binds.addon.empty()) {
      const Setup plain = MakeSetup(game, addon, entry.settings, "", entry.textures, false, bright_pass);
      binds_acted = !Exact(Compare(run(addon.code, plain), run(addon.code, WithBinds(plain, binds, false)), eight_bit));
    }
    bool dumping = false;
    std::stringstream parts(dump);
    for (std::string part; std::getline(parts, part, ',');) dumping = dumping || (!part.empty() && Has(entry.game + " " + entry.shader, part));
    if (dumping) DumpWorst("exact set", reference, exact_output, eight_bit);
    Difference full_difference = exact_difference;
    if (exact_setup.bloom || bright_pass) {
      const Setup full_setup = MakeSetup(game, addon, entry.settings, entry.registers, entry.textures, true, bright_pass);
      const Output full_reference = run(game.code, full_setup);
      const Output full_output = run(addon.code, full_setup);
      full_difference = Compare(full_reference, full_output, eight_bit, entry.own_alpha);
      if (dumping) DumpWorst("full set", full_reference, full_output, eight_bit);
    }
    // The control and the mutants: the game's bytes changed, against the game's own (the exact set).
    const auto swapped = mutants::SwapOutputSwizzle(game.code);
    const Output control_output = swapped.empty() ? Output{} : run(swapped, exact_setup);
    const Difference control = Compare(reference, control_output, eight_bit, entry.own_alpha);
    if (dumping) DumpWorst("control", reference, control_output, eight_bit);
    const bool caught = control.valid && !Exact(control) && Exact(again);
    std::string mutant_text = "-";
    if (run_mutants) {
      twattila::dxbc::Program program = twattila::dxbc::Read(game.code);
      const auto constants = mutants::FloatConstants(program.tokens);
      std::vector<std::vector<uint8_t>> codes;
      for (const size_t token : constants) {
        const uint32_t kept = program.tokens[token];
        program.tokens[token] = std::bit_cast<uint32_t>(std::bit_cast<float>(kept) * 1.02f);
        codes.push_back(twattila::dxbc::Write(game.code, program));
        program.tokens[token] = kept;
      }
      // Their pixel shaders made on every thread first: the driver compiles each at its creation (one after another,
      // Ryse's dof00's took over 6 minutes on the 5090: R-622, 12-01).
      std::vector<ComPtr<ID3D11PixelShader>> pixels(codes.size());
      if (!game.vertex && vertex) {
        std::atomic<size_t> next = 0;
        std::vector<std::jthread> workers;
        for (unsigned w = 0; w < std::max(1u, std::thread::hardware_concurrency()); ++w) {
          workers.emplace_back([&] {
            for (size_t m = next++; m < codes.size(); m = next++) device->CreatePixelShader(codes[m].data(), codes[m].size(), nullptr, &pixels[m]);
          });
        }
      }
      int seen = 0;
      for (size_t m = 0; m < codes.size(); ++m) {
        Output output;
        if (game.vertex || game.compute) {
          output = run(codes[m], exact_setup);
        } else if (pixels[m]) {
          output = DrawPixel(pixels[m].Get(), game.reflection.Get(), vertex.Get(), exact_setup);
        }
        if (!Exact(Compare(reference, output, eight_bit, entry.own_alpha))) ++seen;
        memory_gb(entry.game + " " + entry.shader + " mutant " + std::to_string(m));
      }
      mutant_text = std::to_string(seen) + "/" + std::to_string(constants.size());
    }
    const char* result = "FAIL";
    if (!exact_difference.valid || reference.targets.empty()) {
      result = "FAIL";
    } else if (Exact(full_difference)) {
      result = (full_difference.worst <= TOLERANCE) ? "EXACT" : "EXACT*";
    } else if (Exact(exact_difference) && (exact_setup.bloom || bright_pass) && !entry.stock_bloom) {
      result = "accepted";
    }
    const bool smoke_bars = exact_difference.valid && std::isfinite(exact_difference.worst)
                            && std::isfinite(full_difference.worst) && caught;
    if (entry.warp_gate && !warp && std::string_view(result) == "FAIL" && smoke_bars) result = "INFO";
    std::string note = exact_setup.note;
    // An append buffer (dofcoc00's bokeh hotspots): its count, the game's / ours; none, or past its room, judges nothing.
    for (size_t a = 0; a < reference.appended.size(); ++a) {
      const UINT ours = (a < exact_output.appended.size()) ? exact_output.appended[a] : 0;
      note += " appended " + std::to_string(reference.appended[a]) + "/" + std::to_string(ours);
      if (reference.appended[a] == 0 || reference.appended[a] >= APPEND_ELEMENTS) {
        result = "FAIL";
        note += " (none or past its room)";
      }
    }
    if (!exact_difference.valid) note += " (no comparable output: the add-on's shader or its signature)";
    if (exact_difference.valid && !Exact(exact_difference) && exact_difference.clamped <= TOLERANCE) note += " (equal within 0-1: apart above 1 only)";
    if (std::string_view(result) == "EXACT*") note += " (" + std::to_string(full_difference.outliers) + " of " + std::to_string(full_difference.texels) + " texels past the tolerance)";
    if (std::string_view(result) == "accepted") note += " (R6: the bloom smoothing, as intended)";
    if (std::string_view(result) == "INFO") {
      note += " (WarpGate: driver class, WARP 4K its gate; smoke bars hold; " + std::to_string(full_difference.outliers)
              + " of " + std::to_string(full_difference.texels) + " texels past the tolerance)";
    }
    if (entry.warp_gate && !warp && std::string_view(result) == "FAIL") note += " (WarpGate: a smoke bar broken)";
    if (again.valid && again.worst != 0.0) note += " A/A " + Number(again.worst);
    if (!caught) note += " CONTROL NOT CAUGHT";
    if (!binds.addon.empty()) note += binds_acted ? " (binds acted)" : " BINDS DID NOTHING";
    if (std::string_view(result).starts_with("EXACT")) ++exact;
    if (std::string_view(result) == "accepted") ++r6;
    if (std::string_view(result) == "INFO") ++info;
    if (std::string_view(result) == "FAIL") ++failed;
    if (!caught || !binds_acted) ++blind;
    const std::array<double, 2> memory = memory_gb(entry.game + " " + entry.shader);
    char memory_text[64];
    std::snprintf(memory_text, sizeof(memory_text), " | private %.1f GB, peak %.1f GB", memory[0], memory[1]);
    note += memory_text;
    std::printf("%-12s %-34s %-8s %-9s %-9s %-9s %-9s%s\n", entry.game.c_str(), entry.shader.c_str(), result,
                Number(exact_difference.worst).c_str(), Number(full_difference.worst).c_str(), caught ? Number(control.worst).c_str() : (swapped.empty() ? "NONE" : ("MISSED" + Number(control.worst)).c_str()),
                mutant_text.c_str(), note.c_str());

    // Gamma Correction (the header): only where it changes the add-on's output.
    if (entry.frame_gamma > 0.f && !game.vertex) {
      constexpr float PEAK = 1000.f;
      constexpr float DIFFUSE = 203.f;
      const float corrected_peak = DIFFUSE * std::pow(std::max(PEAK / DIFFUSE, 1.f), entry.frame_gamma / 2.2f);
      const auto sign_pow = [](double value, double exponent) { return std::copysign(std::pow(std::abs(value), exponent), value); };
      bool acted = false;
      bool control_caught = true;
      double worst = 0.0;
      size_t limited = 0;  // texels past Peak in BT.2020 after the power: checked within Peak at their luminance
      size_t unstable = 0;  // texels where off jumps with its Peak 2e-6 up or down: not checked
      std::string bits;  // each draw's Peak bit k (mode by mode, Paper White 1x then 2x)
      size_t near_black = 0;  // texels under 1e-4 of Paper White: not checked
      char worst_at[192] = "";
      std::array<double, 3> grey = {};  // PsychoV35, Paper White = UI: off, on, the 2.2 decode of off's value (nits)
      for (const float mode : entry.modes) {
        for (const float graphics : {DIFFUSE, DIFFUSE / 2.f}) {
          const double paper_white = DIFFUSE / graphics;
          const auto draw = [&](float correction, float peak) {
            Settings settings = entry.settings;
            for (const auto& [key, value] : HDR_SETTINGS) settings.emplace_back(std::string(key), value);
            settings.emplace_back("hdr", mode);
            settings.emplace_back("gamma_correction", correction);
            settings.emplace_back("graphics_white_nits", graphics);
            settings.emplace_back("peak_white_nits", peak);
            return run(addon.code, MakeSetup(game, addon, settings, entry.registers, entry.textures, false, bright_pass));
          };
          const Output off = draw(0.f, corrected_peak);
          const Output on = draw(1.f, PEAK);
          if (off.targets.empty() || on.targets.size() != off.targets.size()) continue;
          const std::vector<uint32_t> off_words = ReadBack(off.targets[0].Get());
          const std::vector<uint32_t> on_words = ReadBack(on.targets[0].Get());
          if (on_words == off_words) continue;
          const std::array<std::vector<uint32_t>, 2> moved_words = {
              ReadBack(draw(0.f, corrected_peak * (1.f + 2e-6f)).targets[0].Get()),
              ReadBack(draw(0.f, corrected_peak * (1.f - 2e-6f)).targets[0].Get())};
          acted = true;
          const size_t texels = off_words.size() / 4;
          const size_t threads = std::max(1u, std::thread::hardware_concurrency());
          const double peak_frame = std::max(PEAK, DIFFUSE) / graphics;
          const auto bt2020_max = [](const std::array<double, 3>& c) {
            return std::max({0.6274040 * c[0] + 0.3292820 * c[1] + 0.0433136 * c[2],
                             0.0690970 * c[0] + 0.9195400 * c[1] + 0.0113612 * c[2],
                             0.0163916 * c[0] + 0.0880132 * c[1] + 0.8955950 * c[2]});
          };
          const auto luminance = [](const std::array<double, 3>& c) {
            return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
          };
          // As the swap chain proxy shows them: in BT.2020, below 0 clipped (the power keeps a negative channel's
          // sign).
          const auto shown = [](const std::array<double, 3>& c) {
            return std::array<double, 3>{std::max(0.0, 0.6274040 * c[0] + 0.3292820 * c[1] + 0.0433136 * c[2]),
                                         std::max(0.0, 0.0690970 * c[0] + 0.9195400 * c[1] + 0.0113612 * c[2]),
                                         std::max(0.0, 0.0163916 * c[0] + 0.0880132 * c[1] + 0.8955950 * c[2])};
          };
          // The reference at a texel: off's value decoded at the frame's gamma, x^1.1 at Paper White.
          const auto expected_of = [&](const std::vector<uint32_t>& words, size_t texel) {
            std::array<double, 3> expected = {};
            for (size_t c = 0; c < 3; ++c) {
              const double off_linear = sign_pow(std::bit_cast<float>(words[texel + c]), entry.frame_gamma);
              expected[c] = paper_white * sign_pow(off_linear / paper_white, 2.2 / entry.frame_gamma);
            }
            return expected;
          };
          const auto on_of = [&](size_t texel) {
            std::array<double, 3> on_linear = {};
            for (size_t c = 0; c < 3; ++c) on_linear[c] = sign_pow(std::bit_cast<float>(on_words[texel + c]), 2.2);
            return on_linear;
          };
          // Each texel's measure from off itself (k 0), whatever k: not checked (off not usable, off jumps with its
          // Peak 2e-6 up or down, near black), failed (on not written or not finite where off is usable), past Peak
          // (within Peak at its luminance) or shown (each channel against the brightest).
          enum : uint8_t { SKIPPED, UNSTABLE, NEAR_BLACK, ON_UNUSABLE, LIMITED, SHOWN };
          std::vector<uint8_t> measure(texels, SKIPPED);
          {
            std::vector<std::jthread> workers;
            for (size_t b = 0; b < threads; ++b) {
              workers.emplace_back([&, b] {
                for (size_t t = texels * b / threads; t < texels * (b + 1) / threads; ++t) {
                  const size_t texel = 4 * t;
                  bool off_usable = true;
                  bool on_usable = true;
                  double off_brightest = 1e-6;
                  double off_moved = 0.0;
                  const std::array<double, 3> on_linear = on_of(texel);
                  std::array<double, 3> off_linear = {};
                  for (size_t c = 0; c < 3; ++c) {
                    const double off_value = std::bit_cast<float>(off_words[texel + c]);
                    off_linear[c] = sign_pow(off_value, entry.frame_gamma);
                    off_usable = off_usable && off_words[texel + c] != SENTINEL && std::isfinite(off_linear[c]);
                    on_usable = on_usable && on_words[texel + c] != SENTINEL && std::isfinite(on_linear[c]);
                    off_brightest = std::max(off_brightest, std::abs(off_value));
                    for (const auto& other : moved_words) {
                      off_moved = std::max(off_moved, std::abs(std::bit_cast<float>(other[texel + c]) - off_value));
                    }
                  }
                  if (!off_usable) continue;
                  if (!on_usable) {
                    measure[t] = ON_UNUSABLE;
                    continue;
                  }
                  if (off_moved > GAMMA_TOLERANCE * off_brightest) {
                    measure[t] = UNSTABLE;
                    continue;
                  }
                  // Under 0.02 nits at 203: PsychoV30's black cut-off turns a colour grey at isolated Peak bits
                  // (Warhammer's t03 texel 80 at 865.0 nits, not at 864 or 866, nor at 2e-6 either side of
                  // 865.06), so not caught above.
                  if (std::max({std::abs(off_linear[0]), std::abs(off_linear[1]), std::abs(off_linear[2])})
                      < 1e-4 * paper_white) {
                    measure[t] = NEAR_BLACK;
                    continue;
                  }
                  // Past Peak in BT.2020 (a saturated highlight the power lifted): within Peak at its luminance
                  // instead.
                  if (bt2020_max(expected_of(off_words, texel)) > peak_frame) {
                    measure[t] = LIMITED;
                    continue;
                  }
                  measure[t] = SHOWN;
                }
              });
            }
          }
          limited += std::ranges::count(measure, LIMITED);
          unstable += std::ranges::count(measure, UNSTABLE);
          near_black += std::ranges::count(measure, NEAR_BLACK);
          // Each texel's colour against its brightest channel: a gamut-compressed highlight's smallest channel moves
          // with the Peaks' last bit. The texels in one block a thread (at 4K 8 million, 9 pows in doubles each: no GPU
          // has a double pow), the blocks' results taken in texel order: the worst texel one pass in order finds. Only
          // the reference comes from off at Peak bit k.
          struct Block {
            double worst = 0.0;
            char worst_at[192] = "";
          };
          const auto check = [&](int k, const std::vector<uint32_t>& base_words) {
            std::vector<Block> blocks(threads);
            {
              std::vector<std::jthread> workers;
              for (size_t b = 0; b < threads; ++b) {
                workers.emplace_back([&, b] {
                  Block& block = blocks[b];
                  for (size_t t = texels * b / threads; t < texels * (b + 1) / threads; ++t) {
                    if (measure[t] == ON_UNUSABLE) {
                      if (block.worst < INFINITY) {
                        block.worst = INFINITY;
                        std::snprintf(block.worst_at, sizeof(block.worst_at),
                                      " (worst: mode %.0f, Paper White %.0fx, Peak bit %+d, texel %zu: on not written"
                                      " or not finite where off is usable)",
                                      mode, paper_white, k, t);
                      }
                      continue;
                    }
                    if (measure[t] != LIMITED && measure[t] != SHOWN) continue;
                    const size_t texel = 4 * t;
                    const std::array<double, 3> on_linear = on_of(texel);
                    const std::array<double, 3> expected = expected_of(base_words, texel);
                    if (measure[t] == LIMITED) {
                      double error = std::max(bt2020_max(on_linear) / peak_frame - 1.0,
                                              std::abs(luminance(on_linear) - std::min(luminance(expected), peak_frame))
                                                  / peak_frame);
                      // std::max drops a NaN reference's luminance arm: off at k may be NaN where off at k 0 is not.
                      if (!std::isfinite(error) || !std::isfinite(luminance(expected))) {
                        error = INFINITY;
                      }
                      if (error > block.worst) {
                        block.worst = error;
                        std::snprintf(block.worst_at, sizeof(block.worst_at),
                                      " (worst: mode %.0f, Paper White %.0fx, Peak bit %+d, texel %zu past Peak:"
                                      " BT.2020 %.6g, Y %.6g of %.6g)",
                                      mode, paper_white, k, t, bt2020_max(on_linear), luminance(on_linear),
                                      luminance(expected));
                      }
                      continue;
                    }
                    const auto on_shown = shown(on_linear);
                    const auto expected_shown = shown(expected);
                    const double brightest = std::max({1e-6, expected_shown[0], expected_shown[1], expected_shown[2]});
                    for (size_t c = 0; c < 3; ++c) {
                      double error = std::abs(on_shown[c] - expected_shown[c]) / brightest;
                      if (!std::isfinite(error)) {
                        error = INFINITY;
                      }
                      if (error <= block.worst) continue;
                      block.worst = error;
                      std::snprintf(block.worst_at, sizeof(block.worst_at),
                                    " (worst: mode %.0f, Paper White %.0fx, Peak bit %+d, texel %zu BT.2020 %c:"
                                    " on %.6g, expected %.6g)",
                                    mode, paper_white, k, t, "rgb"[c], on_shown[c], expected_shown[c]);
                    }
                  }
                });
              }
            }
            Block result;
            for (const Block& block : blocks) {
              if (block.worst > result.worst) {
                result = block;
              }
            }
            return result;
          };
          // Off at its Peak's bits 0, +1, +2 (k, of the Peak in nits: 0.63 of a bit of HDR_PEAK = Peak / 203, so +1
          // and +2 can land on one HDR_PEAK; never past HDR_PEAK +1): on's grade bridge peak is 1 HDR_PEAK bit above
          // off's (D1 12-04). k 0 or +1 was within the bar in all 1,324 draws; +2 never drawn (12-04, WARP + 5090 at
          // 4K). Drawn in this order while no k is within the bar, a picture equal to an earlier one skipped: the first
          // k within the bar taken, else the lowest.
          std::vector<std::vector<uint32_t>> bit_words;
          int best_k = 0;
          Block best = check(0, off_words);
          double plus_one_worst = -1.0;
          float bit_peak = corrected_peak;
          for (const int k : {1, 2}) {
            if (best.worst <= GAMMA_TOLERANCE) break;
            bit_peak = std::nextafter(bit_peak, 2.f * PEAK);
            if (std::bit_cast<uint32_t>(bit_peak / DIFFUSE) - std::bit_cast<uint32_t>(corrected_peak / DIFFUSE) > 1) {
              break;
            }
            std::vector<uint32_t> words = ReadBack(draw(0.f, bit_peak).targets[0].Get());
            if (words == off_words || std::ranges::find(bit_words, words) != bit_words.end()) {
              if (k == 1) {
                plus_one_worst = best.worst;  // +1 draws off itself
              }
              continue;
            }
            const Block result = check(k, words);
            bit_words.push_back(std::move(words));
            if (k == 1) {
              plus_one_worst = result.worst;
            }
            if (result.worst >= best.worst) continue;
            best = result;
            best_k = k;
          }
          bits += (bits.empty() ? "" : ",") + std::to_string(best_k);
          if (best_k == 2) {
            bits += "(+1 " + Number(plus_one_worst) + ")";
          }
          if (best.worst > worst) {
            worst = best.worst;
            std::memcpy(worst_at, best.worst_at, sizeof(worst_at));
          }
          // The scene's grey (column 0, GREY_ROW: the cell's centre): its green printed, the control on its brightest channel (Pharaoh's lens
          // blood writes red alone).
          const size_t at = 4 * ((size_t{GREY_ROW} * HEIGHT + HEIGHT / 2) / ROWS * WIDTH + WIDTH / COLUMNS / 2) + 1;
          const double off_grey = sign_pow(std::bit_cast<float>(off_words[at]), entry.frame_gamma);
          const double on_grey = sign_pow(std::bit_cast<float>(on_words[at]), 2.2);
          size_t control_at = at;
          for (const size_t c : {at - 1, at + 1}) {
            if (std::abs(std::bit_cast<float>(off_words[c])) > std::abs(std::bit_cast<float>(off_words[control_at]))) {
              control_at = c;
            }
          }
          const double off_control = sign_pow(std::bit_cast<float>(off_words[control_at]), entry.frame_gamma);
          const double on_control = sign_pow(std::bit_cast<float>(on_words[control_at]), 2.2);
          control_caught = control_caught && std::abs(on_control - off_control) > GAMMA_TOLERANCE * std::abs(off_control);
          if (mode == entry.modes.back() && graphics == DIFFUSE) {
            grey = {off_grey * graphics, on_grey * graphics, paper_white * sign_pow(off_grey / paper_white, 2.2 / entry.frame_gamma) * graphics};
          }
        }
      }
      if (acted) {
        const bool passed = worst <= GAMMA_TOLERANCE && control_caught;
        ++gamma_checked;
        if (!passed) ++gamma_failed;
        char line[1024];
        std::snprintf(line, sizeof(line), "%-12s %-34s %-4s worst %-8s grey (Rendering Mode %.0f, %.0f nits): off %.3f, on %.3f nits = 2.2 decode of off's value %.3f; %zu texels limited to Peak, %zu unstable, %zu near black; Peak bits %s%s%s",
                      entry.game.c_str(), entry.shader.c_str(), passed ? "ok" : "FAIL", Number(worst).c_str(), entry.modes.back(), DIFFUSE, grey[0],
                      grey[1], grey[2], limited, unstable, near_black, bits.c_str(), control_caught ? "" : " CONTROL NOT CAUGHT", passed ? "" : worst_at);
        gamma_lines.emplace_back(line);
      }
    }
  }
  if (!gamma_lines.empty()) {
    std::printf("Gamma Correction: on decoded at 2.2 = Paper White x (off / Paper White)^1.1, every Rendering Mode, Paper White 1x and 2x UI\n");
    for (const auto& line : gamma_lines) std::printf("%s\n", line.c_str());
  }
  std::printf("EXACT %d, accepted (R6: the bloom smoothing) %d, INFO (WarpGate on a GPU) %d, FAIL %d, "
              "control missed %d; Gamma Correction %d checked, %d failed\n",
              exact, r6, info, failed, blind, gamma_checked, gamma_failed);
  return (failed == 0 && blind == 0 && gamma_failed == 0) ? 0 : 1;
}
