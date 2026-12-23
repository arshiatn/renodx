// Pharaoh's and Troy's (/DTROY) soldiers' and branches' cut-outs in the rays (rt_cut_outs.hpp), on the games' own bytes:
// 1. CUT_OUT_MASKS against twattila/pixel_coverage.hpp's ClassifyCoverage over every listed pixel shader: masked by that slot's
//    alpha at TEXCOORD1.xy as it comes, its cut-off 0.5 or 128 / 255 (or none it can tell: its row's 0.5), and the row's
//    own limit the same number; and no deferred pixel shader of the packs that cuts so is missing (TestPacks). PLANTED FAULTS, each to be found: every row with the next slot, against another UV, with a
//    limit of 0.3333; a solid shader's row.
// 2. The capture versions with a UV (rt_capture_unit*_cut_out, rt_capture_branch_cut_out) and the shadow pass's geometry shaders
//    (rt_outside_view_*_uv) streamed out from random vertices, against the game's vertex shaders: the capture's world x the camera is
//    the game's SV_Position, the shadow pass's world is its own, the UV the game's TEXCOORD1.xy as halves. PLANTED FAULTS: the
//    versions without a UV (the add-ons before); the triangles in the view (all collapsed: one corner's UV three times).
// tests.exe <the game's dumped csos> <the add-on's built csos>
#include <d3dcompiler.h>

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
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

#ifdef TROY
#include "src/games/twtroy/rt_cut_outs.hpp"
namespace game = twtroy;
#else
#include "src/games/twpharaohdynasties/rt_cut_outs.hpp"
namespace game = twpharaohdynasties;
#endif
#include "src/games/twpharaohdynasties/rt_outside_view_branch_gs.h"
#include "src/games/twpharaohdynasties/rt_outside_view_branch_uv_gs.h"
#include "src/games/twpharaohdynasties/rt_outside_view_unit_gs.h"
#include "src/games/twpharaohdynasties/rt_outside_view_unit_uv_gs.h"
#include "src/games/twpharaohdynasties/rt_outside_view_world_gs.h"
#include "src/games/twwarhammer2/rt_outside_view_world_uv_gs.h"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "Cut-outs test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

