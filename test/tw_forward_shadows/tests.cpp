// G1 (d_g1_forward_shadow_1218.md, the Opus check R-2129): screen_space_shadows' Patch on the game's bytes, CPU only.
// W0 (SH-3): every Patch input of every add-on that patches with it (each one's LIGHT_BOUNCE_DRAWS sun list and its
// forward list, SHADOW_READER_SHADERS; Attila's in rt_scene.hpp; Shogun 2 has its own patch: none), each from its game's
// dump, with that add-on's arguments (sun_colour_register, PatchForwardShadows's declare_position). `golden` writes each
// row's output (empty or its size and FNV-1a 64) from the tree before S2 (run.ps1 -Golden <commit>); `check` holds every
// row to it with S2's parameter off (0 rows differ), then with the arguments the add-ons pass (Attila's forward list with
// S2's end site): exactly C9FBACCB, 2E9F5935 and 05A111E1 change (the shipped water rows move to the shadow's end), no
// other row. Must fail: Thrones' C9FBACCB with Attila's parameter on differs from its golden row.
// `warp` (S2 on Attila's readers, design rev 2.2's union: VANILLA, the dump and blood.pack, and TDD's own; site_rows.tsv,
// gen_forward_census.py's join of the design lane's site lists with the census: each reader's bytes and site):
// - Site (CPU, every reader of forward_census_rows.h): S2's site is site_flow.py's (the same instruction and component),
//   the taint proof's site (atlas-derived, cut clean there); a census reader with no site row fails (no site proof), as
//   does a site row that is no census reader of its set.
// - On WARP, the game's bytes, an atlas of +1e30 (lit) / -1e30 (shadowed) / both in a checker (half; the fetch4 build's
//   in all four channels), t49 = 1 - v, the camera's clip rectangle open, the sun shining down:
//   W1 (t49 and t50 unbound: equal to the unpatched shader on the three atlases, 0 values differ; must fail: t49 at
//   visibility 0), W2 (inside the first split, short of the far fade: lit atlas at v = 0 equals the unpatched shader on
//   the shadowed atlas, 0 values differ; control: the unpatched shader's lit and shadowed outputs differ), W2b (no split:
//   lit atlas at v = 0 equals the unpatched bytes with the site's component set to 0, 0 values differ; must fail: today's
//   comparisons form, or today's empty patch), W3 (v in 0.25 / 0.5 / 0.75, lit atlas: equal to the unpatched bytes with
//   the site's component set to v, max abs diff <= 1e-6; control: that reference at 0.5 moves the lit game > 1e-5),
//   W4 (the 16 M rows: today's scale, the site's two-component mask and the lowest component's select-1 source, fails W3
//   and W1; a create refusal counts and is named). The OIT rows write no render target: listed, not compared here.
// tests.exe <source root> <dumps folder> <golden tsv> golden|check
// tests.exe <source root> <dumps folder> <site_rows.tsv> warp [all]   (default: the M rows, the comparison rows and one
//   row a class, set and build; all: every site row)
#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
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
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twattila/forward_census_rows.h"
#include "ambient_patch.h"

namespace {

using Microsoft::WRL::ComPtr;

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

std::vector<uint8_t> ReadBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// The hashes of `name = {...};` (an array of uint32_t or of {.shader_hash = 0x...} rows) in `text`; an element
// `OTHER[n]` is OTHER's n-th hash in the same text.
std::vector<uint32_t> Hashes(const std::string& text, const std::string& name, const std::string& row_prefix) {
  const size_t at = text.find(name + " = {");
  if (at == std::string::npos) return {};
  const bool rows = !row_prefix.empty();
  const size_t end = text.find(rows ? "}};" : "};", at);
  const std::string block = text.substr(at, end - at);
  std::vector<uint32_t> hashes;
  const std::regex element(rows ? row_prefix + "([0-9A-Fa-f]{8})" : "0x([0-9A-Fa-f]{8})|([A-Z_]+)\\[(\\d+)\\]");
  for (auto match = std::sregex_iterator(block.begin(), block.end(), element); match != std::sregex_iterator(); ++match) {
    if ((*match)[1].matched) {
      hashes.push_back(static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)));
    } else {
      hashes.push_back(Hashes(text, (*match)[2], "").at(std::stoul((*match)[3])));
    }
  }
  return hashes;
}

uint64_t Fnv(std::span<const uint8_t> bytes) {
  uint64_t value = 0xCBF29CE484222325ull;
  for (const uint8_t byte : bytes) value = (value ^ byte) * 0x100000001B3ull;
  return value;
}

struct Row {
  std::string game;
  bool forward = false;
  uint32_t hash = 0;
  std::filesystem::path file;
  uint32_t colour_register = 1;
  bool declare_position = false;
  bool end_site = false;  // the add-on's S2 parameter (Attila's forward list)
};

std::string Output(const Row& row, bool declare_position, bool end_site) {
  if (row.file.empty()) return "nodump";
  const auto code = ReadBytes(row.file);
#ifdef PATCH_END_SITE
  const auto patched = ambient_patch::Patch(code, row.forward, row.colour_register, declare_position, end_site);
#else
  if (end_site) return "no S2 in this tree";
  const auto patched = ambient_patch::Patch(code, row.forward, row.colour_register, declare_position);
#endif
  if (patched.empty()) return "empty";
  return std::format("{} {:016X}", patched.size(), Fnv(patched));
}

