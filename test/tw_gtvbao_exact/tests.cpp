// GT-VBAO's Exact Depth Samples (twattila/bitmask.hlsli BitmaskPlaneDepth: SI.ssao_exact_depth, R.U.S.E.'s options.y,
// Divinity 2's ao_exact_depth)
// in every shader that has it, on the GPU: the built shaders against the builds before the change.
// Per shader: its bindings from its source's reflection (compiled as the build compiles it; its code checked against
// the built one's), every texture a smooth plane (four texels on one plane: the exact path's case; channel 0 the
// depth), the other constant buffers an invertible pattern (1 on each register's diagonal, 0.25 elsewhere), the
// injection's GT-VBAO on. Off (0): every output bit the build before's. CONTROL on (1): its outputs must differ (the
// row reaches the shader and its sample path runs on this input). Printed beside: the first output's channel 0, before
// and on. When off differs: its size, the build before run again, and both with dcl_globalFlags' refactoringAllowed
// cleared ("as written", R-641's class: the driver may fold a refactoringAllowed program two ways), printed only.
// The off bits are information (the 5090 fuses DXBC mad and folds refactoringAllowed programs; Ryse's and R.U.S.E.'s off
// paths differ that way, r630_G4), and the bar is a smoke bar:
// the code the same, no NaN in off where the build before has none, and CONTROL on caught.
// tests.exe <repository> <before root> (the before root: a copy of each add-on's embed folder, <root>\<game>\*.cso)
//
// tests.exe --units <before root> <after root> [<game>]: the campaign map's scale (SI.units_per_metre) in the 13 Total War passes
// (units.py compiles both roots, each shader alone), on the graphics card, over a depth with boxes 0.5 to 5 m high:
//   battle    the shader before against this one at 1, Auto Thickness off and on: 0 values apart in every output
//   1/32      the same place drawn as a world of 1 / 32 units a metre, the field 1 / 32: the battle's AO (at most 0.1 % of the
//             pixels more than 1 / 255 apart): a radius and a thickness in the scene's own units, NVIDIA's form for the radius. A
//             power of two rounds nothing anew, so what differs is a length left in metres
//   0.04      the same at Attila's map's scale: every distance is rounded anew there, and one sector of 32 in one of two slices is
//             1 / 64 of the AO. At most twice what a world of 1.04 units a metre shows (1.04: that rounding alone), and 0.1 %
//   CONTROL   must differ: the battle's place at 0.04 and at 0 (nobody set the field). Must fail the 0.1 %: the world of 1 / 32 with
//             the field 1, and with a thickness still in metres (Auto Thickness off)
//
// tests.exe --share <before root> <after root>: the line-sweep games' passes (Troy, Pharaoh, Warhammer, Warhammer II; units.py --share
// compiles both roots) below 100 % render scale, where the view is the top-left corner of the screen's textures, on the graphics card:
//   100 %     the shader before against this one: 0 pixels apart as written, none by more than 1 / 255 as built
//   50, 58 %  the view in the corner of larger textures against textures of the view's own size: every pixel of the view the same bits, 1
//             past it, though the depth there holds a near surface and the targets old values. Full and Half, with Depth Levels too
//   post      a post in front of a wall: its shade (what it takes from the AO of the same wall without it: a flat wall has a little of
//             its own) reaches as many pixels at 50 % as at 100 %; its lean is printed
//   CONTROL   the shader before, and a camera that says the view fills the screen: over a tenth of the pixels apart; the shader before
//             reaches more than 1.7 times as far
//   Warhammer III's two passes, which include a changed file: the same bytes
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
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/dxbc.hpp"

using Microsoft::WRL::ComPtr;