namespace {

namespace core = twattila::rt_scene::internal;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A limit of plain numbers as the mask's value it keeps from; NaN: not known, or worked out from constants.
double Cutoff(const twattila::rt_scene::MaskLimit& limit) {
  if (limit.steps.empty() || !limit.registers.empty()) return NAN;
  const auto number = [&](uint8_t step) {
    return limit.steps[step].operation == twattila::rt_scene::MaskSteps::Operation::NUMBER ? static_cast<double>(std::bit_cast<float>(limit.steps[step].number)) : NAN;
  };
  return -number(limit.offset) / number(limit.factor);
}

// Pharaoh's siege cloth reads its mask at the UV x tex_1_tiling + tex_1_offset; the 14 materials with it (models.pack) all have 1, 1 and
// 0, 0: the UV as it comes.
constexpr uint32_t CLOTH = 0x5277CF9F;

// The deferred pixel shaders that cut by an alpha at TEXCOORD1.xy and are no row of CUT_OUT_MASKS, each read.
constexpr auto NOT_LISTED = std::to_array<uint32_t>({
#ifdef TROY
    // Leaves, grass, far trees, campaign trees and vegetation, sprite soldiers: their vertex shaders' own rows have the mask, or
    // they are in no scene row.
    0x07295514, 0x07430F8F, 0x3372DE0B, 0x39FCF63B, 0x3A2BF49B, 0x41F9FEED, 0x4D82DBF1, 0x56EFB193, 0x5C9E5D24, 0x6B93F8A7, 0x6DA297BD, 0x9F6D9081,
    0xA50259E4, 0xA6D82BAF, 0xAC2D3299, 0xC7FDC209, 0xFCE1EAEC,
    0x719AFA63,              // rigid_default_alpha_blood: no material has it
    0x303DBB2C,              // rigid_building_emissive_alpha: one effect's coin
    0x5395F751, 0xABF3E670,  // the pixel selection's
    0x15D5B5FF, 0x77BE10A8,  // the editor's geometry's depth, the sails' (a rip mask beside it)
    0x7AAC6864, 0xD1E0B3B2,  // the sky's cylinder, a UI sprite
#else
    0x1BBF01F1, 0x3DE66666, 0x5FC6C4AF, 0x6622ADC5, 0x6CA31B12, 0x845A60CB, 0xA1024B69, 0xB97AD7BC, 0xC7350ED5, 0xE3063445, 0xE4D479E4, 0xE924C902,
    0xEF14ED18,                          // leaves, grass, far trees, campaign trees and vegetation, sprite soldiers: as Troy's
    0x44F3A60F,                          // rigid_default_alpha_blood: no material has it
    0xD2F425C0,                          // rigid_building_emissive_alpha: one effect's coin
    0x513B20B4,                          // rigid_default_alpha_colorise_2uv: every material's alpha is all white
    0xB15713D0,                          // banners_standard_dynamic: no shadow in the game
    0x3FB5C1AF, 0x3B89397B,              // battle_cloth_wind: its vertex shader is in no scene row
    0x0842DFD4, 0x538067F6,              // terrain blends (the ground)
    0xEC9B35CB, 0x5FB207E8,              // the pixel selection's
    0x15D5B5FF, 0xADFB28F5,              // the editor's geometry's depth, the sails' (a rip mask beside it)
    0xA5E84270, 0x57092D5B,              // the sky's cylinder, a UI sprite
#endif
});

// What is wrong with a row for the shader it names ("": nothing).
std::string Fault(const twattila::rt_scene::PixelMask& mask, const core::PixelCoverage& coverage, UINT uv_index, double limit) {
  if (coverage.coverage != core::Coverage::MASKED) return coverage.coverage == core::Coverage::SOLID ? "solid" : "left out";
  if (coverage.mask_slot != mask.slot || coverage.mask_channel != 3) return std::format("cut by t{}, channel {}", coverage.mask_slot, coverage.mask_channel);
  if (coverage.uv_semantic != "TEXCOORD" || coverage.uv_index != uv_index || coverage.uv_component != 0
      || (!coverage.transform.steps.empty() && mask.pixel_shader != CLOTH)) {
    return std::format("its UV {}{} + {}{}", coverage.uv_semantic, coverage.uv_index, coverage.uv_component, coverage.transform.steps.empty() ? "" : ", moved");
  }
  const double own = coverage.limit.steps.empty() ? 0.5 : Cutoff(coverage.limit);
  // A float's rounding.
  if (!(std::abs(own - limit) <= 1e-6)) return std::format("cut at {}, not {}", own, limit);
  return {};
}

// Every deferred pixel shader of the packs that cuts by a texture's alpha at TEXCOORD1.xy is in the table or in NOT_LISTED, and
// nothing of NOT_LISTED is gone or in the table too. Deferred: a shader model 5 build whose name in names.tsv (beside the csos: hash,
// pack, file, number) is no forward light, overlay, MSAA or UI one. PLANTED FAULT: the table without its first row.
void TestPacks(const std::string& game_folder) {
  const std::span masks = game::rt_cut_outs::CUT_OUT_MASKS;
  const auto has_row = [](std::span<const twattila::rt_scene::PixelMask> rows, uint32_t hash) {
    return std::ranges::find(rows, hash, &twattila::rt_scene::PixelMask::pixel_shader) != rows.end();
  };
  int listed = 0;
  int left_out = 0;
  std::set<uint32_t> shaders;
  constexpr std::string_view ENTRY = "_sm_5_0__ps_";
  constexpr std::array<std::string_view, 7> OTHERS = {"forward_lighting", "overlay", "_ms.fxc", "main_ui", "ps40_main", "ps_main.fxc", "ps40_alpha_test.fxc"};
  std::ifstream names(std::filesystem::path(game_folder).parent_path() / "names.tsv");
  for (std::string line; std::getline(names, line);) {
    const size_t entry = line.find(ENTRY);
    if (entry == std::string::npos) continue;
    const std::string_view name = std::string_view(line).substr(entry);
    if (std::ranges::any_of(OTHERS, [&](std::string_view other) { return name.find(other) != std::string_view::npos; })) continue;
    shaders.insert(std::stoul(line.substr(2, 8), nullptr, 16));
  }
  CHECK(shaders.size() > 500, "%zu deferred pixel shaders named", shaders.size());
  std::vector<uint32_t> first_row_gone;
  for (const uint32_t hash : shaders) {
    const std::vector<uint8_t> code = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", game_folder, hash));
    if (code.empty()) continue;  // named and in no pack folder
    const core::PixelCoverage coverage = core::ClassifyCoverage(code);
    if (coverage.coverage != core::Coverage::MASKED || coverage.mask_channel != 3 || coverage.uv_semantic != "TEXCOORD" || coverage.uv_index != 1 || coverage.uv_component != 0) continue;
    const bool in_table = has_row(masks, hash);
    const bool named = std::ranges::find(NOT_LISTED, hash) != NOT_LISTED.end();
    CHECK(in_table != named, "%08X: %s", hash, in_table ? "in the table and in NOT_LISTED" : "cuts at TEXCOORD1.xy and is in no list");
    listed += in_table ? 1 : 0;
    left_out += named ? 1 : 0;
    if (!named && !has_row(masks.subspan(1), hash)) first_row_gone.push_back(hash);
  }
  CHECK(left_out == static_cast<int>(NOT_LISTED.size()), "%d of NOT_LISTED's %zu cut at TEXCOORD1.xy", left_out, NOT_LISTED.size());
  CHECK(first_row_gone == std::vector{masks.front().pixel_shader}, "PLANTED: %zu found without the first row", first_row_gone.size());
  std::printf("1b %zu deferred pixel shaders in the packs: %d that cut at TEXCOORD1.xy in the table, %d not listed by name; PLANTED without the first row found\n", shaders.size(), listed, left_out);
}

void TestTable(const std::string& game_folder) {
  const auto& masks = game::rt_cut_outs::CUT_OUT_MASKS;
  int unknown = 0;
  int at_half = 0;
  int at_fifth = 0;
  std::array<int, 3> missed = {};
  for (const auto& mask : masks) {
    const auto code = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", game_folder, mask.pixel_shader));
    CHECK(!code.empty(), "%08X: no such pixel shader", mask.pixel_shader);
    if (code.empty()) continue;
    const core::PixelCoverage coverage = core::ClassifyCoverage(code);
    const double limit = (mask.limit != nullptr ? Cutoff(*mask.limit) : 0.5);
    const std::string fault = Fault(mask, coverage, 1, limit);
    CHECK(fault.empty(), "%08X: %s", mask.pixel_shader, fault.c_str());
    if (coverage.limit.steps.empty()) ++unknown;
    if (Cutoff(coverage.limit) == 0.5) ++at_half;
    if (std::abs(Cutoff(coverage.limit) - 0.2) < 1e-6) ++at_fifth;
    auto wrong_slot = mask;
    ++wrong_slot.slot;
    missed[0] += Fault(wrong_slot, coverage, 1, limit).empty() ? 1 : 0;
    missed[1] += Fault(mask, coverage, 0, limit).empty() ? 1 : 0;
    missed[2] += Fault(mask, coverage, 1, 0.3333).empty() ? 1 : 0;
  }
#ifdef TROY
  constexpr uint32_t SOLID_SHADER = 0x1B160AD5;
#else
  constexpr uint32_t SOLID_SHADER = 0xEF5DAF67;
#endif
  const auto solid = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", game_folder, SOLID_SHADER));
  CHECK(!solid.empty() && !Fault({.pixel_shader = SOLID_SHADER}, core::ClassifyCoverage(solid), 1, 0.5).empty(), "PLANTED: the solid %08X passes as a cut-out", SOLID_SHADER);
  CHECK(missed == (std::array<int, 3>{}), "PLANTED: not found with the next slot %d, another UV %d, a limit of 0.3333 %d", missed[0], missed[1], missed[2]);
  std::printf("1 %zu masks: each its shader's own texture, alpha and UV; cut at 0.5 %d, at 128 / 255 %d, at 0.2 %d, no plain limit %d; the four planted faults found in all\n",
              masks.size(), at_half, static_cast<int>(masks.size()) - at_half - at_fifth - unknown, at_fifth, unknown);
}

struct Random {
  uint32_t seed = 4242;
  float operator()(float low, float high) {
    seed = seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.f;
  }
};

ComPtr<ID3D11Buffer> Buffer(const void* data, size_t bytes, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, data != nullptr ? &initial : nullptr, &buffer);
  return buffer;
}