std::string Key(const Row& row) { return std::format("{}\t{}\t{:08X}", row.game, row.forward ? "forward" : "sun", row.hash); }

#ifdef PATCH_END_SITE
constexpr UINT W = 32, H = 16;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11SamplerState> point_clamp, comparison;

// A reader of site_rows.tsv (gen_forward_census.py: the design lane's site lists, VANILLA and TDD, joined with the
// census): its set, its bytes, comparisons, the M form, the site's instruction ordinal and component, its class.
struct Reader {
  uint32_t hash = 0;
  std::string set;
  std::filesystem::path bytes;
  bool comparisons = false;
  bool m = false;
  uint32_t ordinal = 0;
  uint32_t component = 0;
  std::string kind;  // family, set and builds: one WARP row each by default
};

std::vector<Reader> Readers(const std::filesystem::path& site_rows) {
  std::vector<Reader> readers;
  std::ifstream in(site_rows);
  const std::regex row("^([0-9A-F]{8})\\t(\\w+)\\t([^\\t]+)\\t([01])\\t([01])\\t(\\d+)\\t([xyzw])\\t(.+)$");
  for (std::string line; std::getline(in, line);) {
    std::smatch match;
    if (!std::regex_match(line, match, row)) continue;
    readers.push_back({.hash = static_cast<uint32_t>(std::stoul(match[1], nullptr, 16)), .set = match[2], .bytes = match[3].str(),
                       .comparisons = match[4] == "1", .m = match[5] == "1", .ordinal = static_cast<uint32_t>(std::stoul(match[6])),
                       .component = static_cast<uint32_t>(std::string_view("xyzw").find(match[7].str()[0])), .kind = match[8]});
  }
  return readers;
}

// A program's instructions (past its declarations) by token position; `temps`: its dcl_temps count.
std::vector<size_t> Instructions(const std::vector<uint32_t>& tokens, uint32_t* temps) {
  size_t temps_at = 0;
  std::vector<size_t> list;
  for (size_t at = twattila::dxbc::internal::FirstInstruction(tokens, &temps_at); at != 0 && at < tokens.size();) {
    const size_t length = twattila::dxbc::Length(tokens, at);
    if (length == 0) return {};
    list.push_back(at);
    at += length;
  }
  *temps = (temps_at != 0) ? tokens[temps_at] : 0;
  return list;
}

// S2's scale in patched tokens (mul_sat rN.c, rN.c, rT.xxxx; rT the unpatched program's temp count) and the site before it.
struct Scale {
  size_t ordinal = SIZE_MAX;  // the site's
  size_t site_at = 0;
  size_t scale_at = 0;
  uint32_t component = 0;
};

Scale FindScale(const std::vector<uint32_t>& tokens, const std::vector<size_t>& list, uint32_t temp) {
  for (size_t index = 1; index < list.size(); ++index) {
    const size_t at = list[index];
    if ((tokens[at] & 0x7FF) == 56 && (tokens[at] & (1u << 13)) != 0 && ((tokens[at] >> 24) & 0x7F) == 7 && tokens[at + 5] == 0x00100006u
        && tokens[at + 6] == temp) {
      return {.ordinal = index - 1, .site_at = list[index - 1], .scale_at = at,
              .component = static_cast<uint32_t>(std::countr_zero((tokens[at + 1] >> 4) & 0xFu))};
    }
  }
  return {};
}

// The unpatched bytes with the site's component set to `value` right after it (mov rN.c, l(value)).
std::vector<uint8_t> Forced(std::span<const uint8_t> code, size_t ordinal, uint32_t component, float value) {
  auto program = twattila::dxbc::Read(code);
  auto& tokens = program.tokens;
  uint32_t temps = 0;
  const auto list = Instructions(tokens, &temps);
  const size_t site = list.at(ordinal);
  const std::array<uint32_t, 5> mov = {54u | (5u << 24), 2u | ((1u << component) << 4) | (1u << 20), tokens[site + 2],
                                       twattila::dxbc::IMMEDIATE_SCALAR, std::bit_cast<uint32_t>(value)};
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(site + twattila::dxbc::Length(tokens, site)), mov.begin(), mov.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return twattila::dxbc::Write(code, program);
}

// W4: S2's patch with today's scale instead (Patch before S2 at a site: the site's destination token, the source a
// select-1 of the mask's lowest component where it selects another: mul_sat r3.zw, r3.z, rT.xxxx).
std::vector<uint8_t> TodaysScale(std::span<const uint8_t> patched, uint32_t temp) {
  auto program = twattila::dxbc::Read(patched);
  auto& tokens = program.tokens;
  uint32_t temps = 0;
  const Scale scale = FindScale(tokens, Instructions(tokens, &temps), temp);
  if (scale.scale_at == 0) return {};
  const uint32_t dest = tokens[scale.site_at + 1];
  const uint32_t lowest = static_cast<uint32_t>(std::countr_zero((dest >> 4) & 0xFu));
  uint32_t source = tokens[scale.site_at + 3];
  const uint32_t read = ((source & 0xCu) == 0x8u) ? ((source >> 4) & 3u) : ((source >> (4 + 2 * lowest)) & 3u);
  if (read != lowest) source = (source & ~0xFFCu) | (2u << 2) | (lowest << 4);
  tokens[scale.scale_at + 1] = dest;
  tokens[scale.scale_at + 3] = source;
  return twattila::dxbc::Write(patched, program);
}