namespace {

// 4K (the cameras' screen sizes below: these numbers as text).
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct Job {
  const char* game;       // its folder under src/games and its embed folder (<game>.include)
  bool x86;               // built in build32
  const char* source;     // under src/games/<game>
  const char* cso;        // the embed's name
  const char* toggle;     // the switched variable ("name" or "name+bytes")
  const char* overrides;  // "name=v[,v...]" separated by spaces (variables or struct members; "name+bytes" after one)
};

// Every injection's GT-VBAO on, where the game has the field; then each job's own.
constexpr const char* DEFAULTS =
    "ssao_mode=1 ao_method=1 ssao_strength=1 ssao_radius=1 ssao_thickness=0.1 ssao_quality=1 ssao_directions=1 "
    "ssao_scale=1 units_per_metre=1";
// R.U.S.E.'s ground march (vbao_settings): P00 / P11 / A / B as a 60-degree camera (depth = A + B / z, z 6-23 over the
// planes), the radius 2 and thickness 0.5 world units, noise frame 0; options.x 1 (this march's occlusion).
// Attila's camera_VS_PS / ssao_resolve_PS (bitmask_ssao.hlsli): the WIDTH x HEIGHT view, a 60-degree field of view and
// inv_projection's z / w columns (c19 / c20) as R.U.S.E.'s A / B.
constexpr const char* ATTILA =
    "g_screen_size=3840,2160,0.000260416667,0.000462962963 g_viewport_dimensions=3840,2160,0.000260416667,0.000462962963"
    " g_vpos_texel_offset=0"
    " g_AOResolution=3840,2160 g_VerticalFieldOfView=1.0472 inv_projection+32=0,0,0,-5,0,0,1,-1.00005";
// Shogun 2's sweep camera (ao_bitmask_collect): the view, inv_projection's four columns (x / y the field of view's).
constexpr const char* SHOGUN2 =
    "g_viewport_dimensions=3840,2160,0.000260416667,0.000462962963 "
    "inv_projection=-5.13,0,0,0,0,-2.887,0,0,0,0,0,-5,0,0,1,-1.00005";
// Divinity 2's ao_vbao (PerView, ao_settings): far 100 (the depth texture view z / 100: 20 - 75 m), P00 1, P11 1.7,
// radius 1 m, thickness 0.1 m, 16 steps, 2 slices, no Auto Thickness, noise frame 0.
constexpr const char* DIVINITY2 =
    "ao_view_info=100,0.1,3840,2160 ao_projection=1,0,0,0,0,1.7,0,0,0,0,1,0,0,0,1,0 ao_radius=1 ao_strength=1 "
    "ao_thickness=0.1"
    " ao_steps=16 ao_slices=2 ao_auto_thickness=0 ao_frame=0";
constexpr const char* RUSE =
    "projection=1,1.7,1.00005,-5 size=3840,2160,0.000260416667,0.000462962963 range=2,0.5,0,1 options=1,0,0,0";

// The line-sweep passes' camera (twwarhammer2/ao_view.hlsli): the view fills the screen.
constexpr const char* WHOLE_VIEW =
    "g_screen_size=3840,2160,0.000260416667,0.000462962963 g_viewport_dimensions=3840,2160,0.000260416667,0.000462962963";

constexpr std::array<Job, 32> JOBS = {{
    {"twattila", true, "ao_bitmask.ps_5_0.hlsl", "ao_bitmask", "ssao_exact_depth", ATTILA},
    {"twthronesofbritannia", true, "ao_bitmask.ps_5_0.hlsl", "ao_bitmask", "ssao_exact_depth", ATTILA},
    {"twrome2", true, "ao_bitmask01.ps_5_0.hlsl", "ao_bitmask01", "ssao_exact_depth", ATTILA},
    {"twtroy", false, "ao_bitmask.ps_5_0.hlsl", "ao_bitmask", "ssao_exact_depth", ""},
    {"twtroy", false, "ao_bitmask_blur.cs_5_0.hlsl", "ao_bitmask_blur", "ssao_exact_depth", WHOLE_VIEW},
    {"twpharaohdynasties", false, "ao_bitmask.ps_5_0.hlsl", "ao_bitmask", "ssao_exact_depth", ""},
    {"twpharaohdynasties", false, "ao_bitmask_blur.cs_5_0.hlsl", "ao_bitmask_blur", "ssao_exact_depth", WHOLE_VIEW},
    {"twwarhammer", false, "ao_bitmask_blur.cs_5_0.hlsl", "ao_bitmask_blur", "ssao_exact_depth", WHOLE_VIEW},
    {"twwarhammer2", false, "ao_bitmask_collect.cs_5_0.hlsl", "ao_bitmask_collect", "ssao_exact_depth", WHOLE_VIEW},
    {"twwarhammer3", false, "ao_bitmask_collect01.cs_5_0.hlsl", "ao_bitmask_collect01", "ssao_exact_depth", ""},
    {"twwarhammer3", false, "ao_bitmask_collect02.cs_5_0.hlsl", "ao_bitmask_collect02", "ssao_exact_depth", ""},
    {"twshogun2completeedition", false, "ao_bitmask_collect.cs_5_0.hlsl", "ao_bitmask_collect", "ssao_exact_depth",
     SHOGUN2},
    {"rysesonofrome", false, "shaders/ssdo00_0xD1106E8B.ps_5_0.hlsl", "0xD1106E8B", "ssao_exact_depth", ""},
    {"rysesonofrome", false, "shaders/ssdo01_0xC17645D2.ps_5_0.hlsl", "0xC17645D2", "ssao_exact_depth", ""},
    {"rysesonofrome", false, "shaders/ssdo02_0xA65B60AF.ps_5_0.hlsl", "0xA65B60AF", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao00_0xE243580F.cs_5_0.hlsl", "0xE243580F", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao01_0x312321CE.cs_5_0.hlsl", "0x312321CE", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao02_0x14A01750.cs_5_0.hlsl", "0x14A01750", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao03_0x2F09AD40.cs_5_0.hlsl", "0x2F09AD40", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao04_0x8AA7DE1A.cs_5_0.hlsl", "0x8AA7DE1A", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao05_0x923152AB.cs_5_0.hlsl", "0x923152AB", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao06_0x506D32BE.ps_5_0.hlsl", "0x506D32BE", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao07_0xB2792BB9.ps_5_0.hlsl", "0xB2792BB9", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao08_0x3A849493.ps_5_0.hlsl", "0x3A849493", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao09_0xA081DC06.ps_5_0.hlsl", "0xA081DC06", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao10_0xE01AB3CF.ps_5_0.hlsl", "0xE01AB3CF", "ssao_exact_depth", ""},
    {"talesofarise", false, "shaders/ao11_0xF3B29224.ps_5_0.hlsl", "0xF3B29224", "ssao_exact_depth", ""},
    {"expeditionsrome", false, "shaders/ao00_0x31A1C68C.ps_5_0.hlsl", "0x31A1C68C", "ssao_exact_depth", ""},
    {"expeditionsrome", false, "shaders/ao01_0xBD381E21.ps_5_0.hlsl", "0xBD381E21", "ssao_exact_depth", ""},
    {"ruse", false, "ground_vbao.cs_5_0.hlsl", "ground_vbao", "options+4", RUSE},
    {"ruse", false, "ground_bounce.cs_5_0.hlsl", "ground_bounce", "options+4", RUSE},
    {"divinity2originalsindefinitive", false, "ao_vbao.ps_5_0.hlsl", "ao_vbao", "ao_exact_depth", DIVINITY2},
}};

// --units: a pass's camera (60 degrees, near 5 m) at `world` units a metre, "W" that scale's factor in a number ("-5W").
struct UnitsJob {
  const char* game;
  const char* cso;
  bool compute;
  bool linear;  // its depth is the distance along the view (Troy's and Pharaoh's half-size one), else the projection's
  const char* camera;
};

constexpr const char* UNITS_ATTILA =
    "g_screen_size=3840,2160,0.000260416667,0.000462962963 g_viewport_dimensions=3840,2160,0.000260416667,0.000462962963"
    " g_vpos_texel_offset=0 g_AOResolution=3840,2160 g_VerticalFieldOfView=1.04719755 inv_projection+32=0,0,0,-5W,0,0,1,-1.00005";
constexpr const char* UNITS_LINEAR =
    "g_Resolution=3840,2160,0.000260416667,0.000462962963 g_ToViewTransform=2.0528,-1.1547005,-1.0264,0.57735027 g_render_scale=0,0,0,0";
constexpr const char* UNITS_MATRIX =
    "g_screen_size=3840,2160,0.000260416667,0.000462962963 g_viewport_dimensions=3840,2160,0.000260416667,0.000462962963"
    " inv_projection=-5.132W,0,0,0,0,-2.88675135W,0,0,0,0,0,-5W,0,0,1,-1.00005";
constexpr const char* UNITS_WARHAMMER3 = "ssao_overscan=1 ao_inv_projection=-5.132W,0,0,0,0,-2.88675135W,0,0,0,0,0,-5W,0,0,1,-1.00005";
constexpr const char* UNITS_SHOGUN2 =
    "g_viewport_dimensions=3840,2160,0.000260416667,0.000462962963 inv_projection=-5.132W,0,0,0,0,-2.88675135W,0,0,0,0,0,-5W,0,0,1,-1.00005";

constexpr std::array<UnitsJob, 13> UNITS_JOBS = {{
    {"twattila", "ao_bitmask", false, false, UNITS_ATTILA},
    {"twattila", "ao_bitmask_sky", false, false, UNITS_ATTILA},
    {"twthronesofbritannia", "ao_bitmask", false, false, UNITS_ATTILA},
    {"twrome2", "ao_bitmask01", false, false, UNITS_ATTILA},
    {"twtroy", "ao_bitmask", false, true, UNITS_LINEAR},
    {"twtroy", "ao_bitmask_blur", true, false, UNITS_MATRIX},
    {"twpharaohdynasties", "ao_bitmask", false, true, UNITS_LINEAR},
    {"twpharaohdynasties", "ao_bitmask_blur", true, false, UNITS_MATRIX},
    {"twwarhammer", "ao_bitmask_blur", true, false, UNITS_MATRIX},
    {"twwarhammer2", "ao_bitmask_collect", true, false, UNITS_MATRIX},
    {"twwarhammer3", "ao_bitmask_collect01", true, false, UNITS_WARHAMMER3},
    {"twwarhammer3", "ao_bitmask_collect02", true, false, UNITS_WARHAMMER3},
    {"twshogun2completeedition", "ao_bitmask_collect", true, false, UNITS_SHOGUN2},
}};
constexpr float ATTILA_MAP = 0.04f;
constexpr float EXACT_MAP = 1.f / 32.f;
constexpr float ROUNDED_BATTLE = 1.04f;

// --units: channel 0 of every texture (WIDTH x HEIGHT; empty: the planes), no Depth Levels bound.
std::vector<float> scene_depth;

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Includes relative to the including file, as fxc (the standard handler takes the first file's folder for all).
class Includes final : public ID3DInclude {
 public:
  explicit Includes(std::string folder) : root_(std::move(folder)) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    std::string folder = root_;
    for (const auto& [text, path] : opened_) {
      if (text->data() == parent) folder = path;
    }
    const std::string path = folder + "\\" + name;
    auto text = std::make_unique<std::vector<char>>(ReadFile(path));
    if (text->empty()) return E_FAIL;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened_.emplace_back(std::move(text), path.substr(0, path.find_last_of("\\/")));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID /*data*/) override { return S_OK; }

 private:
  std::string root_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::string>> opened_;
};

// A DXBC container's chunk (SHEX / SHDR: the code), empty if none.
std::string Chunk(const void* data, size_t size, const char* fourcc) {
  const auto* bytes = static_cast<const char*>(data);
  if (size < 32 || std::memcmp(bytes, "DXBC", 4) != 0) return {};
  uint32_t count = 0;
  std::memcpy(&count, bytes + 28, 4);
  for (uint32_t i = 0; i < count && 32 + (i * 4) + 4 <= size; ++i) {
    uint32_t offset = 0;
    std::memcpy(&offset, bytes + 32 + (i * 4), 4);
    if (offset + 8 > size) break;
    uint32_t length = 0;
    std::memcpy(&length, bytes + offset + 4, 4);
    if (std::memcmp(bytes + offset, fourcc, 4) == 0 && offset + 8 + length <= size) return {bytes + offset + 8, length};
  }
  return {};
}

std::string Code(const void* data, size_t size) {
  std::string code = Chunk(data, size, "SHEX");
  return code.empty() ? Chunk(data, size, "SHDR") : code;
}

// A constant's byte offset in its buffer: a variable or a struct member (any depth) by name.
std::optional<UINT> MemberOffset(ID3D11ShaderReflectionType* type, const std::string& name, UINT base) {
  D3D11_SHADER_TYPE_DESC desc = {};
  type->GetDesc(&desc);
  for (UINT i = 0; i < desc.Members; ++i) {
    ID3D11ShaderReflectionType* member = type->GetMemberTypeByIndex(i);
    D3D11_SHADER_TYPE_DESC member_desc = {};
    member->GetDesc(&member_desc);
    if (name == type->GetMemberTypeName(i)) return base + member_desc.Offset;
    if (auto found = MemberOffset(member, name, base + member_desc.Offset)) return found;
  }
  return std::nullopt;
}

struct Constants {
  std::string name;
  UINT slot = 0;
  std::vector<float> values;
  bool injection = false;  // has a GT-VBAO field (zeros but the fields set), else the pattern
};

// `name[+bytes]` in every buffer: the buffer's index and the float's index, if found.
std::optional<std::pair<size_t, size_t>> Find(ID3D11ShaderReflection* reflection, const std::vector<Constants>& buffers,
                                              std::string name) {
  UINT extra = 0;
  if (const size_t plus = name.find('+'); plus != std::string::npos) {
    extra = static_cast<UINT>(std::atoi(name.c_str() + plus + 1));
    name.resize(plus);
  }
  for (size_t b = 0; b < buffers.size(); ++b) {
    ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(buffers[b].name.c_str());
    D3D11_SHADER_BUFFER_DESC desc = {};
    if (FAILED(buffer->GetDesc(&desc))) continue;
    for (UINT v = 0; v < desc.Variables; ++v) {
      ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(v);
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      variable->GetDesc(&variable_desc);
      std::optional<UINT> offset;
      if (name == variable_desc.Name) {
        offset = variable_desc.StartOffset;
      } else if (auto member = MemberOffset(variable->GetType(), name, variable_desc.StartOffset)) {
        offset = member;
      }
      if (offset) return std::pair{b, static_cast<size_t>((*offset + extra) / 4)};
    }
  }
  return std::nullopt;
}

// "name=v[,v...] ..." into the buffers; false if a required name isn't found.
bool Apply(ID3D11ShaderReflection* reflection, std::vector<Constants>* buffers, const char* list, bool required) {
  std::istringstream items(list);
  std::string item;
  while (items >> item) {
    const size_t equals = item.find('=');
    const auto found = Find(reflection, *buffers, item.substr(0, equals));
    if (!found) {
      if (required) {
        std::printf("  no constant %s\n", item.c_str());
        return false;
      }
      continue;
    }
    auto& values = (*buffers)[found->first].values;
    std::istringstream numbers(item.substr(equals + 1));
    std::string number;
    for (size_t i = found->second; std::getline(numbers, number, ',') && i < values.size(); ++i) {
      values[i] = std::strtof(number.c_str(), nullptr);
    }
  }
  return true;
}

struct Output {
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  UINT slot = 0;
  UINT texel_bytes = 16;
  bool buffer = false;
  UINT buffer_bytes = 0;
};

std::vector<uint32_t> ReadBack(const Output& output) {
  ComPtr<ID3D11Resource> staging;
  if (output.buffer) {
    const D3D11_BUFFER_DESC desc = {output.buffer_bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    ComPtr<ID3D11Buffer> made;
    device->CreateBuffer(&desc, nullptr, &made);
    staging = made;
  } else {
    D3D11_TEXTURE2D_DESC desc = {};
    static_cast<ID3D11Texture2D*>(output.resource.Get())->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> made;
    device->CreateTexture2D(&desc, nullptr, &made);
    staging = made;
  }
  context->CopyResource(staging.Get(), output.resource.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<uint32_t> words;
  if (output.buffer) {
    words.resize(output.buffer_bytes / 4);
    std::memcpy(words.data(), mapped.pData, output.buffer_bytes);
  } else {
    const UINT row = WIDTH * output.texel_bytes;
    words.resize(size_t{row} / 4 * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(words.data() + (size_t{y} * row / 4),
                  static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), row);
    }
  }
  context->Unmap(staging.Get(), 0);
  return words;
}

DXGI_FORMAT Format(D3D_RESOURCE_RETURN_TYPE type, UINT components) {
  const bool uint = type == D3D_RETURN_TYPE_UINT;
  const bool sint = type == D3D_RETURN_TYPE_SINT;
  if (components == 1) return uint ? DXGI_FORMAT_R32_UINT : (sint ? DXGI_FORMAT_R32_SINT : DXGI_FORMAT_R32_FLOAT);
  if (components == 2) {
    return uint ? DXGI_FORMAT_R32G32_UINT : (sint ? DXGI_FORMAT_R32G32_SINT : DXGI_FORMAT_R32G32_FLOAT);
  }
  return uint ? DXGI_FORMAT_R32G32B32A32_UINT : (sint ? DXGI_FORMAT_R32G32B32A32_SINT : DXGI_FORMAT_R32G32B32A32_FLOAT);
}

struct Result {
  bool ran = false;
  std::vector<std::vector<uint32_t>> outputs;
};

// One shader on the bindings `reflection` names, the injection's `toggle` at `value`.
Result Run(const std::vector<char>& code, bool compute, ID3D11ShaderReflection* reflection,
           const std::vector<Constants>& base_buffers, const std::pair<size_t, size_t>& toggle, float value) {
  Result result;
  context->Flush();  // the last run's released textures go
  std::vector<Constants> buffers = base_buffers;
  buffers[toggle.first].values[toggle.second] = value;
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<ComPtr<ID3D11Buffer>> constant_buffers;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  std::vector<ComPtr<ID3D11SamplerState>> samplers;
  std::vector<Output> outputs;
  std::array<ID3D11Buffer*, 14> cb_slots = {};
  std::array<ID3D11ShaderResourceView*, 128> srv_slots = {};
  std::array<ID3D11SamplerState*, 16> sampler_slots = {};
  UINT cb_count = 0, srv_count = 0, sampler_count = 0;
  for (const auto& constants : buffers) {
    const D3D11_BUFFER_DESC desc = {static_cast<UINT>(constants.values.size() * 4 + 15) & ~15u, D3D11_USAGE_DEFAULT,
                                    D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    std::vector<float> bytes(desc.ByteWidth / 4);
    std::ranges::copy(constants.values, bytes.begin());
    const D3D11_SUBRESOURCE_DATA init = {bytes.data(), 0, 0};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device->CreateBuffer(&desc, &init, &buffer))) return result;
    cb_slots[constants.slot] = buffer.Get();
    cb_count = std::max(cb_count, constants.slot + 1);
    constant_buffers.push_back(buffer);
  }
  for (UINT i = 0; i < shader_desc.BoundResources; ++i) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(i, &bind);
    const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
    if (bind.Type == D3D_SIT_SAMPLER) {
      // Point sampling: the texels as they are (the same for both builds).
      const D3D11_SAMPLER_DESC desc = {D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP,
                                       D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1,
                                       D3D11_COMPARISON_NEVER, {}, 0, D3D11_FLOAT32_MAX};
      ComPtr<ID3D11SamplerState> sampler;
      device->CreateSamplerState(&desc, &sampler);
      sampler_slots[bind.BindPoint] = sampler.Get();
      sampler_count = std::max(sampler_count, bind.BindPoint + 1);
      samplers.push_back(sampler);
    } else if (bind.Type == D3D_SIT_TEXTURE) {
      if (bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D && bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
        std::printf("  t%u %s: dimension %d not made\n", bind.BindPoint, bind.Name, bind.Dimension);
        return result;
      }
      if (!scene_depth.empty() && std::strcmp(bind.Name, "t_depth_levels") == 0) continue;
      // The plane: channel 0 0.2 + 0.05 u + 0.5 v (a depth), the others other planes.
      const bool integer = bind.ReturnType == D3D_RETURN_TYPE_UINT || bind.ReturnType == D3D_RETURN_TYPE_SINT;
      std::vector<float> texels(size_t{WIDTH} * HEIGHT * 4);
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const float u = (x + 0.5f) / WIDTH;
          const float v = (y + 0.5f) / HEIGHT;
          float* texel = texels.data() + ((size_t{y} * WIDTH + x) * 4);
          texel[0] = 0.2f + (0.05f * u) + (0.5f * v), texel[1] = 0.5f + (0.3f * u), texel[2] = 0.5f + (0.3f * v),
          texel[3] = 0.75f;
          if (!scene_depth.empty()) texel[0] = scene_depth[(size_t{y} * WIDTH) + x];
          if (integer) {
            const std::array<uint32_t, 4> words = {x, y, 1u, 0u};
            std::memcpy(texel, words.data(), 16);
          }
        }
      }
      const DXGI_FORMAT format = Format(bind.ReturnType, 4);
      const D3D11_TEXTURE2D_DESC desc = {
          WIDTH, HEIGHT, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {texels.data(), WIDTH * 16, 0};
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> view;
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
      view_desc.Format = format;
      if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
        view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        view_desc.Texture2DArray = {0, 1, 0, 1};
      } else {
        view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        view_desc.Texture2D = {0, 1};
      }
      if (FAILED(device->CreateTexture2D(&desc, &init, &texture))
          || FAILED(device->CreateShaderResourceView(texture.Get(), &view_desc, &view))) {
        return result;
      }
      srv_slots[bind.BindPoint] = view.Get();
      srv_count = std::max(srv_count, bind.BindPoint + 1);
      views.push_back(view);
    } else if (bind.Type == D3D_SIT_STRUCTURED || bind.Type == D3D_SIT_BYTEADDRESS) {
      const UINT stride = bind.Type == D3D_SIT_STRUCTURED ? std::max(bind.NumSamples, 4u) : 4u;
      const UINT count = 4096;
      std::vector<float> data(size_t{stride} * count / 4, 0.5f);
      D3D11_BUFFER_DESC desc = {
          stride * count,
          D3D11_USAGE_DEFAULT,
          D3D11_BIND_SHADER_RESOURCE,
          0,
          static_cast<UINT>(bind.Type == D3D_SIT_STRUCTURED ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED
                                                            : D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS),
          stride};
      const D3D11_SUBRESOURCE_DATA init = {data.data(), 0, 0};
      ComPtr<ID3D11Buffer> buffer;
      ComPtr<ID3D11ShaderResourceView> view;
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
      if (bind.Type == D3D_SIT_STRUCTURED) {
        view_desc.Format = DXGI_FORMAT_UNKNOWN, view_desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
        view_desc.Buffer = {{0}, {count}};
      } else {
        view_desc.Format = DXGI_FORMAT_R32_TYPELESS, view_desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        view_desc.BufferEx = {0, count, D3D11_BUFFEREX_SRV_FLAG_RAW};
      }
      if (FAILED(device->CreateBuffer(&desc, &init, &buffer))
          || FAILED(device->CreateShaderResourceView(buffer.Get(), &view_desc, &view))) {
        return result;
      }
      srv_slots[bind.BindPoint] = view.Get();
      srv_count = std::max(srv_count, bind.BindPoint + 1);
      views.push_back(view);
    } else if (bind.Type == D3D_SIT_UAV_RWTYPED && bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
      Output output = {.slot = bind.BindPoint, .buffer = true, .buffer_bytes = 4u << 20};
      const D3D11_BUFFER_DESC desc = {output.buffer_bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0};
      D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {.Format = Format(bind.ReturnType, 1), .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
      view_desc.Buffer = {0, output.buffer_bytes / 4, 0};
      ComPtr<ID3D11Buffer> buffer;
      if (FAILED(device->CreateBuffer(&desc, nullptr, &buffer))
          || FAILED(device->CreateUnorderedAccessView(buffer.Get(), &view_desc, &output.uav))) {
        return result;
      }
      output.resource = buffer;
      outputs.push_back(output);
    } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
      if (bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D) {
        std::printf("  u%u %s: dimension %d not made\n", bind.BindPoint, bind.Name, bind.Dimension);
        return result;
      }
      Output output;
      const UINT made_components = components == 3 ? 4 : components;
      output.texel_bytes = made_components * 4;
      output.slot = bind.BindPoint;
      const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, Format(bind.ReturnType, made_components), {1, 0},
                                         D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
      ComPtr<ID3D11Texture2D> texture;
      if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture))
          || FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, &output.uav))) {
        return result;
      }
      output.resource = texture;
      outputs.push_back(output);
    } else if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
      Output output;
      const bool structured = bind.Type == D3D_SIT_UAV_RWSTRUCTURED;
      const UINT stride = structured ? std::max(bind.NumSamples, 4u) : 4u;
      const UINT count = 65536;
      output.buffer = true;
      output.buffer_bytes = stride * count;
      output.slot = bind.BindPoint;
      const D3D11_BUFFER_DESC desc = {output.buffer_bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                                      static_cast<UINT>(structured ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED
                                                                   : D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS),
                                      stride};
      ComPtr<ID3D11Buffer> buffer;
      D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {};
      view_desc.Format = structured ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_TYPELESS;
      view_desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
      view_desc.Buffer = {0, count, structured ? 0u : static_cast<UINT>(D3D11_BUFFER_UAV_FLAG_RAW)};
      if (FAILED(device->CreateBuffer(&desc, nullptr, &buffer))
          || FAILED(device->CreateUnorderedAccessView(buffer.Get(), &view_desc, &output.uav))) {
        return result;
      }
      output.resource = buffer;
      outputs.push_back(output);
    } else if (bind.Type != D3D_SIT_CBUFFER) {
      std::printf("  %s: binding type %d not made\n", bind.Name, bind.Type);
      return result;
    }
  }
  ComPtr<ID3D11ComputeShader> cs;
  ComPtr<ID3D11PixelShader> ps;
  ComPtr<ID3D11VertexShader> vs;
  std::vector<Output> targets;
  if (compute) {
    if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, &cs))) return result;
  } else {
    if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &ps))) return result;
    // A full-screen triangle with the pixel shader's inputs (uv in each, in the order and sizes it reads them).
    std::string source = "struct O { float4 position : SV_Position;";
    std::string body;
    for (UINT i = 0; i < shader_desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(i, &parameter);
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      const int count = std::popcount(static_cast<unsigned>(parameter.Mask));
      const char* type = parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32
                             ? "uint"
                             : (parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32 ? "int" : "float");
      const std::string name = "v" + std::to_string(i);
      source += std::string(" ") + type + (count > 1 ? std::to_string(count) : "") + " " + name + " : "
                + parameter.SemanticName + std::to_string(parameter.SemanticIndex) + ";";
      body += " o." + name + " = " + (std::strcmp(type, "float") == 0 ? "" : "0 * ") + "(" + type
              + (count > 1 ? std::to_string(count) : "") + ")float4(uv, 1 - uv);";
    }
    source += " }; O main(uint id : SV_VertexID) { O o; float2 uv = float2((id << 1) & 2, id & 2);"
              " o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);" + body + " return o; }";
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source.data(), source.size(), "vs", nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, &errors))
        || FAILED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vs))) {
      std::printf("  vertex shader: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      return result;
    }
    for (UINT i = 0; i < shader_desc.OutputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetOutputParameterDesc(i, &parameter);
      if (parameter.SystemValueType != D3D_NAME_TARGET) {
        std::printf("  output %s not made\n", parameter.SemanticName);
        return result;
      }
      Output target;
      target.slot = parameter.SemanticIndex;
      const D3D_RESOURCE_RETURN_TYPE type =
          parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32
              ? D3D_RETURN_TYPE_UINT
              : (parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32 ? D3D_RETURN_TYPE_SINT
                                                                          : D3D_RETURN_TYPE_FLOAT);
      const D3D11_TEXTURE2D_DESC desc = {
          WIDTH, HEIGHT, 1, 1, Format(type, 4), {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
      ComPtr<ID3D11Texture2D> texture;
      if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture))
          || FAILED(device->CreateRenderTargetView(texture.Get(), nullptr, &target.rtv))) {
        return result;
      }
      target.resource = texture;
      targets.push_back(target);
    }
  }
  for (const auto& output : outputs) {
    constexpr std::array<UINT, 4> ZERO = {};
    context->ClearUnorderedAccessViewUint(output.uav.Get(), ZERO.data());
  }
  if (compute) {
    context->CSSetConstantBuffers(0, cb_count, cb_slots.data());
    context->CSSetShaderResources(0, srv_count, srv_slots.data());
    context->CSSetSamplers(0, sampler_count, sampler_slots.data());
    for (const auto& output : outputs) {
      context->CSSetUnorderedAccessViews(output.slot, 1, output.uav.GetAddressOf(), nullptr);
    }
    context->CSSetShader(cs.Get(), nullptr, 0);
    UINT x = 1, y = 1, z = 1;
    reflection->GetThreadGroupSize(&x, &y, &z);
    context->Dispatch((WIDTH + x - 1) / x, (HEIGHT + y - 1) / y, 1);
  } else {
    context->PSSetConstantBuffers(0, cb_count, cb_slots.data());
    context->PSSetShaderResources(0, srv_count, srv_slots.data());
    context->PSSetSamplers(0, sampler_count, sampler_slots.data());
    std::array<ID3D11RenderTargetView*, 8> rtvs = {};
    UINT rtv_count = 0;
    for (const auto& target : targets) {
      constexpr std::array<float, 4> CLEAR = {};
      context->ClearRenderTargetView(target.rtv.Get(), CLEAR.data());
      rtvs[target.slot] = target.rtv.Get();
      rtv_count = std::max(rtv_count, target.slot + 1);
    }
    std::array<ID3D11UnorderedAccessView*, 8> uavs = {};
    UINT uav_end = rtv_count;
    for (const auto& output : outputs) {
      uavs[output.slot] = output.uav.Get();
      uav_end = std::max(uav_end, output.slot + 1);
    }
    context->OMSetRenderTargetsAndUnorderedAccessViews(rtv_count, rtvs.data(), nullptr, rtv_count, uav_end - rtv_count,
                                                       uavs.data() + rtv_count, nullptr);
    const D3D11_VIEWPORT viewport = {0, 0, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0, 1};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vs.Get(), nullptr, 0);
    context->PSSetShader(ps.Get(), nullptr, 0);
    context->Draw(3, 0);
  }
  context->ClearState();
  for (const auto& target : targets) result.outputs.push_back(ReadBack(target));
  for (const auto& output : outputs) result.outputs.push_back(ReadBack(output));
  result.ran = true;
  return result;
}