constexpr UINT MAP = 64;
template <typename T>
ComPtr<ID3D11ShaderResourceView> Map(DXGI_FORMAT format, const std::vector<T>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {MAP, MAP, 1, 1, format, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = static_cast<UINT>(texels.size() * sizeof(T) / MAP)};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (SUCCEEDED(device->CreateTexture2D(&desc, &initial, &texture))) device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

enum class Kind : uint8_t { UNIT, BRANCH, WORLD };  // WORLD: the props and campaign trees
struct Case {
  uint32_t hash = 0;
  Kind kind = Kind::UNIT;
  const char* capture = nullptr;  // its capture version's name; null: a shadow pass's, through the geometry shader
};
#ifdef TROY
constexpr std::array CASES = std::to_array<Case>({
    {0x5D27A793, Kind::UNIT, "rt_capture_unit"}, {0x26A41B7D, Kind::UNIT, "rt_capture_unit_4_bones"}, {0xB9B62F83, Kind::UNIT, "rt_capture_unit_dismember"},
    {0x3CEE34E8, Kind::UNIT, "rt_capture_unit_4_bones_dismember"}, {0xEE95696C, Kind::UNIT, "rt_capture_unit_4_bones_fur"},
    {0x5E788ED3, Kind::BRANCH, "rt_capture_branch"},
    {0xCB8BA7B6}, {0xAEE2A80A}, {0x8624BF7C}, {0xB6BC2496}, {0x4215C70C, Kind::BRANCH}, {0x83A7A039, Kind::WORLD},
});
#else
constexpr std::array CASES = std::to_array<Case>({
    {0xFF969484, Kind::UNIT, "rt_capture_unit"}, {0x4A716936, Kind::UNIT, "rt_capture_unit_4_bones"}, {0x475A8CDF, Kind::UNIT, "rt_capture_unit_dismember"},
    {0x07936F02, Kind::UNIT, "rt_capture_unit_4_bones_dismember"}, {0x621E86DD, Kind::UNIT, "rt_capture_unit_4_bones_fur"},
    {0xF81881EB, Kind::UNIT, "rt_capture_unit_8_bones"}, {0x4A82B8C2, Kind::BRANCH, "rt_capture_branch"},
    {0xBC8DA38B}, {0xABD5FCB0}, {0x731EF7DD}, {0x039A9620}, {0x6EBC9C88}, {0xA418E122}, {0x89730241}, {0x7C4E83E6}, {0x8607E8D6}, {0x3AEBF04A},
    {0x5AFB107C, Kind::BRANCH}, {0xDC5FE525, Kind::WORLD}, {0x85086BAE, Kind::WORLD},
});
#endif
constexpr UINT VERTICES = 3 * 256;

struct Input {
  std::string semantic;
  UINT index = 0;
  DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT;
};

// The inputs of `code`'s signature, system values aside.
std::vector<Input> Inputs(const std::vector<uint8_t>& code) {
  std::vector<Input> inputs;
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection));
  if (reflection == nullptr) return inputs;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT at = 0; at < desc.InputParameters; ++at) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(at, &input);
    if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
    inputs.push_back({input.SemanticName, input.SemanticIndex, input.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT});
  }
  return inputs;
}