struct Buffer {
  UINT slot = 0;
  std::vector<uint8_t> bytes;
  std::map<std::string, UINT> offsets;
  void Put(const std::string& name, UINT offset, float value) {
    if (const auto at = offsets.find(name); at != offsets.end() && at->second + offset + 4 <= bytes.size()) {
      std::memcpy(bytes.data() + at->second + offset, &value, 4);
    }
  }
};

// One reader's frame from its reflection: a vertex shader feeding its inputs, its constants (random; shadowmap_PS's
// splits set per case), its bindings.
struct Frame {
  std::vector<D3D11_SHADER_INPUT_BIND_DESC> binds;
  std::vector<std::string> names;
  std::vector<Buffer> buffers;
  ComPtr<ID3D11VertexShader> vertex_shader;
  UINT targets = 0;
  // The fetch4 build reads the atlas's four channels as four depths (a plain sample): its atlas holds each value in all
  // four (an R32_FLOAT one gives 0, 0, 1 there, a part shadow on the lit atlas); the comparison builds need R32_FLOAT.
  bool replicate_atlas = false;
};

bool MakeFrame(std::span<const uint8_t> code, Frame* frame) {
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) return false;
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::string vs = "struct Out {\n  float4 position : SV_Position;\n";
  std::string body;
  for (UINT index = 0; index < shader_desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(index, &parameter);
    if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const std::string field = "v" + std::to_string(index);
    const std::string type = (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32)   ? "nointerpolation uint4 "
                             : (parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? "nointerpolation int4 "
                                                                                          : "float4 ";
    vs += "  " + type + field + " : " + parameter.SemanticName + std::to_string(parameter.SemanticIndex) + ";\n";
    // z runs along y (x along x): a test of x against z (the units' cut-outs) keeps about half the view.
    body += std::format("  o.{} = float4(ndc.x * {} + {}, ndc.y * {} - {}, 0.5 + 0.45 * ndc.y, {});\n", field, 0.8f - (0.03f * index),
                        0.01f * index, 0.7f + (0.02f * index), 0.01f * index, 1.f + (0.05f * index));
  }
  vs += "};\nOut main(uint id : SV_VertexID) {\n  Out o = (Out)0;\n  const float2 corner = float2((id << 1) & 2, id & 2);\n"
        "  const float2 ndc = corner * float2(2, -2) + float2(-1, 1);\n  o.position = float4(ndc, 0.5, 1);\n" + body + "  return o;\n}\n";
  ComPtr<ID3DBlob> vs_blob, errors;
  if (FAILED(D3DCompile(vs.data(), vs.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vs_blob, &errors))) return false;
  device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &frame->vertex_shader);
  for (UINT index = 0; index < shader_desc.OutputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetOutputParameterDesc(index, &parameter);
    if (parameter.SystemValueType == D3D_NAME_TARGET) frame->targets = std::max(frame->targets, parameter.Register + 1);
  }
  std::mt19937 rng(64 + shader_desc.InstructionCount);
  frame->binds.resize(shader_desc.BoundResources);
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    reflection->GetResourceBindingDesc(index, &frame->binds[index]);
    const auto& bind = frame->binds[index];
    frame->names.emplace_back(bind.Name);
    if (bind.Type != D3D_SIT_CBUFFER) continue;
    auto* constant_buffer = reflection->GetConstantBufferByName(bind.Name);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    constant_buffer->GetDesc(&buffer_desc);
    Buffer buffer{.slot = bind.BindPoint, .bytes = std::vector<uint8_t>(buffer_desc.Size)};
    for (UINT variable_index = 0; variable_index < buffer_desc.Variables; ++variable_index) {
      auto* variable = constant_buffer->GetVariableByIndex(variable_index);
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      variable->GetDesc(&variable_desc);
      D3D11_SHADER_TYPE_DESC type_desc = {};
      variable->GetType()->GetDesc(&type_desc);
      buffer.offsets[variable_desc.Name] = variable_desc.StartOffset;
      const bool integer = type_desc.Type == D3D_SVT_INT || type_desc.Type == D3D_SVT_UINT || type_desc.Type == D3D_SVT_BOOL;
      for (UINT offset = 0; offset + 4 <= variable_desc.Size; offset += 4) {
        // Integers 1 (counts, flags: no endless loop), floats random.
        const float value = std::uniform_real_distribution<float>(0.1f, 0.9f)(rng);
        const uint32_t one = 1;
        std::memcpy(buffer.bytes.data() + variable_desc.StartOffset + offset, integer ? static_cast<const void*>(&one) : &value, 4);
      }
    }
    frame->buffers.push_back(std::move(buffer));
  }
  return true;
}

ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, UINT layers, bool cube, DXGI_FORMAT format, const std::vector<float>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = layers, .Format = format, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                     .MiscFlags = cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u};
  const UINT texel = (format == DXGI_FORMAT_R32_FLOAT) ? 4 : 16;
  std::vector<D3D11_SUBRESOURCE_DATA> init(layers);
  for (UINT layer = 0; layer < layers; ++layer) {
    init[layer] = {.pSysMem = values.data() + (size_t{layer} * width * height * texel / 4), .SysMemPitch = width * texel};
  }
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, init.data(), &texture))) return {};
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