size_t Differing(const Result& left, const Result& right) {
  size_t count = 0;
  for (size_t o = 0; o < left.outputs.size() && o < right.outputs.size(); ++o) {
    for (size_t i = 0; i < left.outputs[o].size(); ++i) count += left.outputs[o][i] != right.outputs[o][i] ? 1 : 0;
  }
  return count;
}

// How far `right` is from `left` where they differ, every word read as a float (R-630: compiler reordering, a few ulp,
// against a real difference): the largest absolute and relative distance, the largest ulp distance, the differing words
// by ulp distance (1, 2-3, 4-15, 16-255, 256 and more) and the worst word's place and values.
void PrintMagnitude(const char* what, const Result& left, const Result& right) {
  const auto ordered = [](uint32_t bits) {
    const int64_t magnitude = bits & 0x7FFFFFFFu;
    return (bits & 0x80000000u) != 0 ? -magnitude : magnitude;
  };
  double max_abs = 0, max_relative = 0;
  uint64_t max_ulp = 0;
  std::array<size_t, 5> by_ulp = {};
  size_t worst_output = 0, worst_word = 0;
  for (size_t o = 0; o < left.outputs.size() && o < right.outputs.size(); ++o) {
    for (size_t i = 0; i < left.outputs[o].size() && i < right.outputs[o].size(); ++i) {
      const uint32_t a = left.outputs[o][i], b = right.outputs[o][i];
      if (a == b) continue;
      const uint64_t ulp = static_cast<uint64_t>(std::llabs(ordered(a) - ordered(b)));
      ++by_ulp[ulp == 1 ? 0 : ulp < 4 ? 1 : ulp < 16 ? 2 : ulp < 256 ? 3 : 4];
      const double fa = std::bit_cast<float>(a), fb = std::bit_cast<float>(b);
      const double distance = std::isfinite(fa) && std::isfinite(fb) ? std::abs(fa - fb) : INFINITY;
      max_abs = std::max(max_abs, distance);
      max_relative = std::max(max_relative, distance / std::max(std::abs(fa), 1e-30));
      if (ulp > max_ulp) max_ulp = ulp, worst_output = o, worst_word = i;
    }
  }
  if (max_ulp == 0) return;
  const size_t stride = std::max<size_t>(left.outputs[worst_output].size() / (size_t{WIDTH} * HEIGHT), 1);
  const size_t texel = worst_word / stride;
  std::printf("    %s: max |d| %.3g (relative %.3g), max ulp %llu; ulp 1: %zu, 2-3: %zu, 4-15: %zu, 16-255: %zu, 256+: %zu; "
              "worst o%zu (%zu, %zu).%zu: %.9g -> %.9g\n",
              what, max_abs, max_relative, static_cast<unsigned long long>(max_ulp), by_ulp[0], by_ulp[1], by_ulp[2], by_ulp[3],
              by_ulp[4], worst_output, texel % WIDTH, texel / WIDTH, worst_word % stride,
              std::bit_cast<float>(left.outputs[worst_output][worst_word]), std::bit_cast<float>(right.outputs[worst_output][worst_word]));
}