// The bones' place in `inputs`: the UV's input (two components wide) comes third with two bones, fourth with four, fifth with eight.
std::vector<float> Vertices(const Case& test, const std::vector<Input>& inputs, Random* random) {
  const auto has = [&](std::string_view semantic, UINT index, DXGI_FORMAT format) {
    return std::ranges::any_of(inputs, [&](const Input& input) { return input.semantic == semantic && input.index == index && input.format == format; });
  };
  const bool eight_bones = has("POSITION", 1, DXGI_FORMAT_R32G32B32A32_UINT);
  const bool four_bones = !eight_bones && has("POSITION", 6, DXGI_FORMAT_R32G32B32A32_FLOAT);
  std::vector<float> vertices;
  for (UINT vertex = 0; vertex < VERTICES; ++vertex) {
    for (const Input& input : inputs) {
      for (int component = 0; component < 4; ++component) {
        float value = input.semantic == "COLOR" ? (*random)(0.f, 1.f) : (*random)(-1.f, 1.f);  // a vertex colour is never negative
        if (test.kind == Kind::UNIT) {
          const bool position = input.semantic == "POSITION";
          if (position && input.index == 1) {
            // Bone indices (0-5): two bytes a uint, or bytes as 0-1 floats beside the first weight of two bones.
            value = eight_bones ? std::bit_cast<float>(static_cast<uint32_t>((*random)(0.f, 6.f)) | (static_cast<uint32_t>((*random)(0.f, 6.f)) << 8))
                    : (!four_bones && component == 0) ? (*random)(0.f, 1.f)
                                                      : std::floor((*random)(0.f, 6.f)) / 255.f;
          }
          if (position && ((four_bones && input.index == 2) || (eight_bones && (input.index == 2 || input.index == 3)))) value = (*random)(0.f, four_bones ? 0.33f : 0.12f);
          if (input.semantic == "TEXCOORD" && input.index == 3 && component == 0) value = std::floor((*random)(0.f, 40.f));  // the base row
        }
        if (test.kind == Kind::BRANCH && input.semantic == "POSITION") {
          // The branch's two parents: its place by each (w 1), their weights (POSITION6.xy) together 1.
          if (input.index < 2 && component == 3) value = 1.f;
          if (input.index == 6 && component == 0) value = (*random)(0.f, 1.f);
          if (input.index == 6 && component == 1) value = 1.f - vertices.back();
        }
        vertices.push_back(value);
      }
    }
  }
  return vertices;
}