enum class Atlas : uint8_t { LIT, SHADOWED, HALF };
constexpr std::array<const char*, 4> ATLAS_NAMES = {"g_tShadowBuffer", "g_tShadowBuffer_SM50", "g_tHardShadowBuffer_SM41", "sHardShadowBuffer"};

// One draw over the W x H target: the atlas `atlas`, t49 at `occlusion` (< 0: unbound), t50 unbound, shadowmap_PS inside
// the first of four splits far from their fades (`in_range`) or with no split. Every target's values.
std::vector<float> Run(const Frame& frame, ID3D11PixelShader* shader, Atlas atlas, float occlusion, bool in_range) {
  std::array<ComPtr<ID3D11ShaderResourceView>, 64> views = {};
  std::array<ID3D11SamplerState*, 16> samplers = {};
  constexpr UINT ATLAS = 64;
  for (size_t index = 0; index < frame.binds.size(); ++index) {
    const auto& bind = frame.binds[index];
    if (bind.Type == D3D_SIT_SAMPLER) {
      samplers[bind.BindPoint] = ((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) ? comparison.Get() : point_clamp.Get();
      continue;
    }
    if (bind.Type != D3D_SIT_TEXTURE || bind.BindPoint >= views.size()) continue;
    const bool array = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY;
    if (std::ranges::find(ATLAS_NAMES, frame.names[index]) != ATLAS_NAMES.end()) {
      const UINT layers = array ? 4 : 1;
      const size_t channels = frame.replicate_atlas ? 4 : 1;
      std::vector<float> texels(size_t{ATLAS} * ATLAS * layers * channels);
      for (size_t at = 0; at < texels.size(); ++at) {
        const size_t texel = at / channels;
        const bool lit = (atlas == Atlas::LIT) || (atlas == Atlas::HALF && ((texel % ATLAS) + (texel / ATLAS)) % 2 == 0);
        texels[at] = lit ? 1e30f : -1e30f;
      }
      views[bind.BindPoint] = Texture(ATLAS, ATLAS, layers, false, frame.replicate_atlas ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32_FLOAT, texels);
      continue;
    }
    std::mt19937 rng(640 + static_cast<uint32_t>(index));
    const auto random = [&](size_t count) {
      std::vector<float> values(count);
      for (float& value : values) value = std::uniform_real_distribution<float>(0.f, 1.f)(rng);
      return values;
    };
    switch (bind.Dimension) {
      case D3D_SRV_DIMENSION_TEXTURE2D:
      case D3D_SRV_DIMENSION_TEXTURE2DARRAY:
        views[bind.BindPoint] = Texture(W, H, array ? 4 : 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, random(size_t{W} * H * 4 * (array ? 4 : 1)));
        break;
      case D3D_SRV_DIMENSION_TEXTURECUBE:
        views[bind.BindPoint] = Texture(8, 8, 6, true, DXGI_FORMAT_R32G32B32A32_FLOAT, random(size_t{8} * 8 * 4 * 6));
        break;
      case D3D_SRV_DIMENSION_TEXTURE3D: {
        const D3D11_TEXTURE3D_DESC desc = {.Width = 8, .Height = 8, .Depth = 8, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        const auto texels = random(size_t{8} * 8 * 8 * 4);
        const D3D11_SUBRESOURCE_DATA init = {.pSysMem = texels.data(), .SysMemPitch = 8 * 16, .SysMemSlicePitch = 8 * 8 * 16};
        ComPtr<ID3D11Texture3D> texture;
        device->CreateTexture3D(&desc, &init, &texture);
        device->CreateShaderResourceView(texture.Get(), nullptr, &views[bind.BindPoint]);
        break;
      }
      default:
        break;
    }
  }
  if (occlusion >= 0.f) {
    views[ambient_patch::MASK_SLOT] = Texture(W, H, 1, false, DXGI_FORMAT_R32_FLOAT, std::vector<float>(size_t{W} * H, occlusion));
  }
  std::vector<ComPtr<ID3D11Buffer>> made;
  for (Buffer buffer : frame.buffers) {
    buffer.Put("g_iSplitCount", 0, in_range ? 4.f : 0.f);
    for (UINT split = 0; split < 5; ++split) buffer.Put("g_split_distances", 16 * split, 1e6f * static_cast<float>(split));
    for (UINT split = 0; split < 4; ++split) {
      for (UINT component = 0; component < 4; ++component) {
        buffer.Put("g_split_uv_texture_bounds", (16 * split) + (4 * component), (component < 2) ? -1e30f : 1e30f);
      }
    }
    buffer.Put("g_fFadeRange", 0, 0.f);
    buffer.Put("g_fFadeRange", 4, 0.1f);
    // camera_VS_PS's clip rectangle (the forward passes discard outside it: min xy, max zw) open: the whole view.
    for (UINT component = 0; component < 4; ++component) buffer.Put("g_clip_rect", 4 * component, (component < 2) ? -1e30f : 1e30f);
    // The sun shines down (the light's direction y < 0: an up-facing surface is sun-lit, -sun_direction . n > 0; the
    // water's sun glint runs only there).
    for (const char* name : {"sun_direction", "g_shadow_light_direction"}) {
      buffer.Put(name, 0, 0.3f);
      buffer.Put(name, 4, -0.85f);
      buffer.Put(name, 8, 0.4f);
    }
    buffer.bytes.resize(std::max<size_t>(16, (buffer.bytes.size() + 15) / 16 * 16));
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(buffer.bytes.size()), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA init = {.pSysMem = buffer.bytes.data()};
    made.emplace_back();
    device->CreateBuffer(&desc, &init, &made.back());
    context->PSSetConstantBuffers(buffer.slot, 1, made.back().GetAddressOf());
  }
  D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                               .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  std::vector<ComPtr<ID3D11Texture2D>> textures(frame.targets);
  std::vector<ComPtr<ID3D11RenderTargetView>> targets(frame.targets);
  std::vector<ID3D11RenderTargetView*> raw_targets(frame.targets);
  const float clear[4] = {-7.f, -7.f, -7.f, -7.f};
  for (UINT index = 0; index < frame.targets; ++index) {
    device->CreateTexture2D(&desc, nullptr, &textures[index]);
    device->CreateRenderTargetView(textures[index].Get(), nullptr, &targets[index]);
    context->ClearRenderTargetView(targets[index].Get(), clear);
    raw_targets[index] = targets[index].Get();
  }
  std::array<ID3D11ShaderResourceView*, 64> raw_views = {};
  for (size_t index = 0; index < views.size(); ++index) raw_views[index] = views[index].Get();
  context->PSSetShaderResources(0, static_cast<UINT>(raw_views.size()), raw_views.data());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->OMSetRenderTargets(frame.targets, raw_targets.data(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(W), .Height = static_cast<float>(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(frame.vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  std::vector<float> values;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  for (UINT index = 0; index < frame.targets; ++index) {
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->CopyResource(staging.Get(), textures[index].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    const size_t at = values.size();
    values.resize(at + (size_t{W} * H * 4));
    for (UINT y = 0; y < H; ++y) {
      std::memcpy(values.data() + at + (size_t{y} * W * 4), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), W * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  context->ClearState();
  context->Flush();
  return values;
}

// Values that differ (bit for bit) and the largest difference (a NaN against a number: infinite).
struct Apart {
  uint64_t values = 0;
  double largest = 0.0;
};

Apart Compare(const std::vector<float>& a, const std::vector<float>& b) {
  Apart apart;
  if (a.size() != b.size() || a.empty()) return {.values = UINT64_MAX, .largest = INFINITY};
  for (size_t at = 0; at < a.size(); ++at) {
    if (std::memcmp(&a[at], &b[at], 4) == 0) continue;
    ++apart.values;
    const double difference = (std::isnan(a[at]) || std::isnan(b[at])) ? INFINITY : std::fabs(static_cast<double>(a[at]) - b[at]);
    apart.largest = std::max(apart.largest, difference);
  }
  return apart;
}

ComPtr<ID3D11PixelShader> Shader(std::span<const uint8_t> code) {
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))) return {};
  return shader;
}

int Warp(const std::filesystem::path& site_rows, bool all) {
  if (FAILED(D3D11CreateDevice(tw_test::Adapter(true).Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                               nullptr, &context))) {
    std::printf("no WARP device: FAIL\n");
    return 1;
  }
  D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &point_clamp);
  sampler_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
  sampler_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
  device->CreateSamplerState(&sampler_desc, &comparison);
  const auto readers = Readers(site_rows);
  int failures = 0;
  uint32_t sites = 0, warp_rows = 0, oit = 0, census_readers = 0;
  std::string unproven;  // the census's readers with no site row (no site proof)
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    if (row.kind != twattila::forward_census::ForwardKind::READER) continue;
    ++census_readers;
    if (std::ranges::none_of(readers, [&row](const Reader& reader) { return reader.hash == row.hash; })) unproven += std::format(" {:08X}", row.hash);
  }
  std::set<std::string> classes;  // one row a class, set and build
  std::map<std::string, uint32_t> per_set;  // the site rows at their site, by set
  for (const auto& reader : readers) {
    const auto code = ReadBytes(reader.bytes);
    if (code.empty()) {
      std::printf("  %08X: no bytes at %s: FAIL\n", reader.hash, reader.bytes.string().c_str());
      ++failures;
      continue;
    }
    const auto patched = ambient_patch::Patch(code, true, 1, true, true);
    const auto original = twattila::dxbc::Read(code);
    uint32_t temps = 0;
    const auto original_list = Instructions(original.tokens, &temps);
    const auto patched_program = twattila::dxbc::Read(patched);
    uint32_t patched_temps = 0;
    const auto patched_list = Instructions(patched_program.tokens, &patched_temps);
    const Scale scale = patched.empty() ? Scale{} : FindScale(patched_program.tokens, patched_list, temps);
    // The loads before the game's first instruction: rT's four, rC's three more where t50 is declared.
    bool tint = false;
    for (size_t at = 2; !patched_list.empty() && at < patched_list.front(); at += twattila::dxbc::Length(patched_program.tokens, at)) {
      tint = tint || ((patched_program.tokens[at] & 0x7FF) == 88 && patched_program.tokens[at + 2] == ambient_patch::TINT_SLOT);
    }
    const size_t loads = tint ? 7 : 4;
    const uint32_t expected = reader.ordinal;
    const bool site = scale.ordinal != SIZE_MAX && scale.ordinal >= loads && scale.ordinal - loads == expected
                      && scale.component == reader.component && expected < original_list.size()
                      && std::equal(original.tokens.begin() + static_cast<ptrdiff_t>(original_list[expected]),
                                    original.tokens.begin() + static_cast<ptrdiff_t>(original_list[expected] + twattila::dxbc::Length(original.tokens, original_list[expected])),
                                    patched_program.tokens.begin() + static_cast<ptrdiff_t>(scale.site_at));
    sites += site ? 1 : 0;
    per_set[reader.set] += site ? 1 : 0;
    if (!site) {
      std::printf("  site %08X %s: S2's at %zd .%c, site_flow's ordinal %u .%c: FAIL\n", reader.hash, reader.set.c_str(),
                  scale.ordinal == SIZE_MAX ? -1 : static_cast<ptrdiff_t>(scale.ordinal - loads), "xyzw"[scale.component], expected,
                  "xyzw"[reader.component]);
      ++failures;
      continue;
    }
    // WARP: the M rows, the comparison rows, one row a class, set and build; or all.
    const std::string& kind = reader.kind;
    if (!(all || reader.m || reader.comparisons || classes.insert(kind).second)) continue;
    Frame frame;
    if (!MakeFrame(code, &frame)) {
      std::printf("  %08X: no frame: FAIL\n", reader.hash);
      ++failures;
      continue;
    }
    if (frame.targets == 0) {
      ++oit;
      continue;
    }
    frame.replicate_atlas = kind.find("fetch4/") != std::string::npos;
    ++warp_rows;
    const auto game = Shader(code);
    const auto ours = Shader(patched);
    const auto todays = ambient_patch::Patch(code, true, 1, true, false);
    const auto todays_shader = Shader(todays);
    std::array<ComPtr<ID3D11PixelShader>, 4> forced;  // v = 0, 0.25, 0.5, 0.75
    for (size_t index = 0; index < forced.size(); ++index) {
      forced[index] = Shader(Forced(code, expected, reader.component, 0.25f * static_cast<float>(index)));
    }
    if (!game || !ours || std::ranges::any_of(forced, [](const auto& shader) { return !shader; })) {
      std::printf("  %08X: a shader not made: FAIL\n", reader.hash);
      ++failures;
      continue;
    }
    std::vector<std::string> notes;
    const auto fail = [&](const std::string& note) {
      notes.push_back(note);
      ++failures;
    };
    // W1: unbound, three atlases; must fail: visibility 0.
    for (const Atlas atlas : {Atlas::LIT, Atlas::SHADOWED, Atlas::HALF}) {
      const Apart apart = Compare(Run(frame, ours.Get(), atlas, -1.f, true), Run(frame, game.Get(), atlas, -1.f, true));
      if (apart.values != 0) fail(std::format("W1 atlas {}: {} values differ", static_cast<int>(atlas), apart.values));
    }
    const auto game_lit = Run(frame, game.Get(), Atlas::LIT, -1.f, true);
    if (Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f, true), game_lit).values == 0) fail("W1 CONTROL: t49 at visibility 0 equal");
    // W2: in range, v = 0 on a lit atlas against the shadowed atlas; control: the inputs reach the shadow.
    const auto game_shadowed = Run(frame, game.Get(), Atlas::SHADOWED, -1.f, true);
    if (Compare(game_lit, game_shadowed).values == 0) {
      // What the frame gives instead: values left at the clear (-7: discarded or unwritten), not finite, the first.
      const auto cleared = std::ranges::count(game_lit, -7.f);
      const auto odd = std::ranges::count_if(game_lit, [](float value) { return !std::isfinite(value); });
      fail(std::format("W2 CONTROL: lit and shadowed atlas alike (the inputs miss the shadow: {} of {} values cleared, {} not finite, first {})",
                       cleared, game_lit.size(), odd, game_lit.empty() ? 0.f : game_lit[0]));
    } else if (const Apart apart = Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f, true), game_shadowed); apart.values != 0) {
      fail(std::format("W2: {} values differ", apart.values));
    }
    // W2b: no split, v = 0 on a lit atlas against the site set to 0; must fail: today's form (comparisons or empty).
    const auto forced_zero = Run(frame, forced[0].Get(), Atlas::LIT, -1.f, false);
    if (const Apart apart = Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f, false), forced_zero); apart.values != 0) {
      fail(std::format("W2b: {} values differ", apart.values));
    }
    const auto todays_out = Run(frame, todays_shader ? todays_shader.Get() : game.Get(), Atlas::LIT, todays_shader ? 1.f : -1.f, false);
    if (Compare(todays_out, forced_zero).values == 0) fail(std::format("W2b CONTROL: today's {} equal", todays_shader ? "comparisons form" : "empty patch"));
    // W3: v = 0.25, 0.5, 0.75 against the site set to v.
    for (size_t index = 1; index < forced.size(); ++index) {
      const float v = 0.25f * static_cast<float>(index);
      const Apart apart = Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f - v, true), Run(frame, forced[index].Get(), Atlas::LIT, -1.f, true));
      if (apart.largest > 1e-6) fail(std::format("W3 v {}: {} values differ, at most {:.3g}", v, apart.values, apart.largest));
    }
    // Control: the reference moves by more than ten times W3's tolerance at v = 0.5 (W3's pass is not within its noise).
    if (const double moved = Compare(Run(frame, forced[2].Get(), Atlas::LIT, -1.f, true), game_lit).largest; moved <= 1e-5) {
      fail(std::format("W3 CONTROL: the reference at v 0.5 moves the lit game by {:.3g} only (<= 1e-5)", moved));
    }
    // W4 (the M rows): today's scale fails W3 and W1.
    if (reader.m) {
      const auto today = Shader(TodaysScale(patched, temps));
      if (!today) {
        notes.push_back("W4: today's scale refused at create (counts as its failure)");
      } else {
        bool w3_fails = false;
        for (size_t index = 1; index < forced.size(); ++index) {
          const float v = 0.25f * static_cast<float>(index);
          w3_fails = w3_fails || Compare(Run(frame, today.Get(), Atlas::LIT, 1.f - v, true), Run(frame, forced[index].Get(), Atlas::LIT, -1.f, true)).largest > 1e-6;
        }
        const bool w1_fails = Compare(Run(frame, today.Get(), Atlas::LIT, -1.f, true), game_lit).values != 0;
        if (!w3_fails) fail("W4: today's scale passes W3");
        notes.push_back(std::format("W4: today's scale fails W3 {}, W1 {}", w3_fails ? "yes" : "NO", w1_fails ? "yes" : "no"));
      }
    }
    std::string text = notes.empty() ? "W1 W2 W2b W3 pass" : "";
    for (const auto& note : notes) text += note + "; ";
    std::printf("  %08X %s%s%s: %s\n", reader.hash, reader.m ? "M " : "", reader.comparisons ? "cmp " : "", kind.c_str(), text.c_str());
  }
  // Every reader of the census (forward_census_rows.h, both sets) needs its site row; every site row is a census reader
  // of its own set.
  for (const auto& reader : readers) {
    const auto row = std::ranges::lower_bound(twattila::forward_census::FORWARD_ROWS, reader.hash, {}, &twattila::forward_census::ForwardRow::hash);
    if (row == twattila::forward_census::FORWARD_ROWS.end() || row->hash != reader.hash || row->kind != twattila::forward_census::ForwardKind::READER
        || (row->set == twattila::forward_census::ForwardSet::TDD) != (reader.set == "TDD")) {
      std::printf("  site row %08X %s: no reader of that set in the census: FAIL\n", reader.hash, reader.set.c_str());
      ++failures;
    }
  }
  if (!unproven.empty()) {
    std::printf("Site proof: %zu of the census's %u readers have no site row: FAIL:%s\n", unproven.size() / 9, census_readers, unproven.c_str());
    ++failures;
  }
  std::printf("Site: %u of %u census readers at site_flow.py's site (%zu site rows;", sites, census_readers, readers.size());
  for (const auto& [set, count] : per_set) std::printf(" %s %u", set.c_str(), count);
  std::printf(")\n");
  std::printf("WARP: %u rows (%u OIT rows without a render target not compared)\n", warp_rows, oit);
  std::printf("S2 WARP: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const std::filesystem::path repo = argv[1], dumps = argv[2], golden_path = argv[3];
  const std::string mode = argv[4];
#ifdef PATCH_END_SITE
  if (mode == "warp") return Warp(golden_path, argc > 5 && std::string(argv[5]) == "all");
#endif
  const std::string attila_rt = ReadText(repo / "src/games/twattila/rt_scene.hpp");
  std::vector<Row> rows;
  for (const char* game : {"twattila", "twpharaohdynasties", "twrome2", "twthronesofbritannia", "twtroy", "twwarhammer",
                           "twwarhammer2", "twwarhammer3"}) {
    const std::string text = ReadText(repo / "src/games" / game / "addon.cpp");
    if (text.find("screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS)") == std::string::npos) {
      std::printf("%s: no screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS): FAIL (update the test)\n", game);
      return 1;
    }
    uint32_t colour_register = 1;
    if (std::smatch match; std::regex_search(text, match, std::regex("screen_space_shadows::sun_colour_register = (\\d+);"))) {
      colour_register = std::stoul(match[1]);
    }
    std::map<uint32_t, std::filesystem::path> files;
    for (const auto& found : std::filesystem::directory_iterator(dumps / (std::string("dump_shader_") + game + "_pack") / "cso")) {
      const auto name = found.path().filename().string();
      if (name.starts_with("0x") && name.find(".ps_") == 10 && name.ends_with(".cso")) {
        files[static_cast<uint32_t>(std::stoul(name.substr(2, 8), nullptr, 16))] = found.path();
      }
    }
    const auto file = [&](uint32_t hash) { return files.contains(hash) ? files[hash] : std::filesystem::path(); };
    for (const uint32_t hash : Hashes(text, "LIGHT_BOUNCE_DRAWS", "\\{\\.shader_hash = 0x")) {
      rows.push_back({.game = game, .hash = hash, .file = file(hash), .colour_register = colour_register});
    }
    // Each forward list: PatchForwardShadows(<list>[, declare_position[, end_site]]); ATTILA64 as the 64-bit add-on has it.
    const std::regex call("screen_space_shadows::PatchForwardShadows\\(([\\w:]+)(, (true|false|ATTILA64))?(, (true|false|ATTILA64))?\\);");
    for (auto found = std::sregex_iterator(text.begin(), text.end(), call); found != std::sregex_iterator(); ++found) {
      const std::string list = (*found)[1];
      const bool in_rt_scene = list.starts_with("twattila::rt_scene::");
      for (const uint32_t hash : Hashes(in_rt_scene ? attila_rt : text, list.substr(list.rfind(':') + 1), "")) {
        rows.push_back({.game = game, .forward = true, .hash = hash, .file = file(hash), .colour_register = colour_register,
                        .declare_position = (*found)[3] == "true" || (*found)[3] == "ATTILA64",
                        .end_site = (*found)[5] == "true" || (*found)[5] == "ATTILA64"});
      }
    }
  }

  // Shogun 2 patches with its own screen_space_shadows (twshogun2::), none of its shaders goes through this Patch.
  if (ReadText(repo / "src/games/twshogun2completeedition/addon.cpp").find("twattila::screen_space_shadows::") != std::string::npos) {
    std::printf("twshogun2completeedition calls twattila::screen_space_shadows: FAIL (add its lists to the test)\n");
    return 1;
  }

  int failures = 0;
  // A golden row: its key, the declare_position it was patched with, its output.
  if (mode == "golden") {
    std::ofstream out(golden_path, std::ios::binary);
    std::map<std::string, std::array<int, 3>> counts;  // patched, empty, no dump
    for (const auto& row : rows) {
      const auto output = Output(row, row.declare_position, false);
      out << Key(row) << '\t' << int{row.declare_position} << '\t' << output << '\n';
      ++counts[row.game + (row.forward ? " forward" : " sun")][output == "empty" ? 1 : output == "nodump" ? 2 : 0];
    }
    for (const auto& [list, count] : counts) std::printf("  %s: %d patched, %d empty, %d not in the dump\n", list.c_str(), count[0], count[1], count[2]);
    std::printf("W0 golden: %zu rows written\n", rows.size());
    return 0;
  }
  std::map<std::string, std::pair<bool, std::string>> golden;
  {
    std::ifstream in(golden_path, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
      const size_t output = line.rfind('\t');
      const size_t declare = line.rfind('\t', output - 1);
      golden[line.substr(0, declare)] = {line[declare + 1] == '1', line.substr(output + 1)};
    }
  }
  if (golden.size() != rows.size() || !std::ranges::all_of(rows, [&](const Row& row) { return golden.contains(Key(row)); })) {
    std::printf("W0: %zu golden rows, %zu now, not the same rows: FAIL\n", golden.size(), rows.size());
    return 1;
  }
  // S2's parameter off, the golden run's arguments: every row as before.
  int same = 0;
  for (const auto& row : rows) {
    const auto& [declare_position, before] = golden[Key(row)];
    const auto now = Output(row, declare_position, false);
    if (before == now) {
      ++same;
    } else {
      std::printf("  W0 off %s: %s, golden %s: FAIL\n", Key(row).c_str(), now.c_str(), before.c_str());
      ++failures;
    }
  }
  std::printf("W0 S2 off: %d of %zu rows as golden\n", same, rows.size());
  // The add-ons' own arguments: only the three shipped water rows change.
  const std::set<std::string> expected = {"twattila\tforward\tC9FBACCB", "twattila\tforward\t2E9F5935", "twattila\tforward\t05A111E1"};
  std::set<std::string> changed;
  for (const auto& row : rows) {
    const std::string& before = golden[Key(row)].second;
    const auto now = Output(row, row.declare_position, row.end_site);
    if (before != now) {
      changed.insert(Key(row));
      std::printf("  W0 as installed %s: %s (golden %s)%s\n", Key(row).c_str(), now.c_str(), before.c_str(),
                  expected.contains(Key(row)) && now != "empty" ? "" : ": FAIL");
      if (!expected.contains(Key(row)) || now == "empty") ++failures;
    }
  }
  for (const auto& key : expected) {
    if (!changed.contains(key)) {
      std::printf("  W0 as installed %s: as golden (S2 must move it): FAIL\n", key.c_str());
      ++failures;
    }
  }
  // Must fail: Thrones' C9FBACCB with Attila's parameter on.
  const auto thrones = std::ranges::find_if(rows, [](const Row& row) { return row.game == "twthronesofbritannia" && row.forward && row.hash == 0xC9FBACCB; });
  if (thrones == rows.end() || Output(*thrones, thrones->declare_position, true) == golden[Key(*thrones)].second) {
    std::printf("W0 CONTROL: Thrones' C9FBACCB with S2 on as golden (the test cannot see S2): FAIL\n");
    ++failures;
  } else {
    std::printf("W0 CONTROL: Thrones' C9FBACCB with S2 on differs from golden (as it must)\n");
  }
  std::printf("W0: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