// The first output's channel 0 (as floats) over the texels: mean, and the share below 0.999.
std::pair<double, double> Channel0(const Result& result) {
  if (result.outputs.empty()) return {0, 0};
  const auto& words = result.outputs[0];
  const size_t stride = words.size() / (size_t{WIDTH} * HEIGHT);
  double sum = 0;
  size_t under = 0, count = 0;
  for (size_t i = 0; i + stride <= words.size(); i += std::max<size_t>(stride, 1)) {
    float value = 0;
    std::memcpy(&value, &words[i], 4);
    if (!std::isfinite(value)) continue;
    sum += value;
    under += value < 0.999f ? 1 : 0;
    ++count;
  }
  return {sum / std::max<size_t>(count, 1), static_cast<double>(under) / std::max<size_t>(count, 1)};
}

// A shader's constant buffers with the pattern in each.
std::vector<Constants> PatternBuffers(ID3D11ShaderReflection* reflection) {
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<Constants> buffers;
  for (UINT i = 0; i < shader_desc.BoundResources; ++i) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(i, &bind);
    if (bind.Type != D3D_SIT_CBUFFER) continue;
    D3D11_SHADER_BUFFER_DESC desc = {};
    reflection->GetConstantBufferByName(bind.Name)->GetDesc(&desc);
    Constants constants = {.name = bind.Name, .slot = bind.BindPoint, .values = std::vector<float>(desc.Size / 4)};
    for (size_t f = 0; f < constants.values.size(); ++f) constants.values[f] = (f / 4) % 4 == f % 4 ? 1.f : 0.25f;
    buffers.push_back(constants);
  }
  return buffers;
}