// `outputs` (4 floats a corner for each) of `vertices` drawn with `vertex_code`, streamed out of `geometry_code` (empty: the vertex shader's
// own outputs).
std::vector<float> StreamOut(const std::vector<uint8_t>& vertex_code, std::span<const uint8_t> geometry_code, const std::vector<Input>& inputs,
                             const std::vector<float>& vertices, std::span<const D3D11_SO_DECLARATION_ENTRY> outputs,
                             std::span<const ComPtr<ID3D11Buffer>> constants, std::span<const ComPtr<ID3D11ShaderResourceView>> textures,
                             ID3D11Buffer* view) {
  UINT stride = 0;
  for (const auto& output : outputs) stride += output.ComponentCount * 4u;
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (const Input& input : inputs) {
    elements.push_back({input.semantic.c_str(), input.index, input.format, 0, static_cast<UINT>(16 * elements.size()), D3D11_INPUT_PER_VERTEX_DATA, 0});
  }
  const std::span<const uint8_t> streamed = geometry_code.empty() ? std::span<const uint8_t>(vertex_code) : geometry_code;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11GeometryShader> geometry_shader;
  ComPtr<ID3D11InputLayout> layout;
  if (FAILED(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, &vertex_shader))
      || FAILED(device->CreateGeometryShaderWithStreamOutput(streamed.data(), streamed.size(), outputs.data(), static_cast<UINT>(outputs.size()), &stride, 1,
                                                             D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &geometry_shader))
      || FAILED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), vertex_code.data(), vertex_code.size(), &layout))) {
    return {};
  }
  const auto input = Buffer(vertices.data(), vertices.size() * 4, D3D11_BIND_VERTEX_BUFFER);
  const auto out = Buffer(nullptr, size_t{VERTICES} * stride, D3D11_BIND_STREAM_OUTPUT);
  const D3D11_BUFFER_DESC read_desc = {.ByteWidth = VERTICES * stride, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> read;
  device->CreateBuffer(&read_desc, nullptr, &read);
  context->ClearState();
  context->IASetInputLayout(layout.Get());
  const auto input_stride = static_cast<UINT>(16 * inputs.size());
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(0, 1, input.GetAddressOf(), &input_stride, &OFFSET);
  context->IASetPrimitiveTopology(geometry_code.empty() ? D3D11_PRIMITIVE_TOPOLOGY_POINTLIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  for (UINT slot = 0; slot < constants.size(); ++slot) context->VSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  for (UINT slot = 0; slot < textures.size(); ++slot) context->VSSetShaderResources(slot, 1, textures[slot].GetAddressOf());
  context->GSSetConstantBuffers(0, 1, &view);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->GSSetShader(geometry_shader.Get(), nullptr, 0);
  context->SOSetTargets(1, out.GetAddressOf(), &OFFSET);
  context->Draw(VERTICES, 0);
  context->ClearState();
  context->CopyResource(read.Get(), out.Get());
  std::vector<float> values(size_t{VERTICES} * stride / 4);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::memcpy(values.data(), mapped.pData, values.size() * 4);
  context->Unmap(read.Get(), 0);
  return values;
}

void TestCaptures(const std::string& game_folder, const std::string& built_folder) {
  // The camera's view-projection at c9-c12 (both games' cb_camera), each vertex shader's b0.
  std::array<std::array<float, 4>, 49> camera = {};
  for (auto& row : camera) row = {0.3f, 0.2f, 0.1f, 0.4f};
  camera[9] = {0.54f, -0.08f, 0.7f, 8.2f};
  camera[10] = {-0.42f, 1.47f, 0.33f, -2.8f};
  camera[11] = {-0.74f, -0.34f, 0.58f, 5.7f};
  camera[12] = {-0.73f, -0.35f, 0.57f, 5.8f};
  for (const Case& test : CASES) {
    const auto code = ReadFile(std::format("{}\\0x{:08X}.vs_5_0.cso", game_folder, test.hash));
    CHECK(!code.empty(), "%08X: no such vertex shader", test.hash);
    if (code.empty()) continue;
    Random random;
    const std::vector<Input> inputs = Inputs(code);
    const std::vector<float> vertices = Vertices(test, inputs, &random);
    std::vector<std::array<float, 4>> values(28);
    for (auto& value : values) value = {random(0.1f, 1.f), random(0.1f, 1.f), random(0.1f, 1.f), random(0.1f, 1.f)};
    values[0] = {0.8f, 0.6f, 1.f, 0.5f};  // the branches' wind
    const std::vector<std::array<float, 4>> nothing(5);
    const std::array<float, 4> map_size = {MAP, 1.f / MAP, MAP, 1.f / MAP};
    const auto camera_buffer = Buffer(camera.data(), sizeof(camera), D3D11_BIND_CONSTANT_BUFFER);
    const auto some = Buffer(values.data(), values.size() * 16, D3D11_BIND_CONSTANT_BUFFER);
    const auto none = Buffer(nothing.data(), nothing.size() * 16, D3D11_BIND_CONSTANT_BUFFER);
    const auto size = Buffer(map_size.data(), sizeof(map_size), D3D11_BIND_CONSTANT_BUFFER);
    std::vector<float> rows(size_t{MAP} * MAP * 4);
    std::vector<float> noise(rows.size());
    std::vector<uint32_t> ids(size_t{MAP} * MAP);
    for (float& value : rows) value = random(-1.f, 1.f);
    for (float& value : noise) value = random(0.f, 1.f);
    for (uint32_t& id : ids) id = static_cast<uint32_t>(random(0.f, 65536.f));
    const auto animation = Map(DXGI_FORMAT_R32G32B32A32_FLOAT, rows);
    const auto mask = Map(DXGI_FORMAT_R32G32B32A32_FLOAT, noise);
    const auto id_map = Map(DXGI_FORMAT_R32_UINT, ids);
    std::vector<ComPtr<ID3D11Buffer>> constants;
    std::vector<ComPtr<ID3D11ShaderResourceView>> textures;
    if (test.kind == Kind::BRANCH) {
      constants = {camera_buffer, some, none};
      textures = {id_map};
    } else if (test.capture != nullptr) {
      constants = {camera_buffer, none, size};
      textures = {animation, id_map};
    } else {
      constants = {camera_buffer, size, some, some};
      textures = {animation, mask, mask, mask};
    }
    // Outside the view: w below 0 everywhere; inside it: w 1e6.
    std::array<std::array<float, 4>, 14> outside = {};
    outside[13] = {0.f, 0.f, 0.f, -1.f};
    auto inside = outside;
    inside[13][3] = 1e6f;
    const auto outside_view = Buffer(outside.data(), sizeof(outside), D3D11_BIND_CONSTANT_BUFFER);
    const auto inside_view = Buffer(inside.data(), sizeof(inside), D3D11_BIND_CONSTANT_BUFFER);

    const bool shadow = test.capture == nullptr;
    const std::array<D3D11_SO_DECLARATION_ENTRY, 3> game_outputs = {{
        {.SemanticName = "SV_Position", .ComponentCount = 4},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 2},
        {.SemanticName = "TEXCOORD", .SemanticIndex = test.kind == Kind::BRANCH ? 5u : (test.kind == Kind::WORLD ? 0u : 2u), .ComponentCount = 3},
    }};
    const size_t kept_outputs = shadow ? 3 : 2;
    const size_t width = shadow ? 9 : 6;
    const auto truth = StreamOut(code, {}, inputs, vertices, std::span(game_outputs).first(kept_outputs), constants, textures, nullptr);
    std::vector<float> made;
    std::vector<float> before;
    std::vector<float> in_view;
    if (shadow) {
      constexpr D3D11_SO_DECLARATION_ENTRY OUTPUT = {.SemanticName = "SV_Position", .ComponentCount = 4};
      const auto through = [&](std::span<const uint8_t> geometry, ID3D11Buffer* view) {
        return StreamOut(code, geometry, inputs, vertices, {&OUTPUT, 1}, constants, textures, view);
      };
      std::span<const uint8_t> with_uv = __rt_outside_view_unit_uv;
      std::span<const uint8_t> without_uv = __rt_outside_view_unit;
      if (test.kind == Kind::BRANCH) {
        with_uv = __rt_outside_view_branch_uv;
        without_uv = __rt_outside_view_branch;
      } else if (test.kind == Kind::WORLD) {
        with_uv = __rt_outside_view_world_uv;
        without_uv = __rt_outside_view_world;
      }
      made = through(with_uv, outside_view.Get());
      before = through(without_uv, outside_view.Get());
      in_view = through(with_uv, inside_view.Get());
    } else {
      constexpr D3D11_SO_DECLARATION_ENTRY OUTPUT = {.SemanticName = "TEXCOORD", .ComponentCount = 4};
      const auto captured = [&](const std::string& name) {
        const auto capture = ReadFile(built_folder + "\\" + name + ".cso");
        CHECK(!capture.empty(), "%s: not built", name.c_str());
        return capture.empty() ? std::vector<float>() : StreamOut(capture, {}, inputs, vertices, {&OUTPUT, 1}, constants, textures, nullptr);
      };
      made = captured(std::string(test.capture) + "_cut_out");
      before = captured(test.capture);
    }
    CHECK(truth.size() == VERTICES * width && made.size() == VERTICES * 4 && before.size() == VERTICES * 4 && (!shadow || in_view.size() == VERTICES * 4),
          "%08X: stream output sizes", test.hash);
    if (truth.size() != VERTICES * width || made.size() != VERTICES * 4 || before.size() != VERTICES * 4 || (shadow && in_view.size() != VERTICES * 4)) continue;
    // The worst place (a clip position's: over its terms' sizes) and UV off the game's; the corners neither could give (not finite).
    struct Errors {
      double place = 0.0;
      double uv = 0.0;
      int left_out = 0;
    };
    const auto errors = [&](const std::vector<float>& values_out) {
      Errors worst;
      for (size_t corner = 0; corner < VERTICES; ++corner) {
        const float* const want = &truth[corner * width];
        const float* const have = &values_out[corner * 4];
        if (!std::ranges::all_of(std::span(want, width), [](float value) { return std::isfinite(value); })) {
          ++worst.left_out;
          continue;
        }
        if (shadow) {
          for (int axis = 0; axis < 3; ++axis) {
            worst.place = std::max(worst.place, std::abs(static_cast<double>(have[axis]) - want[6 + axis]) / std::max(1.0, std::abs(static_cast<double>(want[6 + axis]))));
          }
        } else {
          for (int row = 0; row < 4; ++row) {
            double clip = camera[9 + row][3];
            double terms = std::abs(clip);
            for (int axis = 0; axis < 3; ++axis) {
              const double term = static_cast<double>(have[axis]) * camera[9 + row][axis];
              clip += term;
              terms += std::abs(term);
            }
            worst.place = std::max(worst.place, std::isfinite(clip) ? std::abs(clip - want[row]) / terms : INFINITY);
          }
        }
        const uint32_t packed = std::bit_cast<uint32_t>(have[3]);
        for (int axis = 0; axis < 2; ++axis) {
          const uint32_t bits = (packed >> (16 * axis)) & 0xFFFFu;
          const uint32_t exponent = (bits >> 10) & 0x1Fu;
          const float value = std::bit_cast<float>(((bits & 0x8000u) << 16) | (exponent == 0 ? 0u : (((exponent + 112u) << 23) | ((bits & 0x3FFu) << 13))));
          worst.uv = std::max(worst.uv, std::isfinite(value) ? static_cast<double>(std::abs(value - want[4 + axis])) : INFINITY);
        }
      }
      return worst;
    };
    const Errors error = errors(made);
    const Errors old = errors(before);
    // The UVs and places in play.
    double spread = 0.0;
    for (size_t corner = 1; corner < VERTICES; ++corner) {
      const double off = std::abs(static_cast<double>(truth[corner * width]) - truth[0]) + std::abs(static_cast<double>(truth[(corner * width) + 4]) - truth[4]);
      if (std::isfinite(off)) spread = std::max(spread, off);
    }
    CHECK(error.left_out < static_cast<int>(VERTICES / 4) && spread > 1.0, "%08X: %d of %u corners not finite, spread %g: nothing in play", test.hash, error.left_out, VERTICES, spread);
    CHECK(error.place < 1e-5, "%08X: %g off the game's place", test.hash, error.place);
    CHECK(error.uv < 1.0 / 1024.0, "%08X: its UV %g off the game's", test.hash, error.uv);
    CHECK(old.uv > 0.1, "%08X: PLANTED: without its UV not found (%g)", test.hash, old.uv);
    std::printf("2 %08X %s: place within %.2g, UV within %.2g (%d corners not finite); PLANTED without the UV %.2g off", test.hash,
                shadow ? "(shadow pass)" : test.capture, error.place, error.uv, error.left_out, old.uv);
    if (shadow) {
      const double collapsed = errors(in_view).uv;
      CHECK(collapsed > 0.1, "%08X: PLANTED: in the view and not collapsed (%g)", test.hash, collapsed);
      std::printf(", in the view %.2g", collapsed);
    }
    std::printf("\n");
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::printf("usage: tests.exe <the game's csos> <the add-on's built csos>\n");
    return 2;
  }
  TestTable(argv[1]);
  TestPacks(argv[1]);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 1;
  }
  TestCaptures(argv[1], argv[2]);
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