// The shader with dcl_globalFlags' refactoringAllowed cleared.
std::vector<char> AsWritten(const std::vector<char>& code) {
  const std::span bytes(reinterpret_cast<const uint8_t*>(code.data()), code.size());
  auto program = twattila::dxbc::Read(bytes);
  if (program.tokens.size() < 3 || (program.tokens[2] & 0x7FF) != twattila::dxbc::OP_DCL_GLOBAL_FLAGS) return code;
  program.tokens[2] &= ~(uint32_t{1} << 11);
  const auto written = twattila::dxbc::Write(bytes, program);
  return {written.begin(), written.end()};
}

// Ground seen from 18 m up, 35 degrees down (no sky), a box of 3 m by 3 m and 0.5 to 5 m high in every 8 m by 8 m. Metres along
// the view per pixel.
std::vector<float> BoxPlace(UINT width, UINT height) {
  std::vector<float> place(size_t{width} * height);
  const float sine = std::sin(0.61086524f), cosine = std::cos(0.61086524f);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const float across = (((x + 0.5f) / width * 2.f) - 1.f) * 1.0264f;
      const float up = (1.f - ((y + 0.5f) / height * 2.f)) * 0.57735027f;
      const std::array<float, 3> ray = {across, (up * cosine) - sine, cosine + (up * sine)};  // for 1 m along the view
      float nearest = -18.f / ray[1];
      // Below 5 m, where the boxes are: every cell the ray passes there.
      const float from = -13.f / ray[1];
      for (float along = from; along < nearest + 0.5f; along += 0.5f) {
        const float cell_x = std::floor(ray[0] * along / 8.f), cell_z = std::floor(ray[2] * along / 8.f);
        const float noise = std::sin((cell_x * 12.9898f) + (cell_z * 78.233f)) * 43758.547f;
        const float height = 0.5f + (4.5f * (noise - std::floor(noise)));
        const std::array<std::pair<float, float>, 3> sides = {{{(cell_x * 8.f) + 2.f, (cell_x * 8.f) + 5.f}, {-18.f, height - 18.f}, {(cell_z * 8.f) + 2.f, (cell_z * 8.f) + 5.f}}};
        float enter = 0.f, leave = nearest;
        for (size_t axis = 0; axis < 3; ++axis) {
          const float first = sides[axis].first / ray[axis], second = sides[axis].second / ray[axis];
          enter = std::max(enter, std::min(first, second)), leave = std::min(leave, std::max(first, second));
        }
        if (enter < leave) nearest = enter;
      }
      place[(size_t{y} * width) + x] = nearest;
    }
  }
  return place;
}

// --units (the head of the file).
int TestUnits(const std::string& before_root, const std::string& after_root, const std::string& only) {
  const std::vector<float> place = BoxPlace(WIDTH, HEIGHT);
  int failures = 0;
  int judged = 0;
  std::printf("%-26s %-22s | %7s %7s | %8s %7s | %9s %9s | %8s %8s | %8s %8s | %8s %8s | %7s %7s\n", "game", "shader", "battle", "auto", "mean", "<0.999", "CTRL 0.04", "CTRL 0", "1/32",
              "auto", "0.04", "auto", "1.04", "auto", "CTRL 1", "CTRL t");
  for (const auto& job : UNITS_JOBS) {
    if (!only.empty() && only != job.game) continue;
    ++judged;
    const std::string file = std::string("\\") + job.game + "\\" + job.cso + ".cso";
    const auto before_code = ReadFile(before_root + file), after_code = ReadFile(after_root + file);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (before_code.empty() || FAILED(D3DReflect(after_code.data(), after_code.size(), IID_PPV_ARGS(&reflection)))) {
      std::printf("%-26s %-22s FAIL: not read\n", job.game, job.cso);
      ++failures;
      continue;
    }
    bool ran = true;
    // One draw: `world` units a metre in the camera (and a linear depth), the field `units`, the thickness in metres.
    const auto draw = [&](const std::vector<char>& code, float world, float units, float auto_thickness, float thickness) {
      scene_depth.resize(place.size());
      std::ranges::transform(place, scene_depth.begin(), [&](float metres) { return job.linear ? metres * world : 1.00005f - (5.f / metres); });
      std::string camera = job.camera;
      for (size_t at = camera.find('W'); at != std::string::npos; at = camera.find('W', at)) {
        const size_t start = camera.find_last_of("=,", at) + 1;
        char number[32];
        std::snprintf(number, sizeof(number), "%.9g", std::strtof(camera.c_str() + start, nullptr) * world);
        camera.replace(start, at + 1 - start, number);
      }
      std::vector<Constants> buffers = PatternBuffers(reflection.Get());
      const auto field = Find(reflection.Get(), buffers, "units_per_metre");
      if (!field) return ran = false, Result{};
      std::ranges::fill(buffers[field->first].values, 0.f);
      char settings[160];
      std::snprintf(settings, sizeof(settings), "ssao_radius=12.5 ssao_thickness=%.9g ssao_auto_thickness=%g ssao_quality=2", thickness, auto_thickness);
      if (!Apply(reflection.Get(), &buffers, DEFAULTS, false) || !Apply(reflection.Get(), &buffers, settings, true) || !Apply(reflection.Get(), &buffers, camera.c_str(), true)) {
        return ran = false, Result{};
      }
      Result result = Run(code, job.compute, reflection.Get(), buffers, *field, units);
      ran = ran && result.ran;
      return result;
    };
    // The share of the pixels whose AO is more than 1 / 255 apart.
    const auto apart = [](const Result& left, const Result& right) {
      if (left.outputs.empty() || right.outputs.empty()) return 1.0;
      const size_t stride = left.outputs[0].size() / (size_t{WIDTH} * HEIGHT);
      size_t count = 0;
      for (size_t i = 0; i < left.outputs[0].size(); i += stride) {
        count += std::abs(std::bit_cast<float>(left.outputs[0][i]) - std::bit_cast<float>(right.outputs[0][i])) <= 1.f / 255.f ? 0 : 1;
      }
      return static_cast<double>(count) / (size_t{WIDTH} * HEIGHT);
    };
    std::array<size_t, 2> battle_apart = {};
    std::array<double, 2> exact_apart = {}, map_apart = {}, rounding_apart = {};
    std::array<Result, 2> battle;
    for (const size_t auto_thickness : {size_t{0}, size_t{1}}) {
      const float row = static_cast<float>(auto_thickness);
      const Result before = draw(before_code, 1.f, 1.f, row, 0.1f);
      battle[auto_thickness] = draw(after_code, 1.f, 1.f, row, 0.1f);
      battle_apart[auto_thickness] = Differing(before, battle[auto_thickness]);
      if (battle_apart[auto_thickness] != 0) {
        PrintMagnitude("battle, this one vs before", before, battle[auto_thickness]);
        std::printf("    as written (refactoringAllowed cleared): %zu values differ\n",
                    Differing(draw(AsWritten(before_code), 1.f, 1.f, row, 0.1f), draw(AsWritten(after_code), 1.f, 1.f, row, 0.1f)));
      }
      for (const auto& [world, share] : {std::pair{EXACT_MAP, &exact_apart}, std::pair{ATTILA_MAP, &map_apart}, std::pair{ROUNDED_BATTLE, &rounding_apart}}) {
        (*share)[auto_thickness] = apart(battle[auto_thickness], draw(after_code, world, world, row, 0.1f));
      }
    }
    const size_t control_scaled = Differing(battle[0], draw(after_code, 1.f, ATTILA_MAP, 0.f, 0.1f));
    const size_t control_unset = Differing(battle[0], draw(after_code, 1.f, 0.f, 0.f, 0.1f));
    const double control_metres = apart(battle[0], draw(after_code, EXACT_MAP, 1.f, 0.f, 0.1f));
    const double control_thickness = apart(battle[0], draw(after_code, EXACT_MAP, EXACT_MAP, 0.f, 0.1f / EXACT_MAP));
    const auto [mean, under] = Channel0(battle[0]);
    constexpr double MAP_BAR = 0.001;
    const bool shaded = under > 0.1 && mean > 0.2;  // the place has AO to judge
    bool pass = ran && shaded && control_scaled != 0 && control_unset != 0 && control_metres > MAP_BAR && control_thickness > MAP_BAR;
    for (size_t row = 0; row < 2; ++row) {
      pass = pass && battle_apart[row] == 0 && exact_apart[row] <= MAP_BAR && map_apart[row] <= (2.0 * rounding_apart[row]) + MAP_BAR;
    }
    std::printf("%-26s %-22s | %7zu %7zu | %8.5f %7.4f | %9zu %9zu | %8.6f %8.6f | %8.6f %8.6f | %8.6f %8.6f | %7.4f %7.4f %s\n", job.game, job.cso, battle_apart[0], battle_apart[1], mean,
                under, control_scaled, control_unset, exact_apart[0], exact_apart[1], map_apart[0], map_apart[1], rounding_apart[0], rounding_apart[1], control_metres, control_thickness,
                pass ? "PASS" : (ran ? "FAIL" : "FAIL: not run"));
    failures += pass ? 0 : 1;
  }
  std::printf("%s units: %d of %d shaders\n", (failures == 0 && judged != 0) ? "PASS" : "FAIL", judged - failures, judged);
  return (failures == 0 && judged != 0) ? 0 : 1;
}

// --share: a line-sweep AO pass of ours, its Half upsample, and where it reads the depth.
struct ShareJob {
  const char* game;
  const char* cso;
  const char* upsample;
  UINT depth_slot;
};

constexpr std::array<ShareJob, 4> SHARE_JOBS = {{
    {"twtroy", "ao_bitmask_blur", "ao_upsample_blur", 0},
    {"twpharaohdynasties", "ao_bitmask_blur", "ao_upsample_blur", 0},
    {"twwarhammer", "ao_bitmask_blur", "ao_upsample_blur", 0},
    {"twwarhammer2", "ao_bitmask_collect", "ao_upsample_collect", 2},
}};
// Warhammer III includes a changed file too.
constexpr std::array<const char*, 2> SHARE_SAME_CODE = {"twwarhammer3\\ao_bitmask_collect01", "twwarhammer3\\ao_bitmask_collect02"};

using Size = std::array<UINT, 2>;

// --share: a picture of `view` pixels in the top-left corner of textures of `screen`; `viewport`: what the camera says it is.
struct ShareView {
  Size screen;
  Size view;
  Size viewport;
  bool half = false;
  bool levels = false;
};

ComPtr<ID3D11Texture2D> ShareTexture(Size size, DXGI_FORMAT format, UINT levels, const void* texels, UINT texel_bytes) {
  const D3D11_TEXTURE2D_DESC desc = {size[0], size[1], levels, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels, size[0] * texel_bytes, 0};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, (texels != nullptr ? &init : nullptr), &texture);
  return texture;
}

// The AO at the screen's size (R16: finer than the game's 8 bits) after the pass, and the upsample at Half, as line_sweep_ao.hpp
// DispatchInstead runs them. Empty: not run. Past the picture the depth holds a surface near the camera, and the targets old values.
std::vector<uint16_t> DrawShare(const std::vector<char>& pass, const std::vector<char>& upsample, const std::vector<char>& levels_code, const std::vector<Constants>& buffers,
                                UINT depth_slot, const std::vector<float>& depths, const ShareView& in) {
  const UINT width = in.screen[0], height = in.screen[1];
  const auto shader = [](const std::vector<char>& code) {
    ComPtr<ID3D11ComputeShader> made;
    device->CreateComputeShader(code.data(), code.size(), nullptr, &made);
    return made;
  };
  const auto pass_shader = shader(pass), upsample_shader = shader(upsample), levels_shader = shader(levels_code);
  if (!pass_shader || !upsample_shader || !levels_shader) return {};
  std::vector<float> texels(size_t{width} * height, 0.3f);
  for (UINT y = 0; y < in.view[1]; ++y) {
    std::copy_n(depths.begin() + (size_t{y} * in.view[0]), in.view[0], texels.begin() + (size_t{y} * width));
  }
  const auto depth = ShareTexture(in.screen, DXGI_FORMAT_R32_FLOAT, 1, texels.data(), 4);
  const std::vector<uint16_t> old_ao(size_t{width} * height, uint16_t{9000});
  const auto ao = ShareTexture(in.screen, DXGI_FORMAT_R16_UNORM, 1, old_ao.data(), 2);
  const Size half_size = {(width + 1) / 2, (height + 1) / 2};
  constexpr std::array<uint16_t, 2> OLD_HALF = {0x2E66, 0x4D00};  // 0.1 at 20 m
  const std::vector<std::array<uint16_t, 2>> old_half(size_t{half_size[0]} * half_size[1], OLD_HALF);
  const auto half = ShareTexture(half_size, DXGI_FORMAT_R16G16_FLOAT, 1, old_half.data(), 4);
  ComPtr<ID3D11ShaderResourceView> depth_view, half_view, levels_view;
  ComPtr<ID3D11UnorderedAccessView> ao_write, half_write;
  if (!depth || !ao || !half || FAILED(device->CreateShaderResourceView(depth.Get(), nullptr, &depth_view)) || FAILED(device->CreateShaderResourceView(half.Get(), nullptr, &half_view))
      || FAILED(device->CreateUnorderedAccessView(ao.Get(), nullptr, &ao_write)) || FAILED(device->CreateUnorderedAccessView(half.Get(), nullptr, &half_write))) {
    return {};
  }
  if (in.levels) {
    // depth_levels.hpp Build over the whole depth.
    constexpr UINT LEVELS = 5;
    const auto levels = ShareTexture(half_size, DXGI_FORMAT_R32G32_UINT, LEVELS, nullptr, 8);
    if (!levels || FAILED(device->CreateShaderResourceView(levels.Get(), nullptr, &levels_view))) return {};
    context->CSSetShader(levels_shader.Get(), nullptr, 0);
    for (UINT level = 0; level < LEVELS; ++level) {
      D3D11_UNORDERED_ACCESS_VIEW_DESC write_desc = {.Format = DXGI_FORMAT_R32G32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      write_desc.Texture2D.MipSlice = level;
      ComPtr<ID3D11UnorderedAccessView> write;
      device->CreateUnorderedAccessView(levels.Get(), &write_desc, &write);
      ComPtr<ID3D11ShaderResourceView> above;
      if (level != 0) {
        D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32G32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
        view_desc.Texture2D = {level - 1, 1};
        device->CreateShaderResourceView(levels.Get(), &view_desc, &above);
      }
      const std::array<ID3D11ShaderResourceView*, 2> none = {};
      const std::array<ID3D11ShaderResourceView*, 2> inputs = {depth_view.Get(), above.Get()};
      context->CSSetShaderResources(0, 2, none.data());
      context->CSSetUnorderedAccessViews(0, 1, write.GetAddressOf(), nullptr);
      context->CSSetShaderResources(0, 2, inputs.data());
      context->Dispatch((std::max(1u, half_size[0] >> level) + 7) / 8, (std::max(1u, half_size[1] >> level) + 7) / 8, 1);
    }
    context->ClearState();
  }
  std::vector<ComPtr<ID3D11Buffer>> constant_buffers;
  for (const auto& constants : buffers) {
    const D3D11_BUFFER_DESC desc = {static_cast<UINT>(constants.values.size() * 4 + 15) & ~15u, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    std::vector<float> bytes(desc.ByteWidth / 4);
    std::ranges::copy(constants.values, bytes.begin());
    const D3D11_SUBRESOURCE_DATA init = {bytes.data(), 0, 0};
    auto& buffer = constant_buffers.emplace_back();
    if (FAILED(device->CreateBuffer(&desc, &init, &buffer))) return {};
    context->CSSetConstantBuffers(constants.slot, 1, buffer.GetAddressOf());
  }
  context->CSSetShaderResources(depth_slot, 1, depth_view.GetAddressOf());
  if (in.levels) {
    context->CSSetShaderResources(41, 1, levels_view.GetAddressOf());
  }
  const std::array<ID3D11UnorderedAccessView*, 2> writes = {ao_write.Get(), (in.half ? half_write.Get() : nullptr)};
  context->CSSetUnorderedAccessViews(0, 2, writes.data(), nullptr);
  context->CSSetShader(pass_shader.Get(), nullptr, 0);
  const Size drawn = (in.half ? half_size : in.screen);
  context->Dispatch((drawn[0] + 7) / 8, (drawn[1] + 7) / 8, 1);
  if (in.half) {
    const std::array<ID3D11UnorderedAccessView*, 2> output = {ao_write.Get(), nullptr};
    context->CSSetUnorderedAccessViews(0, 2, output.data(), nullptr);
    context->CSSetShaderResources(40, 1, half_view.GetAddressOf());
    context->CSSetShader(upsample_shader.Get(), nullptr, 0);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  }
  context->ClearState();
  D3D11_TEXTURE2D_DESC staging_desc = {};
  ao->GetDesc(&staging_desc);
  staging_desc.Usage = D3D11_USAGE_STAGING, staging_desc.BindFlags = 0, staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&staging_desc, nullptr, &staging))) return {};
  context->CopyResource(staging.Get(), ao.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<uint16_t> result(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    std::memcpy(result.data() + (size_t{y} * width), static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{width} * 2);
  }
  context->Unmap(staging.Get(), 0);
  context->Flush();  // the released textures go
  return result;
}

// --share (the head of the file).
int TestShare(const std::string& before_root, const std::string& after_root) {
  int failures = 0;
  const auto check = [&failures](bool passed, const std::string& what) {
    std::printf("%s %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
    failures += (passed ? 0 : 1);
  };
  const auto load = [](const std::string& root, const std::string& game, const std::string& cso) { return ReadFile(root + "\\" + game + "\\" + cso + ".cso"); };
  for (const char* file : SHARE_SAME_CODE) {
    const auto before = ReadFile(before_root + "\\" + file + ".cso"), after = ReadFile(after_root + "\\" + file + ".cso");
    check(!before.empty() && before == after, std::string(file) + ": the same bytes as before");
  }
  const auto levels_code = load(after_root, "twtroy", "depth_levels");
  const auto to_depth = [](std::vector<float> metres) {
    std::ranges::transform(metres, metres.begin(), [](float along) { return 1.00005f - (5.f / along); });
    return metres;
  };
  // A wall 40 m away that faces the camera, a post of 2 m by 2 m standing 1 m out of it in the middle: how far its shade reaches.
  const auto post_place = [](Size view) {
    std::vector<float> metres(size_t{view[0]} * view[1], 40.f);
    for (UINT y = 0; y < view[1]; ++y) {
      for (UINT x = 0; x < view[0]; ++x) {
        const float across = (((x + 0.5f) / view[0] * 2.f) - 1.f) * 1.0264f * 39.f, up = (1.f - ((y + 0.5f) / view[1] * 2.f)) * 0.57735027f * 39.f;
        if (std::abs(across) < 1.f && std::abs(up) < 1.f) {
          metres[(size_t{y} * view[0]) + x] = 39.f;
        }
      }
    }
    return metres;
  };
  struct Shade {
    std::array<int, 2> reach = {};    // left and right of the post: pixels to the last column more than 0.002 darker than the wall without it
    std::array<double, 2> dark = {};  // and the darkness summed over them
    double wall = 0.;                 // the wall's own darkness, a column's mean
  };
  const auto shade_of = [](const std::vector<uint16_t>& ao, const std::vector<uint16_t>& wall, const ShareView& in) {
    Shade shade;
    const int middle_x = static_cast<int>(in.view[0] / 2), middle_y = static_cast<int>(in.view[1] / 2);
    const int post = static_cast<int>(std::lround(in.view[0] / (2.f * 1.0264f * 39.f)));  // half its width
    for (int side = 0; side < 2; ++side) {
      for (int step = post + 1; step < middle_x; ++step) {
        double taken = 0., open = 0.;
        for (int row = -(post / 2); row < post / 2; ++row) {
          const size_t pixel = (static_cast<size_t>(middle_y + row) * in.screen[0]) + (side == 0 ? middle_x - 1 - step : middle_x + step);
          taken += (int{wall[pixel]} - int{ao[pixel]}) / 65535.;
          open += wall[pixel] / 65535.;
        }
        const double darkness = taken / ((post / 2) * 2);
        shade.wall += (1. - (open / ((post / 2) * 2))) / (2. * (middle_x - post - 1));
        if (darkness > 0.002) {
          shade.reach[side] = step - post;
        }
        shade.dark[side] += darkness;
      }
    }
    return shade;
  };
  const auto boxes_1080 = to_depth(BoxPlace(1920, 1080)), boxes_1088 = to_depth(BoxPlace(1920, 1088)), boxes_58 = to_depth(BoxPlace(2227, 1253)), post = to_depth(post_place({1920, 1080})),
             wall = to_depth(std::vector<float>(size_t{1920} * 1080, 40.f));
  constexpr const char* BOXES = "ssao_radius=4 ssao_quality=2";
  constexpr const char* POST = "ssao_radius=2 ssao_quality=3 ssao_thickness=2 ssao_directions=2";
  // The view's pixels that are not those of textures of the view's own size, the pixels past the view that are not open, and the shaded share.
  struct Apart {
    size_t inside = 0;
    size_t past = 0;
    double shaded = 0.;
  };
  const auto compare = [](const std::vector<uint16_t>& corner, const std::vector<uint16_t>& whole, const ShareView& in) {
    Apart apart;
    if (corner.empty() || whole.empty()) return apart;
    size_t shaded = 0;
    for (UINT y = 0; y < in.screen[1]; ++y) {
      for (UINT x = 0; x < in.screen[0]; ++x) {
        const uint16_t value = corner[(size_t{y} * in.screen[0]) + x];
        if (x < in.view[0] && y < in.view[1]) {
          const uint16_t wanted = whole[(size_t{y} * in.view[0]) + x];
          apart.inside += (value != wanted ? 1 : 0);
          shaded += (wanted < 65000 ? 1 : 0);
        } else {
          apart.past += (value != 65535 ? 1 : 0);
        }
      }
    }
    apart.shaded = static_cast<double>(shaded) / (size_t{in.view[0]} * in.view[1]);
    return apart;
  };
  for (const auto& job : SHARE_JOBS) {
    const auto before_pass = load(before_root, job.game, job.cso), before_upsample = load(before_root, job.game, job.upsample);
    const auto pass = load(after_root, job.game, job.cso), upsample = load(after_root, job.game, job.upsample);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (before_pass.empty() || before_upsample.empty() || upsample.empty() || levels_code.empty() || FAILED(D3DReflect(pass.data(), pass.size(), IID_PPV_ARGS(&reflection)))) {
      check(false, std::string(job.game) + ": its shaders");
      continue;
    }
    bool ran = true;
    const auto draw = [&](const std::vector<char>& with, const std::vector<char>& with_upsample, const std::vector<float>& depths, const ShareView& in, const char* scene_settings) {
      std::vector<Constants> buffers = PatternBuffers(reflection.Get());
      const auto field = Find(reflection.Get(), buffers, "units_per_metre");
      if (field) {
        std::ranges::fill(buffers[field->first].values, 0.f);
      }
      char camera[320];
      std::snprintf(camera, sizeof(camera),
                    "inv_projection=-5.132,0,0,0,0,-2.88675135,0,0,0,0,0,-5,0,0,1,-1.00005 g_screen_size=%u,%u,%.9g,%.9g g_viewport_dimensions=%u,%u,%.9g,%.9g ssao_resolution=%d",
                    in.screen[0], in.screen[1], 1. / in.screen[0], 1. / in.screen[1], in.viewport[0], in.viewport[1], 1. / in.viewport[0], 1. / in.viewport[1], (in.half ? 1 : 0));
      std::vector<uint16_t> result;
      if (field && Apply(reflection.Get(), &buffers, DEFAULTS, false) && Apply(reflection.Get(), &buffers, camera, true) && Apply(reflection.Get(), &buffers, scene_settings, true)) {
        result = DrawShare(with, with_upsample, levels_code, buffers, job.depth_slot, depths, in);
      }
      ran = ran && !result.empty();
      return result;
    };
    for (const bool half : {false, true}) {
      const std::string name = std::string(job.game) + (half ? " Half" : " Full");
      // 100 %: as before. The driver may fold a refactoringAllowed shader two ways (R-641), so the bits are asked of the shaders as written.
      const ShareView whole_1080 = {.screen = {1920, 1080}, .view = {1920, 1080}, .viewport = {1920, 1080}, .half = half};
      const auto as_built = draw(pass, upsample, boxes_1080, whole_1080, BOXES), before = draw(before_pass, before_upsample, boxes_1080, whole_1080, BOXES);
      const Apart written = compare(draw(AsWritten(pass), AsWritten(upsample), boxes_1080, whole_1080, BOXES),
                                    draw(AsWritten(before_pass), AsWritten(before_upsample), boxes_1080, whole_1080, BOXES), whole_1080);
      size_t steps = 0;
      for (size_t i = 0; i < as_built.size() && i < before.size(); ++i) steps += (std::abs(int{as_built[i]} - int{before[i]}) > 257 ? 1 : 0);
      check(ran && written.inside == 0 && written.shaded > 0.1 && steps == 0,
            name + " 100 %: " + std::to_string(written.inside) + " pixels apart from before, as built " + std::to_string(steps) + " by more than 1 / 255; " + std::to_string(written.shaded) + " shaded");
      struct Case {
        const char* name;
        ShareView in;
        const std::vector<float>& depths;
      };
      const std::array<Case, 3> cases = {{
          {" 50 %", {.screen = {3840, 2160}, .view = {1920, 1080}, .viewport = {1920, 1080}, .half = half}, boxes_1080},
          {" 58 %", {.screen = {3840, 2160}, .view = {2227, 1253}, .viewport = {2227, 1253}, .half = half}, boxes_58},
          // The levels end at 1 / 32: a view of whole 32s, so both sizes' levels hold the same texels.
          {" 50 %, Depth Levels", {.screen = {3840, 2176}, .view = {1920, 1088}, .viewport = {1920, 1088}, .half = half, .levels = true}, boxes_1088},
      }};
      for (const auto& test : cases) {
        ShareView alone = test.in;
        alone.screen = test.in.view;
        const auto whole = draw(pass, upsample, test.depths, alone, BOXES);
        const Apart apart = compare(draw(pass, upsample, test.depths, test.in, BOXES), whole, test.in);
        check(ran && apart.inside == 0 && apart.past == 0 && apart.shaded > 0.1,
              name + test.name + ": " + std::to_string(apart.inside) + " pixels apart from textures of the view's size, " + std::to_string(apart.past) + " not open past it, " + std::to_string(apart.shaded)
                  + " shaded");
        ShareView wrong = test.in;
        wrong.viewport = test.in.screen;
        const Apart today = compare(draw(before_pass, before_upsample, test.depths, test.in, BOXES), whole, test.in);
        const Apart unscaled = compare(draw(pass, upsample, test.depths, wrong, BOXES), whole, test.in);
        const size_t tenth = size_t{test.in.view[0]} * test.in.view[1] / 10;
        check(ran && today.inside > tenth && unscaled.inside > tenth,
              name + test.name + " CONTROL: the shader before " + std::to_string(today.inside) + " pixels apart, a camera that says 100 % " + std::to_string(unscaled.inside));
      }
      const ShareView corner = {.screen = {3840, 2160}, .view = {1920, 1080}, .viewport = {1920, 1080}, .half = half};
      const auto alone = draw(pass, upsample, post, whole_1080, POST), cured = draw(pass, upsample, post, corner, POST), today = draw(before_pass, before_upsample, post, corner, POST);
      const auto alone_wall = draw(pass, upsample, wall, whole_1080, POST), cured_wall = draw(pass, upsample, wall, corner, POST), today_wall = draw(before_pass, before_upsample, wall, corner, POST);
      if (!ran) {
        check(false, name + " post: not run");
        continue;
      }
      const auto reach_of = [&](const char* what, const std::vector<uint16_t>& ao, const std::vector<uint16_t>& bare, const ShareView& in) {
        const Shade shade = shade_of(ao, bare, in);
        std::printf("  %s post, %s: shade reaches %d pixels left, %d right; darkness %.2f left, %.2f right (lean %+.1f %%); the wall's own %.4f\n", name.c_str(), what, shade.reach[0], shade.reach[1],
                    shade.dark[0], shade.dark[1], 100. * (shade.dark[1] - shade.dark[0]) / std::max(shade.dark[1] + shade.dark[0], 1e-9), shade.wall);
        return shade.reach[0] + shade.reach[1];
      };
      const int alone_reach = reach_of("100 %", alone, alone_wall, whole_1080), cured_reach = reach_of("50 %", cured, cured_wall, corner),
                today_reach = reach_of("50 % before (CONTROL)", today, today_wall, corner);
      check(alone_reach > 20 && cured_reach == alone_reach && today_reach > alone_reach * 1.7,
            name + " post: the same reach at 50 %, " + std::to_string(static_cast<double>(today_reach) / std::max(alone_reach, 1)) + " times as far before");
    }
  }
  std::printf("%s share: %d failed\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return failures;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 4 && std::strcmp(argv[1], "--share") == 0) {
    if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 3;
    return TestShare(argv[2], argv[3]);
  }
  if (argc >= 4 && std::strcmp(argv[1], "--units") == 0) {
    if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 3;
    return TestUnits(argv[2], argv[3], argc > 4 ? argv[4] : "");
  }
  if (argc != 3) {
    std::printf("usage: tests.exe <repository> <before root>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string before_root = argv[2];
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                               D3D11_SDK_VERSION, &device, nullptr, &context))) {
    return 3;
  }
  int failures = 0;
  int smoke_only = 0;  // GPU: jobs that pass with off on the smoke bar alone (its bits off the build before's)
  const double cap_gb = tw_test::MaxPrivateGb();  // past it the run stops (a setup failure)
  std::printf("%-26s %-22s %6s %9s %9s | %9s %8s %9s %8s\n", "game", "shader", "code", "off diff", "on diff", "before",
              "<0.999", "on", "<0.999");
  for (const auto& job : JOBS) {
    const std::string source = repository + "\\src\\games\\" + job.game + "\\" + job.source;
    const std::string built =
        repository + (job.x86 ? "\\build32\\" : "\\build\\") + job.game + ".include\\embed\\" + job.cso + ".cso";
    const std::string previous = before_root + "\\" + job.game + "\\" + job.cso + ".cso";
    const bool compute = std::strstr(job.source, ".cs_5_0.") != nullptr;
    const std::wstring wide(source.begin(), source.end());
    const std::array<D3D_SHADER_MACRO, 3> macros = {
        {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}}};
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    Includes includes(source.substr(0, source.find_last_of("\\/")));
    if (FAILED(D3DCompileFromFile(wide.c_str(), macros.data(), &includes, "main", compute ? "cs_5_0" : "ps_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &blob,
                                  &errors))) {
      std::printf("%-26s %-22s FAIL: source not compiled: %s\n", job.game, job.cso,
                  errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      ++failures;
      continue;
    }
    const auto after_code = ReadFile(built);
    const auto before_code = ReadFile(previous);
    if (after_code.empty() || before_code.empty()) {
      std::printf("%-26s %-22s FAIL: not found (%s: %zu bytes, %s: %zu bytes)\n", job.game, job.cso, built.c_str(),
                  after_code.size(), previous.c_str(), before_code.size());
      ++failures;
      continue;
    }
    // The reflection belongs to the built shader: the same code.
    const bool same_code =
        Code(blob->GetBufferPointer(), blob->GetBufferSize()) == Code(after_code.data(), after_code.size());
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&reflection));
    std::vector<Constants> buffers = PatternBuffers(reflection.Get());
    // The injection: zeros, then GT-VBAO's fields.
    const auto toggle = Find(reflection.Get(), buffers, job.toggle);
    if (!toggle) {
      std::printf("%-26s %-22s FAIL: no %s in its constants\n", job.game, job.cso, job.toggle);
      ++failures;
      continue;
    }
    if (std::strcmp(job.toggle, "ssao_exact_depth") == 0) std::ranges::fill(buffers[toggle->first].values, 0.f);
    if (!Apply(reflection.Get(), &buffers, DEFAULTS, false) || !Apply(reflection.Get(), &buffers, job.overrides, true)) {
      ++failures;
      continue;
    }
    const Result before = Run(before_code, compute, reflection.Get(), buffers, *toggle, 0.f);
    const Result off = Run(after_code, compute, reflection.Get(), buffers, *toggle, 0.f);
    const Result on = Run(after_code, compute, reflection.Get(), buffers, *toggle, 1.f);
    if (!before.ran || !off.ran || !on.ran) {
      std::printf("%-26s %-22s FAIL: not run\n", job.game, job.cso);
      ++failures;
      continue;
    }
    const size_t off_diff = Differing(before, off);
    const size_t on_diff = Differing(before, on);
    const auto [before_mean, before_under] = Channel0(before);
    const auto [on_mean, on_under] = Channel0(on);
    const auto nan = [](uint32_t bits) { return (bits & 0x7F800000u) == 0x7F800000u && (bits & 0x007FFFFFu) != 0; };
    size_t off_nans = 0;
    for (size_t o = 0; o < before.outputs.size() && o < off.outputs.size(); ++o) {
      for (size_t i = 0; i < before.outputs[o].size(); ++i) off_nans += nan(off.outputs[o][i]) && !nan(before.outputs[o][i]) ? 1 : 0;
    }
    const bool pass = same_code && on_diff > 0 && off_nans == 0;
    std::printf("%-26s %-22s %6s %9zu %9zu | %9.5f %8.4f %9.5f %8.4f %s%s\n", job.game, job.cso,
                same_code ? "same" : "OTHER", off_diff, on_diff, before_mean, before_under, on_mean, on_under,
                pass ? "PASS" : (on_diff == 0 ? "FAIL (CONTROL: on the same)" : "FAIL"),
                (off_nans != 0 ? " (GPU smoke: NaN in off)" : (off_diff != 0 ? " (GPU smoke; off bits information)" : "")));
    if (off_diff != 0) {
      PrintMagnitude("off vs before", before, off);
      // Information: the build before against itself, run again (a shader the GPU runs differently each time differs here too).
      const Result again = Run(before_code, compute, reflection.Get(), buffers, *toggle, 0.f);
      std::printf("    before run again: %zu values differ\n", Differing(before, again));
      PrintMagnitude("before run again", before, again);
      const Result before_written = Run(AsWritten(before_code), compute, reflection.Get(), buffers, *toggle, 0.f);
      const Result off_written = Run(AsWritten(after_code), compute, reflection.Get(), buffers, *toggle, 0.f);
      std::printf("    as written (refactoringAllowed cleared), off vs before: %zu values differ\n",
                  Differing(before_written, off_written));
      PrintMagnitude("as written, off vs before", before_written, off_written);
    }
    failures += pass ? 0 : 1;
    smoke_only += (pass && off_diff != 0) ? 1 : 0;
    if (tw_test::PrivateGb(true) > cap_gb) {
      std::printf("FAIL setup: private bytes past RENODX_TW_TEST_MAX_PRIVATE_GB (%.1f GB)\n", cap_gb);
      return 1;
    }
  }
  std::printf("peak private bytes %.2f GB\n", tw_test::PrivateGb(true));
  const std::string gate = " (the smoke bar, " + std::to_string(smoke_only) + " of " + std::to_string(JOBS.size()) + " passed on it alone)";
  if (failures == 0) {
    std::printf("PASS%s\n", gate.c_str());
  } else {
    std::printf("%d FAILED%s\n", failures, gate.c_str());
  }
  return failures;
}
