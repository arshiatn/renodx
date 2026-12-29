// NRD's view depth from the helper's NRD inputs (dlaa_helper/rt_nrd_front.hlsl; X19, critic fa4 B1), on the GPU: the
// shader compiled from this tree as build.ps1 compiles it, over a 3840 x 2160 view of a tilted ground plane from a turned
// camera (the 16 x 9 view before, each of its texels now a 240 x 240 block: the same scene in screen fractions).
// 1. NRD_FRONT_AMBIENT (b3's camera): IN_VIEWZ = the view's z (clip.w; NRD.hlsli:20-21 "linear view space Z", NRDDescs.h
//    IN_VIEWZ), not the camera distance positions.w holds (rt_positions.cs_5_0.hlsl). Sky texels: SKY_VIEW_Z.
// 2. NRD_FRONT_BOUNCE (b2's camera): the same view z, and REBLUR's compressed hit distance on it, 2 h / (h + f),
//    f = 3 + 0.1 |viewZ| (NRD 8f54396 NRD.hlsli:574-579, :800-805, roughness 1), of a hit distance in metres; one the rays
//    compressed already (bounce_guides 2) as it is.
// 3. NRD_FRONT_SUN compiles.
// 4. The reflections' two signals with the game's environment (PATH_REFLECT_ENVIRONMENT): a pixel whose rays brought light
//    (share 1) is NRD_FRONT_REFLECT's alone, one whose rays measured the occlusion (share 0) NRD_FRONT_REFLECT_OCCLUSION's:
//    the view's z in its own signal, SKY_VIEW_Z (beyond NRD's range) in the other, the sky in neither; the occlusion twice
//    what the trace left, or, from AMD's rays (NRD_AMBIENT not in `flags`: min(t, range) / range, 1 a miss), compressed. NRD_FRONT_REFLECT knows them by its own input's hit distance (-1: no traced rays, R-2322 Y14) and binds
//    no `reflection`. Without the flag (no -1 in the input) NRD_FRONT_REFLECT holds every surface, as before.
//    CONTROL: the flag left out must fail the check with it.
// 5. NRD_FINISH_REFLECT_OCCLUSION (rt_nrd_finish.hlsl, R-2322 Y5) over 4's occlusion front: half of REBLUR's x (0 to 2; with
//    NRD_AO_SATURATE saturate(x)) where the front held the pixel, 1 where it left it out. CONTROL: the same everywhere must fail.
// 6. Every output of the fronts, a value a texel (R-2378 N24, C6-36), each a row "FAIL <front>.<output>" that run.ps1's
//    mutants must bring:
//    normal: with the guides said to hold this frame's (PATH_GUIDES in the trace's path_flags; bounce_guides in the Light
//    Bounce's) the G-buffer's where it holds one, elsewhere and without the flag the depth's. AMBIENT and SUN turn a normal of
//    the surface's other side to the camera's (a sail or leaf seen from behind) [NV: NRD-Sample RaytracingShared.hlsli:591],
//    not one bent past the edge (grass); BOUNCE and REFLECT hand it as the paths' rays took it.
//    "open share": the trace's flags at Faster AO: the sun's normal is the G-buffer's, the ambient's the depth's, as its rays'.
//    roughness: REFLECT the traced lobe's linear roughness, sqrt(alpha), at every guide value (a mirror's too).
//    penumbra, translucency, radiance, hit distance: NRD's own packing worked out here [NV: NRD 8f54396 NRD.hlsli:438-445,
//    :574-579, :800-876], at the campaign's A too (3 m of 25 m units).
//    signal: the AO's R16 one as the trace wrote it with PATH_AO_SIGNAL, else twice the R8 `ambient`.
//    SUN.tinted.normal and BOUNCE.compressed.normal: with the drawn triangles' own normals (geo_normals), which stand before the depth's;
//    the depth's where there is none or a card's mark. The other rows run without them, as from a host that has none.
// 7. The torches and the paths in one denoiser (R-2412, NRD_FRONT_PAIR and rt_nrd_finish.hlsl NRD_FINISH_PAIR), every texel, rows
//    PAIR.* and PAIR_FINISH.*. The front: torches, paths, both or none of them, Strength 0.5 to 4, a distance 0 on one side or
//    both, a path that met nothing (65504 m), light and distances not finite, no guides, "add" and "pack" on and off, the target
//    apart, a rect smaller than the textures, REBLUR's A 3 and 60, the paths' distance in metres or compressed already
//    (PAIR_COMPRESSED): the light within 2 steps of a half float (at each packed value), the distance within 0.001,
//    the raw forms the same light and metres. The roughness, in the normal's texture and in the shine's distance: with torches the one
//    their shine has on the light surface (NVIDIA's GGX with PAIR_SQUARED_LOBE, else the game's highlight, Phong's on skin) whatever
//    the guides hold; without them the guides'. A pixel whose paths left w 0 (no base colour) has metal's id, and lies beyond NRD's range
//    where the frame has no shine to clean. The finish over the front's own output (no denoiser between: arm A7): the paths'
//    light and the torches' matte light within 4 half steps of the brightest channel, the torch texture (both its formats)
//    within one step of R11G11B10 beside that; 0 there at the sky and without a light model; what a frame does not hold
//    stays as it was; the bounce's w as rt_nrd_finish.hlsl says. The rows mirrors*: on the pixels with this frame's stamp the denoiser hears of
//    the surface behind the mirror (depth, normal, roughness, motion), its two colours mixed as RTXDI FullSample's PT/FinalShading.hlsl:133-147
//    and the light split by EvaluateBrdfPT, worked out here in double (the share within 0.004); every other pixel its own motion; the finish
//    gives all the light of such a pixel, whatever the split, in the shine's place, and nothing in the other two.
// 8. NRD_FINISH_BOUNCE, rows BOUNCE_FINISH.*: at every pixel the denoised light with the paths' own distance kept; from a checkerboard's
//    half wide paths (light_packed 1) the same picture bit for bit: every surface pixel lit, w equal to the full paths', the sky 0; where
//    REBLUR refused such a frame (light_packed 2, the front's own packed light) every surface pixel its row pair's traced light.
// 9. The late surfaces' sun (NRD_FRONT_SUN with LATE_SURFACE, water and the solid layer; R-2935), rows LATE_SUN.* and LATE_SUN_SOLID.*: the
//    sun rows' own bars, with Coloured Shadows' filter too; none behind the far plane, as none in the add-on's own draw. Then
//    NRD_FINISH_SUN, rows SUN_FINISH.*: the visibility x (1 - the filter) is SIGMA's colour squared within 1.5 of 255, the filter's
//    alpha the trace's own (cloth's share, on late surfaces 1: late_combine.ps_5_0.hlsl asks it), the sky lit and its filter untouched.
// 10. The reflections' light with its material (R-2757, PATH_REFLECT_MATERIAL), rows REFLECT_MATERIAL.*: the front divides it by NRD's own
//    specular factor, worked out here from the guides' normal (the way to the camera where there is none), the lobe's roughness and F0,
//    water (the F0's alpha 1) not; the finish over the front's own output (no denoiser between) gives the light back within 0.1 %, its
//    mark of 2 kept; a mark of 1: what the denoiser gave. With the default lobe behind the G-buffer's roughness and Squared Lobe behind its guide.
// 12. The normal the paths' light stands about and the one NRD and her finish in SH mode read (R-2749), rows SOLID_SH.*: solids seen from behind and
//    from their front, leaves, pixels without a drawn triangle, an even sky over each light's normal. rt_reflect_normal.cs_6_5.hlsl (SOLID_NORMALS) writes
//    the solids' into the guide (tw_drawn_normal.hpp SolidNormal) and nothing else; the front hands that one on; the resolve at Half gives 1 +- 3 %,
//    0.35 about the front's normal of a solid seen from behind [NV: NRD.hlsli NRD_SG_ResolveDiffuse]. NVIDIA's rooms (RTXPT's, NRD-Sample's) turn the
//    normal where they make their G-buffer (NRD-Sample RaytracingShared.hlsli:761), so none of them holds a normal of the wrong side.
// 11. Cloth with light behind it (OP-579), rows SH_SHEET.*, at Half: the finish of the Light Bounce's SH form over light that is worked out here,
//    a sum over the sphere. NVIDIA's room: none of her scenes has cloth lit through beside an answer that is known (NRD-Sample's Bistro
//    and Kitchen, RTXPT's Bistro and Convergence Test, Khronos' DiffuseTransmissionTest: looked at), so planes under a sky of two
//    halves. Flat, a sail and an awning show their light within 3 %, folds of 15 degrees each way that share a texel within 8 % (rms), a pole
//    before the sail no worse than with the mirrored ways that went before; what is no cloth keeps every bit. With NVIDIA's resolve left on each
//    must be off by three times that (she resolves for one side of a surface alone, NRD.hlsli:1053-1094).
//    SH_FINISH.sheets: every fourth pixel cloth: the light as it was denoised there; without `sheets` (SH_FINISH.scale*) the mark is not read.
// CONTROL: the same passes built with -D NRD_FRONT_DISTANCE_Z (the code before X19) must fail 1 and 2 at the off-centre
// texels (the corner's distance is >= 1.2 x its view z), so the checks see the bug.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <NRD's Shaders folder> [values | pair]: part 6 (and 7) alone, part 7 alone.
// ... [values | pair] <folder>: a shader of the helper's that lies in it is read in place of the tree's (a planted fault).
// ... faults <file>: many planted faults in this one program, one after the other; a line each: the row that must bring it, a tab, its folder.
// Only the passes that row needs run. "== FAULT <n>", the row's line, "== CODE <0 or 1>"; then every such row once more with the tree's own
// shaders, "== SOUND <row>: ok": what brought the faults is the faults, not a pass left out or another fault's leavings.
// ... translate [values | pair [<folder>] | faults <file>]: only those runs' shaders, several at once, into the tests' shader cache
// (tw_shader_cache.hpp); needs no graphics card.
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_nrd_pair.h"
#include "../tw_big_blocks.hpp"
#include "../tw_device.hpp"
#include "../tw_drawn_normal.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t BLOCK = WIDTH / 16;  // the 16 x 9 view's texel (240 = HEIGHT / 9)
constexpr float SKY_VIEW_Z = 1.0e7f;  // rt_nrd_front.hlsl
constexpr float GUIDE_LIT_BEHIND = 4.f;  // material_id.hlsli
constexpr float NO_SHINE_MARK = 8.f;     // reflections_round_1225's
constexpr float GUIDE_GLINT = 16.f;      // material_id.hlsli
constexpr float GUIDE_SHEET = 64.f;      // material_id.hlsli
constexpr float HIT = 7.5f;           // metres: the Light Bounce's hit distance at every texel
constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536u;  // rt_camera.hlsli
constexpr uint32_t PATH_REFLECT_MATERIAL = 134217728u;  // rt_camera.hlsli
constexpr uint32_t PATH_SQUARED_LOBE = 536870912u;      // rt_camera.hlsli
constexpr uint32_t LIGHTS_LOBE_GUIDE = 16384u;          // rt_camera.hlsli
constexpr uint32_t LIGHTS_SHINE_IN_PATHS = 1u << 24;    // the same
constexpr uint32_t PATH_GUIDES = 64u;                  // rt_nrd_front.hlsl
constexpr uint32_t PATH_AO_SIGNAL = 256u;              // rt_trace.cs_6_5.hlsl
constexpr uint32_t PATH_AO_OPEN_SHARE = 512u;          // rt_trace.cs_6_5.hlsl
constexpr uint32_t PATH_TINT = 1048576u;               // rt_camera.hlsli
constexpr uint32_t LIGHTS_WATER_LOBE = 1u << 26;       // rt_camera.hlsli
constexpr uint32_t NRD_AMBIENT = 8388608u;             // rt_scene.hlsli
constexpr float SUN_CONE = 0.2f;                       // the tan of the sun's angular radius in part 6
enum class Signal { COLOUR, AMBIENT, OCCLUSION };      // the pass's `signal`: RGBA32F, R16_FLOAT, R16_FLOAT

struct Vec3 {
  float x = 0.f;
  float y = 0.f;
  float z = 0.f;
};

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Scale(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 Normalize(const Vec3& v) { return Scale(v, 1.f / std::sqrt(Dot(v, v))); }

// A line of the `faults` file.
struct Fault {
  std::string row;
  std::filesystem::path folder;
};
// Thrown by the one row that is asked, once it has its answer.
struct RowDone {};
// A row's pass: "no flags SUN_AMBIENT.signal" -> "SUN_AMBIENT".
std::string PassOf(std::string row) {
  for (const std::string_view with : {"no flags ", "open share "}) {
    if (row.starts_with(with)) row.erase(0, with.size());
  }
  return row.substr(0, row.find('.'));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <NRD Shaders folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const std::wstring nrd_shaders(argv[3], argv[3] + std::strlen(argv[3]));
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(tw_test::CreateCompiler(dxc_create, dxc_folder, &compiler)));

  const bool translate_alone = argc > 4 && std::strcmp(argv[4], "translate") == 0;
  const int folder_at = translate_alone ? 6 : 5;
  const int runs_at = translate_alone ? 5 : 4;
  std::vector<Fault> faults;
  if (argc > folder_at && std::strcmp(argv[runs_at], "faults") == 0) {
    std::ifstream lines(argv[folder_at]);
    for (std::string line; std::getline(lines, line);) {
      const size_t tab = line.find('\t');
      CHECK(tab != std::string::npos);
      faults.push_back({.row = line.substr(0, tab), .folder = line.substr(tab + 1)});
    }
    CHECK(!faults.empty());
  }
  std::filesystem::path planted = (faults.empty() && argc > folder_at) ? argv[folder_at] : "";
  // A pass of the helper's `file` with `defines`, as build.ps1 compiles it; null: no such file. From any thread.
  const auto translate_of = [&](const std::filesystem::path& planted, const std::wstring& file, const std::vector<std::wstring>& defines) {
    ComPtr<IDxcResult> result;
    const std::wstring path = std::wstring(repository.begin(), repository.end()) + L"\\src\\games\\twattila\\dlaa_helper\\" + file;
    ComPtr<IDxcUtils> own_utils;
    ComPtr<IDxcIncludeHandler> includes;
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&own_utils))) || FAILED(own_utils->CreateDefaultIncludeHandler(&includes)) 
        || FAILED(own_utils->LoadFile((!planted.empty() && std::filesystem::exists(planted / file)) ? (planted / file).c_str() : path.c_str(), nullptr, &source))) {
      return result;
    }
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3", L"-I", nrd_shaders.c_str()};
    for (const std::wstring& define : defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    return result;
  };
  const auto translate = [&](const std::wstring& file, const std::vector<std::wstring>& defines) { return translate_of(planted, file, defines); };
  const std::vector<std::wstring> pair_apart = {L"NRD_FRONT_PAIR", L"PAIR_TARGET_APART", L"PAIR_OUT_DIFFUSE=u140", L"PAIR_OUT_SPECULAR=u141"};
  if (translate_alone) {
    // What the parts below ask for; one that is missing here is translated by the run that asks for it.
    struct Asked {
      const wchar_t* file;
      std::vector<std::wstring> defines;
    };
    constexpr const wchar_t* FRONT = L"rt_nrd_front.hlsl";
    constexpr const wchar_t* FINISH = L"rt_nrd_finish.hlsl";
    const Asked solids = {L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM", L"SOLID_NORMALS"}};
    if (!faults.empty()) {
      const std::map<std::string, std::vector<Asked>> passes = {
          {"AMBIENT", {{FRONT, {L"NRD_FRONT_AMBIENT"}}}},
          {"SUN", {{FRONT, {L"NRD_FRONT_SUN"}}}},
          {"SUN_AMBIENT", {{FRONT, {L"NRD_FRONT_SUN", L"NRD_FRONT_AMBIENT"}}}},
          {"LATE_SUN", {{FRONT, {L"NRD_FRONT_SUN", L"LATE_SURFACE"}}}},
          {"LATE_SUN_SOLID", {{FRONT, {L"NRD_FRONT_SUN", L"LATE_SURFACE", L"LATE_SOLID_VIEWS"}}}},
          {"SUN_FINISH", {{FINISH, {L"NRD_FINISH_SUN", L"NRD_FINISH_VIEW_Z"}}}},
          {"BOUNCE", {{FRONT, {L"NRD_FRONT_BOUNCE"}}}},
          {"BOUNCE_SH", {{FRONT, {L"NRD_FRONT_BOUNCE"}}, {FRONT, {L"NRD_FRONT_BOUNCE", L"NRD_SH"}}}},
          {"SH_FINISH", {{FRONT, {L"NRD_FRONT_BOUNCE"}}, {FRONT, {L"NRD_FRONT_BOUNCE", L"NRD_SH"}}, {L"rt_nrd_finish_sh.hlsl", {}}}},
          {"SOLID_SH", {solids, {FRONT, {L"NRD_FRONT_BOUNCE", L"NRD_SH"}}, {L"rt_nrd_finish_sh.hlsl", {}}}},
          {"SH_SHEET", {{L"rt_nrd_finish_sh.hlsl", {}}}},
          {"REFLECT", {{FRONT, {L"NRD_FRONT_REFLECT"}}}},
          {"PAIR", {{FRONT, {L"NRD_FRONT_PAIR"}}}},
          {"PAIR_FINISH", {{FRONT, {L"NRD_FRONT_PAIR"}}, {FINISH, {L"NRD_FINISH_PAIR"}}}},
          {"BOUNCE_FINISH", {{FRONT, {L"NRD_FRONT_BOUNCE"}}, {FINISH, {L"NRD_FINISH_BOUNCE"}}}},
          {"REFLECT_MATERIAL", {{FRONT, {L"NRD_FRONT_REFLECT"}}, {FINISH, {L"NRD_FINISH_REFLECT"}}}},
      };
      std::vector<std::pair<const Fault*, const Asked*>> all;
      for (const Fault& fault : faults) {
        const auto pass = passes.find(PassOf(fault.row));
        if (pass == passes.end()) continue;
        for (const Asked& asked : pass->second) all.emplace_back(&fault, &asked);
      }
      tw_test::InParallel(all.size(), [&](size_t index) { translate_of(all[index].first->folder, all[index].second->file, all[index].second->defines); }, 6);
      std::printf("%zu shaders of %zu faults: %u translated, %u kept from before\n", all.size(), faults.size(), tw_test::shader_cache::counts.translated.load(),
                  tw_test::shader_cache::counts.kept.load());
      return 0;
    }
    std::vector<Asked> asked = {{FRONT, {L"NRD_FRONT_PAIR"}}, {FRONT, pair_apart}, {FINISH, {L"NRD_FINISH_PAIR"}}};
    const std::string runs = (argc > 5) ? argv[5] : "";
    if (runs != "pair") {
      asked.push_back(solids);
      asked.insert(asked.end(), {{FRONT, {L"NRD_FRONT_AMBIENT"}}, {FRONT, {L"NRD_FRONT_SUN"}}, {FRONT, {L"NRD_FRONT_SUN", L"NRD_FRONT_AMBIENT"}}, {FRONT, {L"NRD_FRONT_BOUNCE"}},
                                 {FRONT, {L"NRD_FRONT_BOUNCE", L"NRD_SH"}}, {FRONT, {L"NRD_FRONT_REFLECT"}}, {L"rt_nrd_finish_sh.hlsl", {}}, {FINISH, {L"NRD_FINISH_BOUNCE"}}, {FINISH, {L"NRD_FINISH_REFLECT"}},
                                 {FRONT, {L"NRD_FRONT_SUN", L"LATE_SURFACE"}}, {FRONT, {L"NRD_FRONT_SUN", L"LATE_SURFACE", L"LATE_SOLID_VIEWS"}},
                                 {FINISH, {L"NRD_FINISH_SUN", L"NRD_FINISH_VIEW_Z"}}});
    }
    if (runs.empty()) {
      asked.insert(asked.end(), {{FRONT, {L"NRD_FRONT_AMBIENT", L"NRD_FRONT_DISTANCE_Z"}}, {FRONT, {L"NRD_FRONT_BOUNCE", L"NRD_FRONT_DISTANCE_Z"}}, {FRONT, {L"NRD_FRONT_REFLECT_OCCLUSION"}},
                                 {FINISH, {L"NRD_FINISH_REFLECT_OCCLUSION"}}, {FINISH, {L"NRD_FINISH_REFLECT_OCCLUSION", L"NRD_AO_SATURATE"}}});
    }
    tw_test::InParallel(asked.size(), [&](size_t index) { translate(asked[index].file, asked[index].defines); });
    std::printf("%zu shaders: %u translated, %u kept from before\n", asked.size(), tw_test::shader_cache::counts.translated.load(), tw_test::shader_cache::counts.kept.load());
    return 0;
  }

  // Checked: D3D12CreateDevice(nullptr) would take the default adapter.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    return device->GetDeviceRemovedReason() == S_OK;
  };
  tw_test::ResourcePool pool;
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format) {
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    return pool.Texture(device.Get(), list.Get(), desc);
  };
  std::vector<ComPtr<ID3D12Resource>> staging;  // of copies that have not run yet
  uint64_t staged = 0;
  // A texture's texels (texel_size bytes each, rows packed) in, or out after the work recorded so far.
  const auto copy = [&](ID3D12Resource* target, void* texels, uint32_t texel_size, bool in) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    staging.push_back(pool.Buffer(device.Get(), total, in ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK));
    const D3D12_TEXTURE_COPY_LOCATION texture_place = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION buffer_place = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    uint8_t* mapped = nullptr;
    const size_t row = static_cast<size_t>(desc.Width) * texel_size;
    if (in) {
      staging.back()->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
      for (uint32_t y = 0; y < desc.Height; ++y) std::memcpy(mapped + y * footprint.Footprint.RowPitch, static_cast<uint8_t*>(texels) + y * row, row);
      staging.back()->Unmap(0, nullptr);
      list->CopyTextureRegion(&texture_place, 0, 0, 0, &buffer_place, nullptr);
      staged += total;
      if (staged < (1u << 29)) return true;
      const bool ran = execute();
      staging.clear();
      staged = 0;
      return ran;
    }
    list->CopyTextureRegion(&buffer_place, 0, 0, 0, &texture_place, nullptr);
    if (!execute()) return false;
    staging.back()->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (uint32_t y = 0; y < desc.Height; ++y) std::memcpy(static_cast<uint8_t*>(texels) + y * row, mapped + y * footprint.Footprint.RowPitch, row);
    staging.back()->Unmap(0, nullptr);
    staging.clear();
    staged = 0;
    return true;
  };

  // The camera: at (5, 10, -3), turned 17 degrees right and 11 down, 60-degree vertical FOV, 16:9; row 3 its forward axis
  // (nrd_d3d12.hpp Run's world_to_view), the projection D3D's reversed-z-free perspective (near 0.5, far 5000).
  const Vec3 camera = {5.f, 10.f, -3.f};
  const Vec3 forward = Normalize({std::sin(0.3f), -std::sin(0.19f), std::cos(0.3f)});
  const Vec3 right = Normalize(Cross({0.f, 1.f, 0.f}, forward));
  const Vec3 up = Cross(forward, right);
  const float tan_y = std::tan(30.f * 3.14159265f / 180.f);
  const float tan_x = tan_y * 16.f / 9.f;
  const float near_z = 0.5f;
  const float far_z = 5000.f;
  const float depth_scale = far_z / (far_z - near_z);
  std::array<float, 16> view_projection = {};
  const auto set_row = [&](size_t index, const Vec3& axis, float scale, float bias) {
    view_projection[index * 4] = axis.x * scale;
    view_projection[index * 4 + 1] = axis.y * scale;
    view_projection[index * 4 + 2] = axis.z * scale;
    view_projection[index * 4 + 3] = -Dot(axis, camera) * scale + bias;
  };
  set_row(0, right, 1.f / tan_x, 0.f);
  set_row(1, up, 1.f / tan_y, 0.f);
  set_row(2, forward, depth_scale, -near_z * depth_scale);
  set_row(3, forward, 1.f, 0.f);
  // Each pixel's ray meets the ground plane y = 0.25 x (tilted); the top block row and one block, the 16 x 9 view's (5, 4),
  // are sky (w 0).
  std::vector<std::array<float, 4>> positions(WIDTH * HEIGHT);
  std::vector<float> view_z(WIDTH * HEIGHT);
  std::vector<float> distance(WIDTH * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      const size_t index = y * WIDTH + x;
      const float ndc_x = (x + 0.5f) / WIDTH * 2.f - 1.f;
      const float ndc_y = 1.f - (y + 0.5f) / HEIGHT * 2.f;
      const Vec3 direction = Normalize(Add(forward, Add(Scale(right, ndc_x * tan_x), Scale(up, ndc_y * tan_y))));
      const Vec3 plane = {-0.25f, 1.f, 0.f};
      const float t = -Dot(plane, camera) / Dot(plane, direction);
      if (y < BLOCK || (x / BLOCK == 5 && y / BLOCK == 4) || t <= 0.f) continue;
      const Vec3 point = Add(camera, Scale(direction, t));
      positions[index] = {point.x, point.y, point.z, t};
      view_z[index] = Dot(forward, Add(point, Scale(camera, -1.f)));
      distance[index] = t;
    }
  }
  // The way back from the picture (rt_late_surface.hlsli LatePlace): (x, y, depth, 1) to the place / z and 1 / z.
  std::array<float, 16> unproject = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    const auto of = [axis](const Vec3& vector) { return std::array{vector.x, vector.y, vector.z}[axis]; };
    unproject[axis * 4] = of(right) * tan_x;
    unproject[axis * 4 + 1] = of(up) * tan_y;
    unproject[axis * 4 + 2] = -of(camera) / (depth_scale * near_z);
    unproject[axis * 4 + 3] = of(forward) + (of(camera) / near_z);
  }
  unproject[14] = -1.f / (depth_scale * near_z);
  unproject[15] = 1.f / near_z;
  const size_t corner = (HEIGHT - 1) * WIDTH;  // bottom left
  std::printf("bottom-left texel: distance %.4f, view z %.4f (x%.3f)\n", distance[corner], view_z[corner], distance[corner] / view_z[corner]);
  CHECK(view_z[corner] > 0.f && distance[corner] >= 1.2f * view_z[corner]);

  ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ComPtr<ID3D12Resource> sun_texture = texture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  std::array<float, 8> sun = {0.f, 1.f, 0.f, 1.f, camera.x, camera.y, camera.z, 1.f};
  CHECK(copy(positions_texture.Get(), positions.data(), 16, true));
  CHECK(copy(sun_texture.Get(), sun.data(), 16, true));
  std::vector<float> hit(WIDTH * HEIGHT, HIT);
  ComPtr<ID3D12Resource> hit_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  CHECK(copy(hit_texture.Get(), hit.data(), 4, true));
  std::vector<std::array<float, 4>> bounce(WIDTH * HEIGHT, {0.5f, 0.5f, 0.5f, 1.f});
  ComPtr<ID3D12Resource> bounce_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  CHECK(copy(bounce_texture.Get(), bounce.data(), 16, true));
  CHECK(execute());

  // One front pass (or `file`, another of the helper's NRD passes): compiled with `defines`, every binding from its
  // reflection bound by name to `bound` (none may be missing), the cbuffers filled by name; it runs over the view, then its
  // view_z and signal come back.
  struct Result {
    bool ran = false;
    std::vector<float> view_z;
    std::vector<std::array<float, 4>> signal;
    std::vector<uint16_t> occlusion;
    std::vector<uint32_t> normal_roughness;
  };
  std::array<uint32_t, 5> resolve = {WIDTH, HEIGHT, WIDTH, HEIGHT, 1u};  // rt_nrd_finish_sh.hlsl's grid, pixels, scale
  uint32_t sheets = 0;      // rt_nrd_finish_sh.hlsl's
  uint32_t pair_flags = 0;  // part 7's
  uint32_t bounce_bits = 0;  // bounce_guides' beside the guides' 1
  uint32_t light_packed = 0;  // part 8's
  uint32_t lobe = 0;          // part 10's: the finish's, and the front's lights_in_bounce
  uint32_t lights_in_bounce = 0;
  uint32_t trace_flags = 0;  // `flags`
  uint32_t late_layer = 0;   // part 9's
  std::array<uint32_t, 2> pair_rect = {WIDTH, HEIGHT};
  float pair_strength = 1.f;
  const auto run = [&](const std::vector<std::wstring>& defines, const std::map<std::string, ID3D12Resource*>& bound, Signal kind, bool dispatch,
                       uint32_t path_flags = 0u, const wchar_t* file = L"rt_nrd_front.hlsl", float reblur_a = 0.f) {
    Result out;
    const ComPtr<IDxcResult> result = translate(file, defines);
    if (result == nullptr) return out;
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return out;
    }
    if (!dispatch) {
      out.ran = true;
      return out;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    ComPtr<ID3D12ShaderReflection> reflection;
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&reflection)))) return out;
    D3D12_SHADER_DESC shader_desc = {};
    reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      const D3D12_DESCRIPTOR_RANGE_TYPE type = (bind.Type == D3D_SIT_CBUFFER) ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV
                                               : (bind.Type == D3D_SIT_UAV_RWTYPED) ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV
                                                                                    : D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      // The finishing passes with constants run on NRD's own root signature (nrd_d3d12.hpp Create): textures in space 0, constants at b0,
      // space 1 (NRD.hlsli NRD_CONSTANT_BUFFER_AND_SAMPLERS_SPACE_INDEX). This test's follows the shader and would not notice.
      const auto defined = [&](const wchar_t* define) { return std::ranges::find(defines, define) != defines.end(); };
      const char* const finish = (std::wstring_view(file) == L"rt_nrd_finish_sh.hlsl") ? "SH_FINISH"
                                 : defined(L"NRD_FINISH_PAIR")                         ? "PAIR_FINISH"
                                 : defined(L"NRD_FINISH_BOUNCE")                       ? "BOUNCE_FINISH"
                                 : defined(L"NRD_FINISH_REFLECT")                      ? "REFLECT_MATERIAL"
                                                                                       : nullptr;
      if (finish != nullptr && bind.Space != ((type == D3D12_DESCRIPTOR_RANGE_TYPE_CBV) ? 1u : 0u)) {
        std::printf("FAIL %s.layout: %s is not where NRD's root signature has it\n", finish, bind.Name);
        return out;
      }
      ranges.push_back({.RangeType = type, .NumDescriptors = 1, .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space,
                        .OffsetInDescriptorsFromTableStart = index});
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return out;
    if (FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) return out;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(),
                                                             .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    if (FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))) return out;
    ID3D12DescriptorHeap* const heap = pool.Descriptors(device.Get(), std::max(shader_desc.BoundResources, 1u));
    if (heap == nullptr) return out;
    // Outputs: view_z (R32F) and signal (Signal's format) and the normals (R10G10B10A2), written by the pass; the ambient's
    // input (R8, zeros).
    ComPtr<ID3D12Resource> view_z_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
    ComPtr<ID3D12Resource> signal_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> normal_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM);
    ComPtr<ID3D12Resource> ambient_signal = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
    ComPtr<ID3D12Resource> ambient_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    std::map<std::string, ID3D12Resource*> all = bound;
    const ComPtr<ID3D12Resource> no_guides = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);  // zeros: a pass's flag decides
    all.insert({{"view_z", view_z_texture.Get()}, {"normal_roughness", normal_texture.Get()}, {"ambient", ambient_texture.Get()}, {"guide_normals", no_guides.Get()}});
    ComPtr<ID3D12Resource> occlusion_signal = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
    // A caller's own `signal` (part 4: the reflections' input as ReflectPixel writes it) stays.
    all.insert({"signal", (kind == Signal::AMBIENT) ? ambient_signal.Get() : ((kind == Signal::OCCLUSION) ? occlusion_signal.Get() : signal_texture.Get())});
    std::vector<ComPtr<ID3D12Resource>> constants;
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index, handle.ptr += step) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_CBUFFER) {
        ID3D12ShaderReflectionConstantBuffer* cbuffer = reflection->GetConstantBufferByName(bind.Name);
        D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
        cbuffer->GetDesc(&cbuffer_desc);
        const UINT size = (cbuffer_desc.Size + 255u) & ~255u;
        constants.push_back(pool.Buffer(device.Get(), size, D3D12_HEAP_TYPE_UPLOAD));
        uint8_t* mapped = nullptr;
        constants.back()->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
        std::memset(mapped, 0, size);
        const auto set = [&](const char* name, const void* value, size_t value_size) {
          D3D12_SHADER_VARIABLE_DESC variable = {};
          if (SUCCEEDED(cbuffer->GetVariableByName(name)->GetDesc(&variable))) std::memcpy(mapped + variable.StartOffset, value, std::min<size_t>(value_size, variable.Size));
        };
        const std::array<uint32_t, 3> sizes = {WIDTH, HEIGHT, 1u};
        set("width", &sizes[0], 4);
        set("height", &sizes[1], 4);
        set("bounce_width", &sizes[0], 4);
        set("bounce_height", &sizes[1], 4);
        set("bounce_scale", &sizes[2], 4);
        set("path_flags", &path_flags, 4);
        const uint32_t all_lights_in_bounce = lights_in_bounce | (all.contains("water_lobe") ? LIGHTS_WATER_LOBE : 0u);
        set("lights_in_bounce", &all_lights_in_bounce, 4);
        set("sun_cone", &SUN_CONE, 4);
        set("grass_shadow_range", &reblur_a, 4);  // ReblurHitDistanceParameters' A (0: none sent)
        set("flags", &trace_flags, 4);
        set("late_layer", &late_layer, 4);
        set("late_unproject", unproject.data(), sizeof(unproject));
        const uint32_t bounce_guides = (((path_flags & PATH_GUIDES) != 0u) ? 1u : 0u) | bounce_bits;
        set("bounce_guides", &bounce_guides, 4);
        set("grid", &resolve[0], 8);
        set("pixels", &resolve[2], 8);
        set("scale", &resolve[4], 4);
        set("sheets", &sheets, 4);
        set("depth_row", &view_projection[12], 16);
        set("camera", &camera, sizeof(camera));
        set("pair_width", &pair_rect[0], 4);
        set("pair_height", &pair_rect[1], 4);
        set("pair_size", pair_rect.data(), 8);
        set("pair_strength", &pair_strength, 4);
        const float one_over_strength = 1.f / pair_strength;
        set("one_over_strength", &one_over_strength, 4);
        set("pair_flags", &pair_flags, 4);
        set("light_packed", &light_packed, 4);
        set("lobe", &lobe, 4);
        set("view_projection", view_projection.data(), sizeof(view_projection));
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants.back()->GetGPUVirtualAddress(), .SizeInBytes = size};
        device->CreateConstantBufferView(&view, handle);
        continue;
      }
      // What a host may not have, nothing there, 0, unless the caller gives it: the drawn triangles' normals (rt_scene.hlsli geo_normals), the
      // rivers' waves (rt_camera.hlsli water_lobe), the surfaces' F0, table cloth in the view, what mirrors show (PAIR_MIRRORS).
      static const std::map<std::string_view, DXGI_FORMAT> MAY_LACK = {
          {"geo_normals", DXGI_FORMAT_R32_UINT}, {"water_lobe", DXGI_FORMAT_R32G32_UINT}, {"specular_f0_guide", DXGI_FORMAT_R8G8B8A8_UNORM}, {"seen_cloth", DXGI_FORMAT_R8_UNORM},
          {"guide_albedo", DXGI_FORMAT_R8G8B8A8_UNORM}, {"render_motion", DXGI_FORMAT_R16G16B16A16_FLOAT}, {"mirrored_way", DXGI_FORMAT_R32_FLOAT},
          {"pt_psr_motion", DXGI_FORMAT_R32G32B32A32_FLOAT}, {"pt_psr_normal", DXGI_FORMAT_R32G32B32A32_FLOAT}, {"pt_psr_albedo", DXGI_FORMAT_R32_UINT},
          {"pt_psr_specular", DXGI_FORMAT_R32_UINT}, {"pt_psr_light", DXGI_FORMAT_R32_UINT}, {"pair_threshold_mix", DXGI_FORMAT_R8_UNORM}, {"mirrored_motion", DXGI_FORMAT_R32G32B32A32_FLOAT},
          {"seen_matte_colour", DXGI_FORMAT_R32_UINT}, {"seen_shine_colour", DXGI_FORMAT_R32_UINT}};
      if (const auto lacks = MAY_LACK.find(bind.Name); lacks != MAY_LACK.end() && !all.contains(bind.Name)) {
        if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC none = {.Format = lacks->second, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          device->CreateUnorderedAccessView(nullptr, nullptr, &none, handle);
        } else {
          const D3D12_SHADER_RESOURCE_VIEW_DESC none = {.Format = lacks->second, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
          device->CreateShaderResourceView(nullptr, &none, handle);
        }
        continue;
      }
      const auto found = all.find(bind.Name);
      if (found == all.end()) {
        std::printf("FAIL: the pass binds %s, which the test does not fill\n", bind.Name);
        return out;
      }
      if (bind.Type == D3D_SIT_UAV_RWTYPED) {
        const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = found->second->GetDesc().Format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
        device->CreateUnorderedAccessView(found->second, nullptr, &view, handle);
      } else {
        const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = found->second->GetDesc().Format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
        device->CreateShaderResourceView(found->second, &view, handle);
      }
    }
    list->SetDescriptorHeaps(1, &heap);
    list->SetComputeRootSignature(root.Get());
    list->SetPipelineState(pipeline.Get());
    list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    if (!execute()) return out;
    out.view_z.resize(WIDTH * HEIGHT);
    out.signal.resize(WIDTH * HEIGHT);
    out.occlusion.resize(WIDTH * HEIGHT);
    out.normal_roughness.resize(WIDTH * HEIGHT);
    out.ran = copy(view_z_texture.Get(), out.view_z.data(), 4, false) && copy(signal_texture.Get(), out.signal.data(), 16, false)
              && copy(occlusion_signal.Get(), out.occlusion.data(), 2, false)
              && copy(normal_texture.Get(), out.normal_roughness.data(), 4, false);
    return out;
  };

  // A pass's view z (and with `bounce` its compressed hit distance) against the exact values: the texels off by more than
  // the float rounding.
  const auto wrong_texels = [&](const Result& result, bool bounce_signal) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < positions.size(); ++index) {
      const bool sky = positions[index][3] <= 0.f;
      const float expected = sky ? SKY_VIEW_Z : view_z[index];
      bool ok = std::abs(result.view_z[index] - expected) <= 2e-5f * expected;
      if (bounce_signal) {
        const float norm = sky ? 0.f : 2.f * HIT / (HIT + 3.f + 0.1f * view_z[index]);
        ok = ok && std::abs(result.signal[index][3] - norm) <= 2e-5f;
      }
      wrong += ok ? 0u : 1u;
    }
    return wrong;
  };
  const std::map<std::string, ID3D12Resource*> ambient_inputs = {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}};
  const std::map<std::string, ID3D12Resource*> bounce_inputs = {
      {"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"hit_distance", hit_texture.Get()}, {"bounce", bounce_texture.Get()}};
  int failures = 0;

  // 6: a normal of its own a 16 x 16 block (tilted from the plane's, both z signs), none in every fourth, the surface's other
  // side in another, one bent past its edge in a third; a roughness of its own a column block, from a mirror's; a sun ray of
  // its own a column of 8; a coloured light, a hit distance and an AO of its own at every texel.
  const auto half_of = [](uint16_t value) { return DirectX::PackedVector::XMConvertHalfToFloat(value); };
  const Vec3 plane_normal = Normalize({-0.25f, 1.f, 0.f});
  constexpr std::array<float, 6> ROUGHNESS = {0.f, 0.02f, 0.049f, 0.3f, 0.6f, 1.f};
  // Lit, blocked at 0 m, at 4 m, half through at 2000 m, a quarter through past half's largest radius, almost lit, through smoke alone.
  constexpr std::array<std::array<float, 2>, 7> SUN_RAYS = {{{1.f, 0.f}, {0.f, 0.f}, {0.f, 4.f}, {0.5f, 2000.f}, {0.25f, 60000.f}, {0.99f, 12.f}, {0.6f, 0.f}}};
  constexpr std::array<uint8_t, 4> SUN_TINT = {51, 102, 204, 0};  // Coloured Shadows: 1 - the filter, read with PATH_TINT alone
  std::vector<std::array<uint8_t, 4>> lane_tint(WIDTH * HEIGHT, SUN_TINT);
  std::vector<std::array<float, 4>> lane_normal(WIDTH * HEIGHT);
  std::vector<float> lane_rough(WIDTH * HEIGHT);
  std::vector<std::array<float, 2>> lane_rays(WIDTH * HEIGHT);
  std::vector<std::array<float, 4>> lane_light(WIDTH * HEIGHT);  // rgb, its hit distance (metres)
  std::vector<float> lane_hit(WIDTH * HEIGHT);
  std::vector<uint8_t> lane_ambient(WIDTH * HEIGHT);
  std::vector<uint16_t> lane_trace_signal(WIDTH * HEIGHT);  // the trace's own R16_FLOAT one, 0 to 2: another value than `ambient`'s
  // The drawn triangle's normal: one of its own a 16 x 16 block, packed as the add-on's draws pack it [NV: Donut (MIT)
  // include/donut/shaders/utils.hlsli:55-78, ndirToOctUnorm32]; by blocks of 64 x 16 none, a far tree's mark, a flat soldier's, the
  // campaign sea's (rt_positions.cs_5_0.hlsl FACE_UP) and the last texel below the marks. lane_face: 0 where the depth's has to stand.
  std::vector<uint32_t> lane_face_texel(WIDTH * HEIGHT);
  std::vector<Vec3> lane_face(WIDTH * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      const size_t index = (size_t{y} * WIDTH) + x;
      const uint32_t block = (x / 16) + (y / 16);
      Vec3 normal = Normalize({std::sin(static_cast<float>(block)) * 0.6f, 1.f, std::cos(static_cast<float>(block) * 1.7f) * 0.9f});
      if (block % 8 == 1) normal = Scale(Normalize({normal.x * 0.4f, normal.y, normal.z * 0.4f}), -1.f);
      if (block % 8 == 5) normal = Normalize({0.2f, -0.3f, 1.f});  // 109 degrees from the plane's
      // 125 degrees from the plane's and still turned to the camera: never the other side of a triangle the camera sees.
      if (block % 8 == 2) normal = Add(Scale(plane_normal, std::cos(2.1816616f)), Scale(Normalize(Add(Scale(forward, -1.f), Scale(plane_normal, Dot(forward, plane_normal)))), std::sin(2.1816616f)));
      lane_normal[index] = (block % 4 == 3) ? std::array<float, 4>{} : std::array<float, 4>{normal.x, normal.y, normal.z, 0.f};
      // The material: ground, a plant, a soldier (aa_rr_guides.cs MaterialId); past them the same with the light's two marks and what does not shine (material_id.hlsli).
      lane_normal[index][3] = std::array{0.f, 2.f, 3.f, GUIDE_LIT_BEHIND, GUIDE_LIT_BEHIND + 2.f, GUIDE_LIT_BEHIND + 3.f, GUIDE_GLINT, GUIDE_GLINT + 3.f, GUIDE_GLINT + NO_SHINE_MARK, GUIDE_LIT_BEHIND + NO_SHINE_MARK}[(index / 5) % 10];
      lane_rough[index] = ROUGHNESS[(x / 16) % ROUGHNESS.size()];
      lane_rays[index] = SUN_RAYS[(x / 8) % SUN_RAYS.size()];
      lane_hit[index] = static_cast<float>(index % 97u) * 0.25f;
      lane_light[index] = {static_cast<float>(index % 7u) * 0.5f, static_cast<float>(index % 5u) * 0.75f, static_cast<float>(index % 11u) * 0.25f, lane_hit[index]};
      lane_ambient[index] = static_cast<uint8_t>((index * 7919u) % 256u);
      lane_trace_signal[index] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>((index * 104729u) % 65536u) / 32767.5f);
      constexpr std::array<uint32_t, 5> FIXED_TEXELS = {0u, 0xFFFFFFFFu, 0xFFFFFFFEu, 0xFFFE7FFFu, 0xFFFEFFFEu};
      constexpr std::array<Vec3, 5> FIXED_FACES = {{{}, {}, {}, {0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}}};
      if (const uint32_t kind = ((x / 64) + (y / 16)) % 8; kind < FIXED_TEXELS.size()) {
        lane_face_texel[index] = FIXED_TEXELS[kind];
        lane_face[index] = FIXED_FACES[kind];
      } else {
        const auto turn = static_cast<float>(((x / 16) * 7u) + ((y / 16) * 13u));
        const Vec3 face = Normalize({std::sin(turn * 2.1f) * 0.8f, std::cos(turn * 1.3f) * 0.9f, std::sin((turn * 0.7f) + 1.f) + 0.05f});
        const float sum = std::abs(face.x) + std::abs(face.y) + std::abs(face.z);
        const std::array<float, 2> upper = {face.x / sum, face.y / sum};
        const std::array<float, 2> lower = {(1.f - std::abs(upper[1])) * (upper[0] >= 0.f ? 1.f : -1.f), (1.f - std::abs(upper[0])) * (upper[1] >= 0.f ? 1.f : -1.f)};
        const auto& octahedron = (face.z < 0.f ? lower : upper);
        const auto half = [&](size_t axis) { return static_cast<uint32_t>(std::clamp((octahedron[axis] * 0.5f) + 0.5f, 0.f, 1.f) * 65534.f); };
        lane_face_texel[index] = half(0) | (half(1) << 16);
        lane_face[index] = face;
      }
    }
  }
  const auto filled = [&](DXGI_FORMAT format, void* texels, uint32_t texel_size) {
    ComPtr<ID3D12Resource> made = texture(WIDTH, HEIGHT, format);
    copy(made.Get(), texels, texel_size, true);
    return made;
  };
  const ComPtr<ID3D12Resource> lane_normal_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, lane_normal.data(), 16);
  const ComPtr<ID3D12Resource> lane_rough_texture = filled(DXGI_FORMAT_R32_FLOAT, lane_rough.data(), 4);
  const ComPtr<ID3D12Resource> lane_rays_texture = filled(DXGI_FORMAT_R32G32_FLOAT, lane_rays.data(), 8);
  const ComPtr<ID3D12Resource> lane_light_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, lane_light.data(), 16);
  // The Light Bounce as the paths leave it: the camera's distance in w. And with texels between that have no base colour: light 0, w 0.
  const auto colourless = [](size_t index) { return index % 5u == 2u; };
  std::vector<std::array<float, 4>> lane_bounce = lane_light;
  for (size_t index = 0; index < lane_bounce.size(); ++index) lane_bounce[index][3] = positions[index][3];
  const ComPtr<ID3D12Resource> lane_bounce_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, lane_bounce.data(), 16);
  for (size_t index = 0; index < lane_bounce.size(); ++index) {
    if (colourless(index)) lane_bounce[index] = {};
  }
  const ComPtr<ID3D12Resource> lane_colourless_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, lane_bounce.data(), 16);
  const ComPtr<ID3D12Resource> lane_hit_texture = filled(DXGI_FORMAT_R32_FLOAT, lane_hit.data(), 4);
  const ComPtr<ID3D12Resource> lane_ambient_texture = filled(DXGI_FORMAT_R8_UNORM, lane_ambient.data(), 1);
  const ComPtr<ID3D12Resource> lane_tint_texture = filled(DXGI_FORMAT_R8G8B8A8_UNORM, lane_tint.data(), 4);
  const ComPtr<ID3D12Resource> lane_face_texture = filled(DXGI_FORMAT_R32_UINT, lane_face_texel.data(), 4);
  const ComPtr<ID3D12Resource> penumbra_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
  const ComPtr<ID3D12Resource> translucency_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const ComPtr<ID3D12Resource> ambient_view_z_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  const ComPtr<ID3D12Resource> ambient_normal_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM);
  CHECK(execute());
  staging.clear();
  // NRD's IN_NORMAL_ROUGHNESS [NV: NRD.hlsli _NRD_DecodeNormalRoughness101010]: the normal, its linear roughness in w.
  const auto decoded = [](uint32_t packed) {
    const float x = static_cast<float>(packed & 1023u) / 1023.f;
    const float y = static_cast<float>((packed >> 10) & 1023u) / 1023.f;
    const float t = (static_cast<float>((packed >> 20) & 1023u) / 1023.f * 2.f) - 1.f;
    const Vec3 found = {x - y, x + y - 1.f, 0.f};
    const Vec3 normal = Normalize({found.x, found.y, ((t < 0.f) ? -1.f : 1.f) * (1.f - std::abs(found.x) - std::abs(found.y))});
    return std::array<float, 4>{normal.x, normal.y, normal.z, std::abs(t)};
  };
  // The lobe's linear roughness, sqrt(alpha) (rr_specular.hlsli ReflectAlphaOf).
  const auto lobe_roughness = [](float roughness) {
    const float gloss = 1.f - roughness;
    return std::sqrt(0.0064f / std::max(gloss * gloss, 0.0625f));
  };
  // A row's texels that are wrong, `wrong(index)`; every texel is asked. With argv[6] (a planted fault's run) that row alone is asked,
  // and the run ends with it: the other rows' comparisons were 20 s of all processors beside 1 % of the card.
  std::string only_row = (argc > 6 && !translate_alone) ? argv[6] : "";
  // Whether a pass is needed for that row: `part` is its name up to a dot.
  const auto wants = [&](const std::string& part) { return only_row.empty() || only_row.starts_with(part + "."); };
  const auto expect = [&](const std::string& row, const auto& wrong) {
    if (!only_row.empty() && row != only_row) return 0u;
    std::atomic_uint32_t all_wrong = 0;
    tw_test::InParallel(HEIGHT, [&](size_t y) {
      uint32_t row_wrong = 0;
      for (size_t index = y * WIDTH; index < (y + 1) * WIDTH; ++index) row_wrong += wrong(index) ? 1u : 0u;
      all_wrong += row_wrong;
    }, 8);
    const uint32_t count = all_wrong;
    std::printf("%s %s: wrong at %u of %u texels\n", (count == 0) ? "ok  " : "FAIL", row.c_str(), count, WIDTH * HEIGHT);
    failures += (count == 0) ? 0 : 1;
    if (!only_row.empty()) throw RowDone();
    return count;
  };
  // Surface texels, up to the camera's far plane, where a depth buffer ends: the test's plane goes on to 5e7 m at its horizon,
  // where the depth's normal is noise. `faces`: the pass had the drawn triangles' own normals.
  const auto expect_normal = [&](const std::string& row, const std::vector<uint32_t>& packed, bool guides, bool turned, bool faces = false,
                                 const std::function<bool(size_t)>& judged_apart = [](size_t) { return false; }) {
    expect(row, [&](size_t index) {
      if (positions[index][3] <= 0.f || view_z[index] > far_z || judged_apart(index)) return false;
      const std::array<float, 4> found = decoded(packed[index]);
      const Vec3 guide = {lane_normal[index][0], lane_normal[index][1], lane_normal[index][2]};
      const Vec3 own = (faces && Dot(lane_face[index], lane_face[index]) > 0.f) ? lane_face[index] : plane_normal;
      Vec3 expected = own;
      const float to_camera = Dot(guide, Normalize(Add(camera, {-positions[index][0], -positions[index][1], -positions[index][2]})));
      if (guides && turned && std::abs(to_camera) < 1e-4f) return false;  // edge-on to the camera: either way
      if (guides && turned && std::abs(Dot(guide, own) + 0.5f) < 1e-3f) return false;  // at GUIDE_BEHIND itself (rt_nrd_normal.hlsli)
      if (guides && Dot(guide, guide) > 0.f) expected = (turned && Dot(guide, own) < -0.5f && to_camera < 0.f) ? Scale(guide, -1.f) : guide;
      return !(Dot({found[0], found[1], found[2]}, expected) >= 0.9999f);
    });
    // Its material as NRD reads it back [NV: NRD.hlsli NRD_FrontEnd_UnpackNormalAndRoughness, the two alpha bits x 3], without the light's bits and the no-shine mark; the sky's 0.
    expect(row + "_id", [&](size_t index) {
      return !judged_apart(index) && static_cast<float>(packed[index] >> 30) != ((guides && positions[index][3] > 0.f) ? std::fmod(lane_normal[index][3], GUIDE_LIT_BEHIND) : 0.f);
    });
  };
  // NRD's radiance and hit distance packed; `a`: the hit distance's constant part, below 0: the lane's distance is compressed
  // already and only held to 0 to 2.
  const auto expect_radiance = [&](const std::string& row, const Result& result, float a, const auto& roughness_at) {
    expect(row + ".radiance", [&](size_t index) {
      const std::array<float, 4>& light = lane_light[index];
      const float shown = (positions[index][3] > 0.f) ? 1.f : 0.f;
      const std::array<float, 3> packed = {(light[0] * 0.25f) + (light[1] * 0.5f) + (light[2] * 0.25f), (light[0] - light[2]) * 0.5f,
                                           (light[1] * 0.5f) - ((light[0] + light[2]) * 0.25f)};
      bool same = true;
      for (size_t channel = 0; channel < 3; ++channel) same = same && std::abs(result.signal[index][channel] - (packed[channel] * shown)) <= 1e-5f;
      return !same;
    });
    expect(row + ".hit_distance", [&](size_t index) {
      const float roughness = roughness_at(index);
      const float lobe = (1.f - std::exp2(-200.f * roughness * roughness)) * std::sqrt(roughness);
      const float reach = (a + (0.1f * view_z[index])) * (20.f + ((1.f - 20.f) * lobe));
      const float compressed = (a < 0.f) ? std::clamp(lane_hit[index], 0.f, 2.f) : 2.f * lane_hit[index] / (lane_hit[index] + reach);
      const float expected = (positions[index][3] > 0.f) ? compressed : 0.f;
      return !(std::abs(result.signal[index][3] - expected) <= 1e-4f);
    });
  };
  const auto expect_sun = [&](const std::string& row, bool tinted, bool late = false) {
    const auto none = [&](size_t index) { return positions[index][3] <= 0.f || (late && view_z[index] > far_z); };
    std::vector<uint16_t> penumbras(WIDTH * HEIGHT);
    std::vector<uint32_t> through(WIDTH * HEIGHT);
    if (!copy(penumbra_texture.Get(), penumbras.data(), 2, false) || !copy(translucency_texture.Get(), through.data(), 4, false)) return false;
    const auto open = [&](size_t index) { return none(index) || lane_rays[index][0] >= 0.999f; };
    const auto lit = [&](size_t index) { return open(index) || (lane_rays[index][0] > 0.f && lane_rays[index][1] == 0.f); };
    expect(row + ".penumbra", [&](size_t index) {
      const float expected = lit(index) ? 65504.f : std::min(lane_rays[index][1] * SUN_CONE * 0.5f, 32768.f);
      return !(std::abs(half_of(penumbras[index]) - expected) <= expected * 1e-3f);
    });
    expect(row + ".translucency", [&](size_t index) {
      // The colour the light came through with, where Coloured Shadows (PATH_TINT) wrote one: also on a pixel that is lit.
      const auto share = [&](size_t channel) {
        const float through_it = none(index) ? 1.f : (open(index) && !tinted ? 1.f : lane_rays[index][0]);
        const float colour = (tinted && !none(index)) ? 1.f - static_cast<float>(SUN_TINT[channel]) / 255.f : 1.f;
        return static_cast<uint32_t>(std::lround(through_it * colour * 255.f));
      };
      const uint32_t expected = (lit(index) ? 255u : 0u) | (share(0) << 8) | (share(1) << 16) | (share(2) << 24);
      bool same = true;
      for (uint32_t shift = 0; shift < 32; shift += 8) same = same && std::abs(static_cast<int>((through[index] >> shift) & 255u) - static_cast<int>((expected >> shift) & 255u)) <= 1;
      return !same;
    });
    return true;
  };
  const auto expect_ambient = [&](const std::string& row, ID3D12Resource* signal, bool traced) {
    std::vector<uint16_t> written(WIDTH * HEIGHT);
    if (!copy(signal, written.data(), 2, false)) return false;
    expect(row, [&](size_t index) {
      const float expected = (positions[index][3] <= 0.f) ? 0.f : (traced ? half_of(lane_trace_signal[index]) : static_cast<float>(lane_ambient[index]) * 2.f / 255.f);
      return !(std::abs(half_of(written[index]) - expected) <= expected * 0.0009765625f);  // a half's step
    });
    return true;
  };
  const auto expect_depth = [&](const std::string& row, const std::vector<float>& found) {
    expect(row, [&](size_t index) {
      const float expected = (positions[index][3] > 0.f) ? view_z[index] : SKY_VIEW_Z;
      return !(std::abs(found[index] - expected) <= 2e-5f * expected);
    });
  };
  std::map<std::string, ID3D12Resource*> lane_inputs = {{"positions", positions_texture.Get()},
                                                        {"sun", sun_texture.Get()},
                                                        {"guide_normals", lane_normal_texture.Get()},
                                                        {"guide_roughness", lane_rough_texture.Get()},
                                                        {"sun_rays", lane_rays_texture.Get()},
                                                        {"tint", lane_tint_texture.Get()},
                                                        {"bounce", lane_light_texture.Get()},
                                                        {"hit_distance", lane_hit_texture.Get()},
                                                        {"ambient", lane_ambient_texture.Get()},
                                                        {"penumbra", penumbra_texture.Get()},
                                                        {"translucency", translucency_texture.Get()},
                                                        {"ambient_view_z", ambient_view_z_texture.Get()},
                                                        {"ambient_normal_roughness", ambient_normal_texture.Get()}};
  const bool pair_alone = argc > 4 && std::strcmp(argv[4], "pair") == 0;
  // Parts 6 to 10; 0: run to their end.
  const auto parts = [&]() -> int {
  if (!pair_alone && (wants("LATE_SUN") || wants("LATE_SUN_SOLID"))) {
    // 9: the same view as a late surface. Its place comes back from the depth, so the rows here look at the light alone.
    std::vector<float> late_depths(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> late_normals(WIDTH * HEIGHT);
    for (size_t index = 0; index < late_depths.size(); ++index) {
      if (positions[index][3] <= 0.f || view_z[index] > far_z) continue;
      late_depths[index] = depth_scale * (1.f - (near_z / view_z[index]));
      late_normals[index] = {plane_normal.x, plane_normal.y, plane_normal.z, 1.f};
    }
    const ComPtr<ID3D12Resource> late_depth_texture = filled(DXGI_FORMAT_R32_FLOAT, late_depths.data(), 4);
    const ComPtr<ID3D12Resource> late_surface_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, late_normals.data(), 16);
    CHECK(execute());
    std::map<std::string, ID3D12Resource*> inputs = lane_inputs;
    inputs["late_depth"] = late_depth_texture.Get();
    inputs["late_surface"] = late_surface_texture.Get();
    for (const bool solid : {false, true}) {
      std::vector<std::wstring> defines = {L"NRD_FRONT_SUN", L"LATE_SURFACE"};
      if (solid) defines.push_back(L"LATE_SOLID_VIEWS");
      const std::string row = solid ? "LATE_SUN_SOLID" : "LATE_SUN";
      if (!wants(row)) continue;
      late_layer = solid ? 1u : 0u;
      CHECK(run(defines, inputs, Signal::COLOUR, true, PATH_GUIDES).ran && expect_sun(row, false, true));
      CHECK(run(defines, inputs, Signal::COLOUR, true, PATH_GUIDES | PATH_TINT).ran && expect_sun(row + ".tinted", true, true));
    }
    late_layer = 0;
  }
  if (!pair_alone && wants("SUN_FINISH")) {
    // The finish: SIGMA's output of its own a texel, every value of a channel in it.
    std::vector<std::array<uint8_t, 4>> denoised(WIDTH * HEIGHT);
    std::vector<float> depths(WIDTH * HEIGHT);
    for (size_t index = 0; index < denoised.size(); ++index) {
      denoised[index] = {static_cast<uint8_t>(index), static_cast<uint8_t>(index * 7u), static_cast<uint8_t>(index >> 8), static_cast<uint8_t>((index * 104729u) >> 16)};
      if (index % 13 == 0) denoised[index] = {};
      depths[index] = (positions[index][3] > 0.f) ? view_z[index] : SKY_VIEW_Z;
    }
    constexpr std::array<uint8_t, 4> BEFORE = {9, 8, 7, 6};
    std::vector<std::array<uint8_t, 4>> filter(WIDTH * HEIGHT, BEFORE);
    std::vector<uint8_t> visibility(WIDTH * HEIGHT, 5);
    const ComPtr<ID3D12Resource> denoised_texture = filled(DXGI_FORMAT_R8G8B8A8_UNORM, denoised.data(), 4);
    const ComPtr<ID3D12Resource> depths_texture = filled(DXGI_FORMAT_R32_FLOAT, depths.data(), 4);
    const ComPtr<ID3D12Resource> filter_texture = filled(DXGI_FORMAT_R8G8B8A8_UNORM, filter.data(), 4);
    const ComPtr<ID3D12Resource> visibility_texture = filled(DXGI_FORMAT_R8_UNORM, visibility.data(), 1);
    CHECK(execute());
    CHECK(run({L"NRD_FINISH_SUN", L"NRD_FINISH_VIEW_Z"},
              {{"denoised", denoised_texture.Get()}, {"view_z", depths_texture.Get()}, {"written", visibility_texture.Get()}, {"tint", filter_texture.Get()}}, Signal::COLOUR, true, 0u,
              L"rt_nrd_finish.hlsl")
              .ran);
    CHECK(copy(filter_texture.Get(), filter.data(), 4, false) && copy(visibility_texture.Get(), visibility.data(), 1, false));
    expect("SUN_FINISH.light", [&](size_t index) {
      if (depths[index] >= SKY_VIEW_Z) return visibility[index] != 255;  // the sky, and the tilted ground's places beyond SKY_VIEW_Z
      bool same = true;
      for (size_t channel = 0; channel < 3; ++channel) {
        const float shadow = static_cast<float>(denoised[index][channel + 1]) / 255.f;
        const float shown = static_cast<float>(visibility[index]) * (255.f - static_cast<float>(filter[index][channel])) / 255.f;
        same = same && std::abs(shown - (shadow * shadow * 255.f)) <= 1.5f;
      }
      return !same;
    });
    expect("SUN_FINISH.alpha", [&](size_t index) { return (depths[index] < SKY_VIEW_Z) ? filter[index][3] != BEFORE[3] : filter[index] != BEFORE; });
  }
  for (const uint32_t path_flags : {PATH_GUIDES | PATH_AO_SIGNAL, PATH_GUIDES | PATH_AO_OPEN_SHARE, 0u}) {
    if (pair_alone) break;
    const bool guides = (path_flags & PATH_GUIDES) != 0u;
    const bool open_share = (path_flags & PATH_AO_OPEN_SHARE) != 0u;
    const std::string with = open_share ? "open share " : (guides ? "" : "no flags ");
    const bool sh_finish = guides && !open_share && wants("SH_FINISH");
    if (!sh_finish && std::ranges::none_of(std::array{"AMBIENT", "SUN", "SUN_AMBIENT", "BOUNCE", "BOUNCE_SH", "REFLECT"}, [&](const char* pass) { return wants(with + pass); })) continue;
    const bool ambient_guides = guides && !open_share;
    const bool traced_signal = (path_flags & PATH_AO_SIGNAL) != 0u;
    // The ambient's signal holds the trace's own before the front runs.
    const ComPtr<ID3D12Resource> alone = filled(DXGI_FORMAT_R16_FLOAT, lane_trace_signal.data(), 2);
    const ComPtr<ID3D12Resource> beside = filled(DXGI_FORMAT_R16_FLOAT, lane_trace_signal.data(), 2);
    CHECK(execute());
    std::map<std::string, ID3D12Resource*> inputs = lane_inputs;
    inputs["signal"] = alone.Get();
    inputs["ambient_signal"] = beside.Get();
    if (wants(with + "AMBIENT")) {
    const Result ambient = run({L"NRD_FRONT_AMBIENT"}, inputs, Signal::OCCLUSION, true, path_flags);
    CHECK(ambient.ran);
    expect_depth(with + "AMBIENT.view_z", ambient.view_z);
    expect_normal(with + "AMBIENT.normal", ambient.normal_roughness, ambient_guides, true);
    CHECK(expect_ambient(with + "AMBIENT.signal", alone.Get(), traced_signal));
    }
    if (wants(with + "SUN")) {
    const Result sun_alone = run({L"NRD_FRONT_SUN"}, inputs, Signal::COLOUR, true, path_flags);
    CHECK(sun_alone.ran);
    expect_depth(with + "SUN.view_z", sun_alone.view_z);
    expect_normal(with + "SUN.normal", sun_alone.normal_roughness, guides, true);
    CHECK(expect_sun(with + "SUN", false));
    inputs["geo_normals"] = lane_face_texture.Get();
    const Result sun_tinted = run({L"NRD_FRONT_SUN"}, inputs, Signal::COLOUR, true, path_flags | PATH_TINT);
    inputs.erase("geo_normals");
    CHECK(sun_tinted.ran);
    expect_normal(with + "SUN.tinted.normal", sun_tinted.normal_roughness, guides, true, true);
    CHECK(expect_sun(with + "SUN.tinted", true));
    }
    if (wants(with + "SUN_AMBIENT")) {
    const Result both = run({L"NRD_FRONT_SUN", L"NRD_FRONT_AMBIENT"}, inputs, Signal::COLOUR, true, path_flags);
    CHECK(both.ran);
    std::vector<uint32_t> ambient_normals(WIDTH * HEIGHT);
    std::vector<float> ambient_view(WIDTH * HEIGHT);
    CHECK(copy(ambient_normal_texture.Get(), ambient_normals.data(), 4, false) && copy(ambient_view_z_texture.Get(), ambient_view.data(), 4, false));
    expect_depth(with + "SUN_AMBIENT.view_z", both.view_z);
    expect_depth(with + "SUN_AMBIENT.ambient_view_z", ambient_view);
    expect_normal(with + "SUN_AMBIENT.normal", both.normal_roughness, guides, true);
    expect_normal(with + "SUN_AMBIENT.ambient_normal", ambient_normals, ambient_guides, true);
    CHECK(expect_ambient(with + "SUN_AMBIENT.signal", beside.Get(), traced_signal));
    CHECK(expect_sun(with + "SUN_AMBIENT", false));
    }
    if (open_share) continue;  // the trace's bit: the other fronts' requests never hold it
    const float reblur_a = guides ? 0.12f : 0.f;  // the campaign's 3 m; none sent: 3
    std::map<std::string, ID3D12Resource*> bounce_lane = lane_inputs;
    if (sh_finish || wants(with + "BOUNCE") || wants(with + "BOUNCE_SH")) {
    bounce_lane["bounce"] = lane_colourless_texture.Get();
    const Result bounce_colourless = run({L"NRD_FRONT_BOUNCE"}, bounce_lane, Signal::COLOUR, true, path_flags, L"rt_nrd_front.hlsl", reblur_a);
    bounce_lane["bounce"] = lane_bounce_texture.Get();
    const Result bounce_result = run({L"NRD_FRONT_BOUNCE"}, bounce_lane, Signal::COLOUR, true, path_flags, L"rt_nrd_front.hlsl", reblur_a);
    CHECK(bounce_result.ran && bounce_colourless.ran);
    // A texel without a base colour lies beyond NRD's range with light 0; the ones between are as without it.
    expect(with + "BOUNCE.colourless", [&](size_t index) {
      if (colourless(index)) return bounce_colourless.view_z[index] != SKY_VIEW_Z || bounce_colourless.signal[index] != std::array<float, 4>{};
      return bounce_colourless.view_z[index] != bounce_result.view_z[index] || bounce_colourless.signal[index] != bounce_result.signal[index]
             || bounce_colourless.normal_roughness[index] != bounce_result.normal_roughness[index];
    });
    expect_depth(with + "BOUNCE.view_z", bounce_result.view_z);
    expect_normal(with + "BOUNCE.normal", bounce_result.normal_roughness, guides, false);
    expect_radiance(with + "BOUNCE", bounce_result, guides ? 0.12f : 3.f, [](size_t) { return 1.f; });
    if (wants(with + "BOUNCE")) {
    // The rays' own compressed distance as it is; its bit alone holds no guides.
    bounce_bits = 2u;
    bounce_lane["geo_normals"] = lane_face_texture.Get();
    const Result bounce_compressed = run({L"NRD_FRONT_BOUNCE"}, bounce_lane, Signal::COLOUR, true, path_flags, L"rt_nrd_front.hlsl", reblur_a);
    bounce_lane.erase("geo_normals");
    bounce_bits = 0u;
    CHECK(bounce_compressed.ran);
    expect_normal(with + "BOUNCE.compressed.normal", bounce_compressed.normal_roughness, guides, false, true);
    expect_radiance(with + "BOUNCE.compressed", bounce_compressed, -1.f, [](size_t) { return 1.f; });
    }
    // SH mode (NRD_SH; REBLUR_DIFFUSE_SH): the same light and hit distance as Y, Co, Cg and w, and the direction the paths
    // left in IN_DIFF_SH1 x Y [NV: NRD.hlsli _NRD_SG_Create]; then its resolve at the render pixels (rt_nrd_finish_sh.hlsl)
    // over those very texels, at one texel a pixel and at a quarter of them, against NVIDIA's formulas written out here.
    const auto direction_of = [](size_t index) {
      const auto turn = static_cast<float>((index * 7919u) % 6283u) * 0.001f;
      return std::array<float, 4>{0.8f * std::cos(turn), 0.5f, 0.6f * std::sin(turn), 0.f};
    };
    std::vector<std::array<float, 4>> sh1(WIDTH * HEIGHT);
    for (size_t index = 0; index < sh1.size(); ++index) sh1[index] = direction_of(index);
    const ComPtr<ID3D12Resource> sh1_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, sh1.data(), 16);
    CHECK(execute());
    bounce_lane["signal_direction"] = sh1_texture.Get();
    const Result sh_front = run({L"NRD_FRONT_BOUNCE", L"NRD_SH"}, bounce_lane, Signal::COLOUR, true, path_flags, L"rt_nrd_front.hlsl", reblur_a);
    CHECK(sh_front.ran && copy(sh1_texture.Get(), sh1.data(), 16, false));
    expect_normal(with + "BOUNCE_SH.normal", sh_front.normal_roughness, guides, false);
    const auto chroma_of = [&](size_t index) {
      const std::array<float, 4>& light = lane_light[index];
      return std::array<float, 3>{(0.25f * light[0]) + (0.5f * light[1]) + (0.25f * light[2]), 0.5f * (light[0] - light[2]), (0.5f * light[1]) - (0.25f * (light[0] + light[2]))};
    };
    const auto near_to = [](float found, float expected, float scale) { return std::abs(found - expected) <= 1e-3f * std::max(scale, 1e-3f); };
    expect(with + "BOUNCE_SH.light", [&](size_t index) {
      const std::array<float, 3> light = (positions[index][3] > 0.f) ? chroma_of(index) : std::array<float, 3>{};
      const float hit_there = (positions[index][3] > 0.f) ? bounce_result.signal[index][3] : 0.f;
      return !(near_to(sh_front.signal[index][0], light[0], 1.f) && near_to(sh_front.signal[index][1], light[1], 1.f) && near_to(sh_front.signal[index][2], light[2], 1.f)
               && near_to(sh_front.signal[index][3], hit_there, 1.f));
    });
    expect(with + "BOUNCE_SH.direction", [&](size_t index) {
      const std::array<float, 4> way = direction_of(index);
      const float light = (positions[index][3] > 0.f) ? chroma_of(index)[0] : 0.f;
      return !(near_to(sh1[index][0], way[0] * light, 1.f) && near_to(sh1[index][1], way[1] * light, 1.f) && near_to(sh1[index][2], way[2] * light, 1.f));
    });
    if (sh_finish) {
      // NVIDIA's NRD_SG_ResolveDiffuse (NRD.hlsli:1049): the light's lobe (sharpness 2, unit energy) x the cosine's (1).
      const auto resolved = [](const std::array<float, 7>& sum, const std::array<float, 4>& normal) {
        const float length = std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2]));
        float y = sum[0];
        float chroma = 1.f;
        if (length > 0.f) {
          const float way = 1.f / std::sqrt(std::max((sum[4] * sum[4]) + (sum[5] * sum[5]) + (sum[6] * sum[6]), 1e-9f));
          const Vec3 both = {(normal[0] / length) + (2.f * sum[4] * way), (normal[1] / length) + (2.f * sum[5] * way), (normal[2] / length) + (2.f * sum[6] * way)};
          const float d = std::sqrt(Dot(both, both));
          y = std::max(sum[0] * 3.f / (1.f - std::exp(-6.f)) * std::exp(d - 3.f) * (1.f - std::exp(-2.f * d)) / d, sum[0] / 3.14159265f);
          chroma = (y + 1e-6f) / (sum[0] + 1e-6f);
        }
        const float co = sum[1] * chroma;
        const float cg = sum[2] * chroma;
        return std::array<float, 3>{std::max(y - cg + co, 0.f), std::max(y + cg, 0.f), std::max(y - cg - co, 0.f)};
      };
      // NVIDIA's NRD_SG_ReJitter for the diffuse light (NRD.hlsli:1122): Burley's lobe at the pixel's normal over the one at its four
      // neighbours' mean normal, at most twice either way; 1 where a neighbour lies 1 % of the depth off, more at a grazing view,
      // or turned 90 degrees from the pixel's.
      const auto surface = [&](int x, int y) {  // normal, view depth: 0 the sky, past the edge, no normal
        std::pair<Vec3, float> out = {};
        if (x < 0 || y < 0 || x >= static_cast<int>(WIDTH) || y >= static_cast<int>(HEIGHT)) return out;
        const size_t at = (size_t{static_cast<uint32_t>(y)} * WIDTH) + static_cast<uint32_t>(x);
        const std::array<float, 4>& lane = lane_normal[at];
        const Vec3 normal = {lane[0], lane[1], lane[2]};
        if (positions[at][3] > 0.f && Dot(normal, normal) > 0.5f) out = {Normalize(normal), view_z[at]};
        return out;
      };
      const auto rejitter = [&](const std::array<float, 7>& sum, int x, int y, const Vec3& view) {
        const auto [normal, depth] = surface(x, y);
        const Vec3 light = Scale({sum[4], sum[5], sum[6]}, 1.f / std::sqrt(std::max((sum[4] * sum[4]) + (sum[5] * sum[5]) + (sum[6] * sum[6]), 1e-9f)));
        const auto brdf = [&](const Vec3& at) {
          const Vec3 sum_way = Add(light, view);
          const Vec3 half = Scale(sum_way, 1.f / std::sqrt(std::max(Dot(sum_way, sum_way), 1e-9f)));
          const float n_l = std::clamp(Dot(at, light), 0.f, 1.f);
          const float n_v = std::abs(Dot(at, view));
          const float v_h = std::abs(Dot(view, half));
          const float f = (2.f * v_h * v_h) - 0.5f;  // roughness 1
          return ((f * std::pow(1.f - n_v, 5.f)) + 1.f) * ((f * std::pow(1.f - n_l, 5.f)) + 1.f) * n_l / 3.14159265f;
        };
        Vec3 mean = {};
        const float reach = 0.01f * depth / ((std::abs(Dot(normal, view)) * 0.95f) + 0.05f);
        for (const auto& [step_x, step_y] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
          const auto [other, other_depth] = surface(x + step_x, y + step_y);
          if (std::abs(other_depth - depth) > reach || Dot(other, normal) < 0.01f) return 1.f;
          mean = Add(mean, other);
        }
        mean = Scale(mean, 1.f / std::sqrt(std::max(Dot(mean, mean), 1e-9f)));
        return std::clamp((brdf(normal) + 1e-6f) / (brdf(mean) + 1e-6f), 0.5f, 2.f);
      };
      const ComPtr<ID3D12Resource> resolved_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const auto cloth = [](size_t index) { return (index / 3) % 4 == 1; };
      std::vector<std::array<float, 4>> marked = lane_normal;
      for (size_t index = 0; index < marked.size(); ++index) marked[index][3] += cloth(index) ? GUIDE_SHEET : 0.f;
      const ComPtr<ID3D12Resource> marked_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, marked.data(), 16);
      CHECK(execute());
      for (const auto& [scale, through] : {std::pair{1u, false}, std::pair{2u, false}, std::pair{4u, false}, std::pair{2u, true}}) {
        const std::string row = through ? "SH_FINISH.sheets" : "SH_FINISH.scale" + std::to_string(scale);
        if (!only_row.empty() && only_row != row && !(scale == 1u && only_row == "SH_FINISH.layout")) continue;
        resolve = {WIDTH / scale, HEIGHT / scale, WIDTH, HEIGHT, scale};
        // The denoised texels' depth, as the front left it: their centre pixel's.
        const auto centre = [&](int u, int v) { return (((size_t{static_cast<uint32_t>(v)} * scale) + (scale / 2)) * WIDTH) + (static_cast<uint32_t>(u) * scale) + (scale / 2); };
        const auto texel_depth = [&](int u, int v) { return (positions[centre(u, v)][3] > 0.f) ? view_z[centre(u, v)] : 1.0e7f; };
        std::vector<float> texels_z(WIDTH * HEIGHT);
        std::vector<std::array<float, 4>> texels_sh0(WIDTH * HEIGHT);
        std::vector<std::array<float, 4>> texels_sh1(WIDTH * HEIGHT);
        for (uint32_t v = 0; v < HEIGHT / scale; ++v) {
          for (uint32_t u = 0; u < WIDTH / scale; ++u) {
            const size_t texel = (size_t{v} * WIDTH) + u;
            const size_t at = centre(static_cast<int>(u), static_cast<int>(v));
            texels_z[texel] = texel_depth(static_cast<int>(u), static_cast<int>(v));
            // A light of its own a texel: a neighbour's in its place shows.
            const float own = 1.f + (static_cast<float>((u * 7 + v * 13) % 11) * 0.2f);
            for (size_t part = 0; part < 4; ++part) {
              texels_sh0[texel][part] = own * sh_front.signal[at][part];
              texels_sh1[texel][part] = own * sh1[at][part];
            }
          }
        }
        const ComPtr<ID3D12Resource> texels_z_texture = filled(DXGI_FORMAT_R32_FLOAT, texels_z.data(), 4);
        const ComPtr<ID3D12Resource> sh0_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_sh0.data(), 16);
        const ComPtr<ID3D12Resource> texels_sh1_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_sh1.data(), 16);
        CHECK(execute());
        sheets = through ? 1u : 0u;
        const Result done = run({}, {{"sh0", sh0_texture.Get()}, {"sh1", texels_sh1_texture.Get()}, {"positions", positions_texture.Get()}, {"guide_normals", marked_texture.Get()},
                                     {"texel_view_z", texels_z_texture.Get()}, {"written", resolved_texture.Get()}},
                                Signal::OCCLUSION, true, 0u, L"rt_nrd_finish_sh.hlsl");
        sheets = 0u;
        std::vector<std::array<float, 4>> light(WIDTH * HEIGHT);
        CHECK(done.ran && copy(resolved_texture.Get(), light.data(), 16, false));
        // NVIDIA's upsampling [NRD-Sample e63496f Composition.cs.hlsl:34-66]: linear between the four texels round the pixel, the
        // nearest in depth alone where one of them lies 1 % of the depth off; then both steps of its resolve.
        std::atomic_uint32_t all_wrong = 0, all_some = 0, all_alone = 0, all_moved = 0;
        tw_test::InParallel(HEIGHT, [&](size_t line) {
          const uint32_t y = static_cast<uint32_t>(line);
          uint32_t wrong = 0;
          uint32_t some = 0;
          uint32_t alone = 0;
          uint32_t moved = 0;
          for (uint32_t x = 0; x < WIDTH; ++x) {
            const size_t index = (size_t{y} * WIDTH) + x;
            const std::array<float, 4>& here = positions[index];
            std::array<float, 3> expected = {};
            if (here[3] > 0.f) {
              const float at_x = ((static_cast<float>(x) + 0.5f) / static_cast<float>(scale)) - 0.5f;
              const float at_y = ((static_cast<float>(y) + 0.5f) / static_cast<float>(scale)) - 0.5f;
              const float part_x = at_x - std::floor(at_x);
              const float part_y = at_y - std::floor(at_y);
              std::array<float, 7> sum = {};
              std::array<float, 7> nearest = {};
              float nearest_off = 1e30f;
              bool nearest_sky = false;
              bool apart = false;
              for (int corner = 0; corner < 4; ++corner) {
                const int u = std::clamp(static_cast<int>(std::floor(at_x)) + (corner % 2), 0, static_cast<int>(WIDTH / scale) - 1);
                const int v = std::clamp(static_cast<int>(std::floor(at_y)) + (corner / 2), 0, static_cast<int>(HEIGHT / scale) - 1);
                const float share = ((corner % 2 != 0) ? part_x : 1.f - part_x) * ((corner / 2 != 0) ? part_y : 1.f - part_y);
                const float off = std::abs(view_z[index] - texel_depth(u, v)) / view_z[index];
                const size_t texel = (size_t{static_cast<uint32_t>(v)} * WIDTH) + static_cast<uint32_t>(u);
                apart = apart || off >= 0.01f;
                for (size_t part = 0; part < 7; ++part) {
                  const float value = (part < 4) ? texels_sh0[texel][part] : texels_sh1[texel][part - 4];
                  sum[part] += share * value;
                  if (off < nearest_off) nearest[part] = value;
                }
                if (off < nearest_off) nearest_sky = texel_depth(u, v) >= 1.0e7f;
                nearest_off = std::min(nearest_off, off);
              }
              if (!apart || !nearest_sky) {
                const std::array<float, 7>& taken = (apart ? nearest : sum);
                const std::array<float, 4> lane = (through && cloth(index)) ? std::array<float, 4>{} : lane_normal[index];
                expected = resolved(taken, lane);
                if (lane[0] != 0.f || lane[1] != 0.f || lane[2] != 0.f) {
                  const float step = rejitter(taken, static_cast<int>(x), static_cast<int>(y), Normalize(Add(camera, {-here[0], -here[1], -here[2]})));
                  for (float& part : expected) part *= step;
                  moved += (step != 1.f) ? 1u : 0u;
                }
                ++some;
                alone += apart ? 1u : 0u;
              }
            }
            const float bright = std::max({expected[0], expected[1], expected[2], 0.1f});
            bool ok = light[index][3] == ((here[3] > 0.f) ? -here[3] : -0.0009765625f);  // below 0 everywhere: this form's mark
            for (size_t part = 0; part < 3; ++part) ok = ok && std::abs(light[index][part] - expected[part]) <= 5e-3f * bright;
            wrong += ok ? 0u : 1u;
          }
          all_wrong += wrong;
          all_some += some;
          all_alone += alone;
          all_moved += moved;
        }, 8);
        const uint32_t wrong = all_wrong;
        // The 1 % of depth falls either way with the card's rounding: 1 texel in 10000 may.
        const uint32_t allowed = (WIDTH * HEIGHT) / 10000u;
        std::printf("%s %s: wrong at %u of %u texels (%u lit, %u of them by the nearest texel alone, %u moved by the re-jittering)\n",
                    (wrong <= allowed) ? "ok  " : "FAIL", row.c_str(), wrong, WIDTH * HEIGHT, all_some.load(), all_alone.load(), all_moved.load());
        failures += (wrong <= allowed) ? 0 : 1;
        if (only_row == row) throw RowDone();
      }
    }
    }
    if (!wants(with + "REFLECT")) continue;
    // The reflections' light comes in the signal itself.
    const ComPtr<ID3D12Resource> reflected_signal = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, lane_light.data(), 16);
    CHECK(execute());
    inputs["signal"] = reflected_signal.Get();
    Result reflect = run({L"NRD_FRONT_REFLECT"}, inputs, Signal::OCCLUSION, true, path_flags, L"rt_nrd_front.hlsl", reblur_a);
    CHECK(reflect.ran && copy(reflected_signal.Get(), reflect.signal.data(), 16, false));
    expect_depth(with + "REFLECT.view_z", reflect.view_z);
    expect_normal(with + "REFLECT.normal", reflect.normal_roughness, true, false);  // a reflections request always has them
    expect_radiance(with + "REFLECT", reflect, guides ? 0.12f : 3.f, [&](size_t index) { return lobe_roughness(lane_rough[index]); });
    expect(with + "REFLECT.roughness", [&](size_t index) {
      return positions[index][3] > 0.f && !(std::abs(decoded(reflect.normal_roughness[index])[3] - lobe_roughness(lane_rough[index])) <= 2e-3f);
    });
    // Far Water From Waves: a river's guide is its waves' own roughness, handed on as it is; beside it, where the words are 0, the lobe's.
    std::vector<std::array<uint32_t, 2>> lane_river(WIDTH * HEIGHT);
    for (size_t index = 0; index < lane_river.size(); index += 2) lane_river[index] = {0x80008000u, 0x00100400u};
    const ComPtr<ID3D12Resource> river_texture = filled(DXGI_FORMAT_R32G32_UINT, lane_river.data(), 8);
    const ComPtr<ID3D12Resource> river_signal = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, lane_light.data(), 16);
    CHECK(execute());
    inputs["signal"] = river_signal.Get();
    inputs["water_lobe"] = river_texture.Get();
    Result river = run({L"NRD_FRONT_REFLECT"}, inputs, Signal::OCCLUSION, true, path_flags, L"rt_nrd_front.hlsl", reblur_a);
    inputs.erase("water_lobe");
    CHECK(river.ran && copy(river_signal.Get(), river.signal.data(), 16, false));
    const auto river_roughness = [&](size_t index) { return (lane_river[index][0] != 0u) ? lane_rough[index] : lobe_roughness(lane_rough[index]); };
    expect_radiance(with + "REFLECT.river", river, guides ? 0.12f : 3.f, river_roughness);
    expect(with + "REFLECT.river.roughness", [&](size_t index) {
      // NRD keeps the normal's sign on the roughness, so hers is never below this [NV: NRD.hlsli _NRD_EncodeNormalRoughness101010].
      constexpr float LEAST = 1.5f / 512.f;
      return positions[index][3] > 0.f && !(std::abs(decoded(river.normal_roughness[index])[3] - std::max(river_roughness(index), LEAST)) <= 2e-3f);
    });
    staging.clear();
  }

  // 12. One normal for the paths' light and for what cleans it (R-2749).
  if (!pair_alone && wants("SOLID_SH")) {
    // By blocks of 64 x 64 pixels: a solid seen from behind (its guide the front's normal, as the game leaves it), a solid from its front, a leaf from
    // behind, a pixel without a drawn triangle; the normal 0, 20 or 40 degrees off the level triangle's.
    enum Kind : size_t { BEHIND, FRONT, LEAF, UNKNOWN, KINDS };
    const auto kind_of = [](size_t index) { return static_cast<Kind>((((index % WIDTH) / 64) + ((index / WIDTH) / 64)) % KINDS); };
    std::vector<std::array<float, 4>> game(WIDTH * HEIGHT);
    std::vector<uint32_t> faces(WIDTH * HEIGHT);
    std::vector<Vec3> lit(WIDTH * HEIGHT);  // the normal the paths' light stands about (rt_path.hlsli TexelSurface); 0: not judged
    std::vector<std::array<float, 4>> way(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> even(WIDTH * HEIGHT);
    tw_test::InParallel(HEIGHT, [&](size_t y) {
      for (size_t index = y * WIDTH; index < (y + 1) * WIDTH; ++index) {
        const std::array<float, 4>& place = positions[index];
        if (place[3] <= 0.f || view_z[index] > far_z) continue;
        const size_t x = index % WIDTH;
        const Kind kind = kind_of(index);
        const double lean = static_cast<double>((x / 256) % 3) * 20. * 3.14159265358979 / 180.;
        const double turn = static_cast<double>(((x / 64) * 7) + ((y / 64) * 13));
        const double side = (kind == BEHIND || kind == LEAF) ? -1. : 1.;
        const std::array<double, 3> normal = {side * std::sin(lean) * std::cos(turn), side * std::cos(lean), side * std::sin(lean) * std::sin(turn)};
        std::array<double, 3> view = {double{camera.x} - place[0], double{camera.y} - place[1], double{camera.z} - place[2]};
        const double away = std::hypot(view[0], view[1], view[2]);
        for (double& axis : view) axis /= away;
        const std::array<double, 3> about = (kind == BEHIND || kind == FRONT) ? tw_test::SolidNormal(normal, view) : normal;
        const Vec3 light = {static_cast<float>(about[0]), static_cast<float>(about[1]), static_cast<float>(about[2])};
        game[index] = {static_cast<float>(normal[0]), static_cast<float>(normal[1]), static_cast<float>(normal[2]), (kind == LEAF) ? 2.f : 0.f};
        faces[index] = (kind == UNKNOWN) ? 0u : tw_test::DrawnNormal({0., 1., 0.}, kind == LEAF);
        // An even sky over the light's normal: 1, from two thirds of that normal in the mean.
        even[index] = {1.f, 1.f, 1.f, place[3]};
        way[index] = {light.x * 2.f / 3.f, light.y * 2.f / 3.f, light.z * 2.f / 3.f, 0.f};
        // Not judged: the eye under the triangle or almost in it, and a normal across the view, which is turned or not by a rounding.
        const double toward = (normal[0] * view[0]) + (normal[1] * view[1]) + (normal[2] * view[2]);
        if (view[1] > 0.05 && std::abs(toward) > 1e-3) lit[index] = light;
      }
    }, 8);
    const auto judged = [&](size_t index) { return Dot(lit[index], lit[index]) > 0.5f; };
    const ComPtr<ID3D12Resource> guide_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, game.data(), 16);
    const ComPtr<ID3D12Resource> faces_texture = filled(DXGI_FORMAT_R32_UINT, faces.data(), 4);
    const ComPtr<ID3D12Resource> way_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, way.data(), 16);
    const ComPtr<ID3D12Resource> even_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, even.data(), 16);
    const ComPtr<ID3D12Resource> albedo_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    CHECK(execute());
    // The paths' request in the host's order (rt_d3d12.hpp): the pass that writes the light's normals into the guide, NRD's front, her finish at Half.
    CHECK(run({L"REFLECT_WHOLE_FORM", L"SOLID_NORMALS"},
              {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"geo_normals", faces_texture.Get()}, {"guide_normals", guide_texture.Get()},
               {"guide_normals_written", guide_texture.Get()}, {"guide_roughness", lane_rough_texture.Get()}, {"specular_albedo_written", albedo_texture.Get()}},
              Signal::OCCLUSION, true, PATH_GUIDES, L"rt_reflect_normal.cs_6_5.hlsl")
              .ran);
    std::vector<std::array<float, 4>> after(WIDTH * HEIGHT);
    CHECK(copy(guide_texture.Get(), after.data(), 16, false));
    expect("SOLID_SH.normal", [&](size_t index) {
      const Kind kind = kind_of(index);
      if (kind == LEAF || kind == UNKNOWN) return after[index] != game[index];  // every bit as it came
      return judged(index) && (after[index][3] != game[index][3] || !(Dot({after[index][0], after[index][1], after[index][2]}, lit[index]) >= 0.9999f));
    });
    const Result front = run({L"NRD_FRONT_BOUNCE", L"NRD_SH"},
                             {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"guide_normals", guide_texture.Get()}, {"geo_normals", faces_texture.Get()},
                              {"hit_distance", hit_texture.Get()}, {"bounce", even_texture.Get()}, {"signal_direction", way_texture.Get()}},
                             Signal::COLOUR, true, PATH_GUIDES);
    std::vector<std::array<float, 4>> packed_way(WIDTH * HEIGHT);
    CHECK(front.ran && copy(way_texture.Get(), packed_way.data(), 16, false));
    expect("SOLID_SH.guide", [&](size_t index) {
      const std::array<float, 4> found = decoded(front.normal_roughness[index]);
      return judged(index) && !(Dot({found[0], found[1], found[2]}, lit[index]) >= 0.9999f);
    });
    resolve = {WIDTH / 2, HEIGHT / 2, WIDTH, HEIGHT, 2u};
    std::vector<float> texels_z(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> texels_sh0(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> texels_sh1(WIDTH * HEIGHT);
    for (size_t v = 0; v < HEIGHT / 2; ++v) {
      for (size_t u = 0; u < WIDTH / 2; ++u) {
        const size_t centre = (((v * 2) + 1) * WIDTH) + (u * 2) + 1;
        const size_t texel = (v * WIDTH) + u;
        texels_z[texel] = (positions[centre][3] > 0.f) ? view_z[centre] : SKY_VIEW_Z;
        texels_sh0[texel] = front.signal[centre];
        texels_sh1[texel] = packed_way[centre];
      }
    }
    const ComPtr<ID3D12Resource> texels_z_texture = filled(DXGI_FORMAT_R32_FLOAT, texels_z.data(), 4);
    const ComPtr<ID3D12Resource> sh0_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_sh0.data(), 16);
    const ComPtr<ID3D12Resource> sh1_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_sh1.data(), 16);
    const ComPtr<ID3D12Resource> shown_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    CHECK(execute());
    CHECK(run({}, {{"sh0", sh0_texture.Get()}, {"sh1", sh1_texture.Get()}, {"positions", positions_texture.Get()}, {"guide_normals", guide_texture.Get()},
                   {"texel_view_z", texels_z_texture.Get()}, {"written", shown_texture.Get()}},
              Signal::OCCLUSION, true, 0u, L"rt_nrd_finish_sh.hlsl")
              .ran);
    std::vector<std::array<float, 4>> shown(WIDTH * HEIGHT);
    CHECK(copy(shown_texture.Get(), shown.data(), 16, false));
    // Not a pixel whose texels or neighbours are another block's, the sky's or not judged.
    expect("SOLID_SH.light", [&](size_t index) {
      const size_t x = index % WIDTH;
      const size_t y = index / WIDTH;
      if (!judged(index) || x % 64 < 3 || x % 64 > 60 || y % 64 < 3 || y % 64 > 60 || y + 3 >= HEIGHT) return false;
      for (const size_t corner : {index - (3 * WIDTH) - 3, index - (3 * WIDTH) + 3, index + (3 * WIDTH) - 3, index + (3 * WIDTH) + 3}) {
        if (!judged(corner)) return false;
      }
      return !(std::abs(shown[index][0] - 1.f) <= 0.03f && std::abs(shown[index][1] - 1.f) <= 0.03f && std::abs(shown[index][2] - 1.f) <= 0.03f);
    });
    staging.clear();
  }

  // 7. The pair.
  if (wants("PAIR") || wants("PAIR_FINISH")) {
    using DirectX::PackedVector::XMConvertFloatToHalf;
    using Half4 = std::array<uint16_t, 4>;
    using namespace twattila::dlaa_helper;
    constexpr uint32_t TORCHES = PAIR_TORCHES, PATHS = PAIR_PATHS, PATHS_SHINE = PAIR_PATHS_SHINE, GUIDES = PAIR_GUIDES, ADD = PAIR_ADD, PACK = PAIR_PACK,
                       R11G11B10 = PAIR_R11G11B10, COMPRESSED = PAIR_COMPRESSED, SQUARED_LOBE = PAIR_SQUARED_LOBE, MIRRORS = PAIR_MIRRORS;
    constexpr uint32_t STAMP = 70001u;  // of this frame's mirrors: past 16 bits, of which the front gets the low ones
    constexpr float FAR_AWAY = 65504.f;
    std::vector<Half4> torch_raw(WIDTH * HEIGHT), shine_raw(WIDTH * HEIGHT), paths_raw(WIDTH * HEIGHT), reflection_raw(WIDTH * HEIGHT);
    std::vector<std::array<uint8_t, 4>> f0(WIDTH * HEIGHT);
    std::vector<float> metres(WIDTH * HEIGHT);
    std::vector<std::array<uint32_t, 4>> surfaces(WIDTH * HEIGHT);
    for (uint32_t index = 0; index < WIDTH * HEIGHT; ++index) {
      const auto half4 = [](float r, float g, float b, float a) { return Half4{XMConvertFloatToHalf(r), XMConvertFloatToHalf(g), XMConvertFloatToHalf(b), XMConvertFloatToHalf(a)}; };
      const float torch_metres = (index % 13 == 0) ? 0.f : 0.3f + (static_cast<float>(index % 17) * 0.5f);  // 0: no torch here
      const float lit = (torch_metres > 0.f) ? 1.f : 0.f;
      torch_raw[index] = half4(static_cast<float>(index % 7) * 0.5f * lit, static_cast<float>(index % 5) * 0.75f * lit, static_cast<float>(index % 11) * 0.25f * lit, torch_metres);
      shine_raw[index] = half4(static_cast<float>(index % 5) * 1.5f * lit, static_cast<float>(index % 3) * 0.5f * lit, static_cast<float>(index % 7) * 0.125f * lit, torch_metres);
      // The w: the bounce's own, 0 where no path was traced.
      paths_raw[index] = half4(static_cast<float>(index % 6) * 0.4f, static_cast<float>(index % 4) * 0.6f, static_cast<float>(index % 9) * 0.3f, (index % 23 == 0) ? 0.f : 7.f);
      if (index % 101 == 0) paths_raw[index][index % 3] = 0x7E00;  // NaN
      if (index % 103 == 0) paths_raw[index][index % 3] = 0x7C00;  // infinite
      if (index % 113 == 0) paths_raw[index][index % 3] = 0xC000;  // -2
      // The paths' shine with its colour, as rt_pt_final.hlsl leaves it, and the guide's F0, a channel black here and there.
      reflection_raw[index] = half4(static_cast<float>(index % 8) * 0.0625f, static_cast<float>(index % 5) * 0.125f, static_cast<float>(index % 10) * 0.03125f, 2.f);
      if (index % 127 == 0) reflection_raw[index][index % 3] = 0x7E00;
      if (index % 131 == 0) reflection_raw[index][index % 3] = 0x7C00;
      if (index % 137 == 0) reflection_raw[index][index % 3] = 0xC000;
      f0[index] = {static_cast<uint8_t>(index % 251), static_cast<uint8_t>((index * 7) % 256), static_cast<uint8_t>((index % 6 == 0) ? 0 : (index * 3) % 256), 0};
      metres[index] = (index % 19 == 0) ? 0.f : ((index % 19 == 1) ? FAR_AWAY : 0.1f + (static_cast<float>(index % 97) * 0.25f));
      if (index % 107 == 0) metres[index] = std::numeric_limits<float>::quiet_NaN();
      if (index % 109 == 0) metres[index] = std::numeric_limits<float>::infinity();
      const uint32_t mixed = index * 2654435761u;
      surfaces[index] = {mixed, mixed ^ (index * 40503u), (index % 10 == 0) ? 0u : (mixed >> 7), std::array<uint32_t, 4>{1, 3, 0, 1}[(index / 3) % 4]};
      if (index % 9 == 0) surfaces[index][1] &= 0x01FFFFFFu;  // a reflectance under 0.01
      if (index % 14 == 0) surfaces[index][1] &= 0xFF000000u;  // a black colour
    }
    // The mirrors' planes: this frame's stamp at half the pixels, else the last one's, water's (below 0) or none; in every other square of 16 at nearly all, and what
    // they show there turned little from pixel to pixel. The seen
    // surface turned toward the camera, its light from its front, now and then from behind (neither lobe sends any) or without a way.
    std::vector<std::array<float, 4>> own_motion(WIDTH * HEIGHT), seen_motion(WIDTH * HEIGHT), seen_normal(WIDTH * HEIGHT);
    std::vector<std::array<uint8_t, 4>> own_colour(WIDTH * HEIGHT);
    std::vector<uint32_t> seen_matte(WIDTH * HEIGHT), seen_f0(WIDTH * HEIGHT), seen_light(WIDTH * HEIGHT);
    std::vector<float> seen_way(WIDTH * HEIGHT);
    tw_test::InParallel(HEIGHT, [&](size_t y) {
      for (size_t index = y * WIDTH; index < (y + 1) * WIDTH; ++index) {
        uint32_t mixed = static_cast<uint32_t>(index) * 2654435761u;
        const auto next = [&]() {
          mixed = (mixed ^ (mixed >> 15)) * 2246822519u;
          mixed ^= mixed >> 13;
          return static_cast<float>(mixed >> 8) / 16777216.f;
        };
        const auto around = [&](const Vec3& way, float spread) {
          const float height = (next() * 2.f) - 1.f;
          const float turn = next() * 6.2831853f;
          const float across = std::sqrt(1.f - (height * height));
          return Normalize(Add(way, Scale({across * std::cos(turn), across * std::sin(turn), height}, spread * next())));
        };
        own_motion[index] = {(next() - 0.5f) * 40.f, (next() - 0.5f) * 40.f, next() - 0.5f, 5.f};
        const std::array<float, 8> stamps = {static_cast<float>(STAMP), 0.f, static_cast<float>(STAMP), static_cast<float>(STAMP) - 1.f,
                                             static_cast<float>(STAMP), -static_cast<float>(STAMP), static_cast<float>(STAMP), 0.f};
        seen_motion[index] = {(next() - 0.5f) * 40.f, (next() - 0.5f) * 40.f, next() - 0.5f, stamps[static_cast<size_t>(next() * 8.f)]};
        const bool calm = (((index % WIDTH) / 16) + (y / 16)) % 2 == 0;
        if (calm && next() < 0.95f) seen_motion[index][3] = static_cast<float>(STAMP);
        const Vec3 to_camera = (positions[index][3] > 0.f) ? Normalize(Add(camera, {-positions[index][0], -positions[index][1], -positions[index][2]})) : Vec3{0.f, 1.f, 0.f};
        const Vec3 normal = around(to_camera, calm ? 0.1f : 0.7f);
        seen_normal[index] = {normal.x, normal.y, normal.z, ROUGHNESS[static_cast<size_t>(next() * static_cast<float>(ROUGHNESS.size()))]};
        const Vec3 light = (index % 7 == 0) ? Scale(normal, -1.f) : around(normal, 0.95f);
        Vec3 folded = Scale(light, 1.f / (std::abs(light.x) + std::abs(light.y) + std::abs(light.z)));
        if (folded.z < 0.f) folded = {std::copysign(1.f - std::abs(folded.y), folded.x), std::copysign(1.f - std::abs(folded.x), folded.y), folded.z};
        seen_light[index] = (index % 11 == 0) ? 0u : ((static_cast<uint32_t>(std::lround(folded.x * 32767.f)) & 0xFFFFu) | (static_cast<uint32_t>(std::lround(folded.y * 32767.f)) << 16));
        const auto colour = [&]() { return static_cast<uint32_t>(next() * 2047.f) | (static_cast<uint32_t>(next() * 2047.f) << 11) | (static_cast<uint32_t>(next() * 1023.f) << 22); };
        seen_matte[index] = (index % 10 == 0) ? 0u : colour();
        seen_f0[index] = (index % 8 == 0) ? 0u : colour();  // 0: the mirror's own
        const bool metal = next() < 0.4f;
        own_colour[index] = metal ? std::array<uint8_t, 4>{} : std::array<uint8_t, 4>{static_cast<uint8_t>(next() * 255.f), static_cast<uint8_t>(next() * 255.f), static_cast<uint8_t>(next() * 255.f), 0};
        seen_way[index] = 0.25f + (next() * 60.f);
      }
    });
    bool mirrors = false;  // this case's
    const auto mirrored = [&](size_t index) { return mirrors && positions[index][3] > 0.f && seen_motion[index][3] == static_cast<float>(STAMP); };
    const auto torch = [&](size_t index, size_t channel) { return half_of(torch_raw[index][channel]); };
    const auto shine = [&](size_t index, size_t channel) { return half_of(shine_raw[index][channel]); };
    const auto path_light = [&](size_t index) {
      std::array<float, 3> light = {half_of(paths_raw[index][0]), half_of(paths_raw[index][1]), half_of(paths_raw[index][2])};
      for (float& channel : light) channel = (std::isfinite(channel) ? std::max(channel, 0.f) : 0.f);  // [NV: PT/FinalShading.hlsl:40-47]
      return light;
    };
    const auto path_metres = [&](size_t index) { return std::isfinite(metres[index]) ? metres[index] : 0.f; };
    // The colour of the shine: the torches' own where they lit a pixel of the game's two light models, else the guide's F0, never under 0.01.
    const auto shine_colour = [&](size_t index, uint32_t flags, uint32_t channel) {
      const auto texel = [&](size_t word, uint32_t byte) { return static_cast<float>((surfaces[index][word] >> (byte * 8)) & 255u) / 255.f; };
      const uint32_t model = surfaces[index][3];
      if ((flags & TORCHES) != 0 && model != 0) return std::max(0.01f, (model == 3) ? texel(1, 3) : (texel(1, 3) * texel(2, channel)));
      return std::max(0.01f, std::pow(static_cast<float>(f0[index][channel]) / 255.f, 2.2f));
    };
    const auto unpacked = [](uint32_t word) {
      return std::array<double, 3>{static_cast<double>(word & 2047u) / 2047.0, static_cast<double>((word >> 11) & 2047u) / 2047.0, static_cast<double>(word >> 22) / 1023.0};
    };
    // A mirrored pixel's light, over the seen surface's two colours [NV: RTXDI FullSample fdbd9b3 PT/FinalShading.hlsl:118-175]; the torches' and the
    // paths' matte light apart.
    struct Seen {
      std::array<double, 3> matte_colour, f0, torch, paths, shine, shine_paths;
      bool tie;  // a colour so near the middle between two of its steps that a float may take the other
    };
    const auto seen_at = [&](size_t index, uint32_t flags, float strength) {
      Seen seen = {};
      std::array<double, 3> own_matte = {}, own_f0 = {};
      for (size_t channel = 0; channel < 3; ++channel) {
        own_matte[channel] = own_colour[index][channel] / 255.0;
        own_f0[channel] = std::pow(f0[index][channel] / 255.0, 2.2);
      }
      const bool metal = own_matte == std::array<double, 3>{};
      const double metalness = metal ? 1.0 : std::clamp(1.0417 * ((own_f0[0] * 0.299) + (own_f0[1] * 0.587) + (own_f0[2] * 0.114) - 0.04), 0.0, 1.0);
      constexpr std::array<double, 3> STEPS = {2047.0, 2047.0, 1023.0};
      for (size_t channel = 0; channel < 3; ++channel) {
        const double matte = std::lerp(own_matte[channel], unpacked(seen_matte[index])[channel], metalness);
        const double shining = std::max((seen_f0[index] != 0u) ? unpacked(seen_f0[index])[channel] : own_f0[channel], 0.01);
        seen.matte_colour[channel] = std::floor((matte * STEPS[channel]) + 0.5) / STEPS[channel];
        seen.f0[channel] = std::floor((shining * STEPS[channel]) + 0.5) / STEPS[channel];
        for (const double colour : {matte, shining}) seen.tie = seen.tie || std::abs((colour * STEPS[channel]) - std::floor(colour * STEPS[channel]) - 0.5) < 1e-3;
      }
      std::array<double, 3> share = {};
      if (seen_light[index] != 0u) {
        const double x = static_cast<int16_t>(seen_light[index] & 0xFFFFu) / 32767.0;
        const double y = static_cast<int16_t>(seen_light[index] >> 16) / 32767.0;
        std::array<double, 3> light = {x, y, 1.0 - std::abs(x) - std::abs(y)};
        if (light[2] < 0.0) light = {(1.0 - std::abs(y)) * ((x >= 0.0) ? 1.0 : -1.0), (1.0 - std::abs(x)) * ((y >= 0.0) ? 1.0 : -1.0), light[2]};
        std::array<double, 3> view = {double{camera.x} - positions[index][0], double{camera.y} - positions[index][1], double{camera.z} - positions[index][2]};
        std::array<double, 3> normal = {seen_normal[index][0], seen_normal[index][1], seen_normal[index][2]};
        const auto dot = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
        const auto unit = [&](std::array<double, 3>* way) {
          const double length = std::sqrt(dot(*way, *way));
          for (double& part : *way) part /= length;
        };
        unit(&light);
        unit(&view);
        unit(&normal);
        std::array<double, 3> facet = {view[0] + light[0], view[1] + light[1], view[2] + light[2]};
        unit(&facet);
        const double v = dot(view, normal), l = dot(light, normal), n = dot(facet, normal);
        const double alpha = std::pow(std::max<double>(seen_normal[index][3], 0.03), 2.0);
        const auto masking = [&](double cosine) { return 0.5 * (std::sqrt(1.0 + (alpha * alpha * (1.0 - (cosine * cosine)) / (cosine * cosine))) - 1.0); };
        const double spread = (n * n * ((alpha * alpha) - 1.0)) + 1.0;
        const double facets = alpha * alpha / (spread * spread * 3.14159265358979);
        const double edge = std::min(50.0 * seen.f0[1], 1.0);
        for (size_t channel = 0; channel < 3 && l > 0.0; ++channel) {
          const double f = seen.f0[channel];
          const double matte = seen.matte_colour[channel] * l / 3.14159265358979;
          const double shining = (1.0 + (f * std::lerp(0.2 * alpha, (0.32 * alpha) + (1.94 * alpha * alpha), v))) * (f + ((edge - f) * std::pow(1.0 - dot(view, facet), 5.0))) * facets
                                 / (1.0 + masking(v) + masking(l)) * 0.25 / v;
          share[channel] = matte / (matte + shining);
        }
      }
      const std::array<float, 3> paths = path_light(index);
      for (uint32_t channel = 0; channel < 3; ++channel) {
        const double met = std::isfinite(half_of(reflection_raw[index][channel])) ? std::max(half_of(reflection_raw[index][channel]), 0.f) : 0.0;
        const double per_matte = (seen.matte_colour[channel] > 0.0) ? 1.0 / seen.matte_colour[channel] : 0.0;
        const bool torches = (flags & (TORCHES | ADD)) == (TORCHES | ADD);
        seen.torch[channel] = torches ? torch(index, channel) * own_matte[channel] * per_matte : 0.0;
        seen.paths[channel] = (((flags & PATHS) != 0) ? paths[channel] * strength * own_matte[channel] * per_matte : 0.0) + (met * share[channel] * per_matte);
        seen.shine[channel] = ((torches ? shine(index, channel) * shine_colour(index, flags, channel) : 0.0) + (met * (1.0 - share[channel]))) / seen.f0[channel];
        seen.shine_paths[channel] = met;
      }
      return seen;
    };
    // The shine a front of these flags hands on, without its colour.
    const auto shine_of = [&](size_t index, uint32_t flags) {
      std::array<float, 3> light = {};
      for (uint32_t channel = 0; channel < 3; ++channel) {
        if ((flags & (TORCHES | ADD)) == (TORCHES | ADD)) light[channel] += shine(index, channel);
        const float paths = half_of(reflection_raw[index][channel]);
        if ((flags & PATHS_SHINE) != 0 && std::isfinite(paths)) light[channel] += std::max(paths, 0.f) / shine_colour(index, flags, channel);
      }
      return light;
    };
    const auto half_step = [](float value) { return std::exp2(std::floor(std::log2(std::max(std::abs(value), std::exp2(-14.f)))) - 10.f); };
    const auto luminance = [](const std::array<float, 3>& light) { return (light[0] * 0.2126f) + (light[1] * 0.7152f) + (light[2] * 0.0722f); };
    const ComPtr<ID3D12Resource> metres_texture = filled(DXGI_FORMAT_R32_FLOAT, metres.data(), 4);
    // The same distances as the paths' NRD builds write them, by REBLUR's A 3 (every COMPRESSED case's).
    std::vector<float> compressed(WIDTH * HEIGHT);
    for (size_t index = 0; index < compressed.size(); ++index) {
      compressed[index] = std::isfinite(metres[index]) ? 2.f * (metres[index] / (metres[index] + 3.f + (0.1f * std::max(view_z[index], 0.f)))) : metres[index];
    }
    const ComPtr<ID3D12Resource> compressed_texture = filled(DXGI_FORMAT_R32_FLOAT, compressed.data(), 4);
    const ComPtr<ID3D12Resource> surface_texture = filled(DXGI_FORMAT_R32G32B32A32_UINT, surfaces.data(), 16);
    const ComPtr<ID3D12Resource> f0_texture = filled(DXGI_FORMAT_R8G8B8A8_UNORM, f0.data(), 4);
    const ComPtr<ID3D12Resource> raw_reflection_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, reflection_raw.data(), 8);
    CHECK(execute());

    // One front, its two outputs read; `apart`: the target apart.
    struct Front {
      Result result;
      std::vector<Half4> diffuse, specular;
      ComPtr<ID3D12Resource> diffuse_texture, specular_texture;
      // With MIRRORS: the motion for NRD, the two colours.
      std::vector<std::array<float, 4>> motion;
      std::vector<uint32_t> matte_colour, shine_colour;
      std::array<ComPtr<ID3D12Resource>, 3> mirrors;
      ComPtr<ID3D12Resource> threshold_texture;
      std::vector<uint8_t> threshold;  // what NRD's depth test hears, of 255
    };
    const auto front = [&](uint32_t flags, float strength, float a, bool apart, Front* out) {
      mirrors = (flags & MIRRORS) != 0;
      pair_flags = flags | (mirrors ? (STAMP << PAIR_STAMP_SHIFT) : 0u);
      pair_strength = strength;
      std::map<std::string, ID3D12Resource*> behind;
      std::vector<ComPtr<ID3D12Resource>> kept_alive;
      if (mirrors) {
        const auto give = [&](const char* name, DXGI_FORMAT format, void* texels, uint32_t texel_size) {
          kept_alive.push_back(filled(format, texels, texel_size));
          behind[name] = kept_alive.back().Get();
          return kept_alive.back();
        };
        out->mirrors = {give("pt_psr_motion", DXGI_FORMAT_R32G32B32A32_FLOAT, seen_motion.data(), 16), give("pt_psr_albedo", DXGI_FORMAT_R32_UINT, seen_matte.data(), 4),
                        give("pt_psr_specular", DXGI_FORMAT_R32_UINT, seen_f0.data(), 4)};
        out->threshold.assign(WIDTH * HEIGHT, 7u);
        out->threshold_texture = give("pair_threshold_mix", DXGI_FORMAT_R8_UNORM, out->threshold.data(), 1);
        give("pt_psr_normal", DXGI_FORMAT_R32G32B32A32_FLOAT, seen_normal.data(), 16);
        give("pt_psr_light", DXGI_FORMAT_R32_UINT, seen_light.data(), 4);
        give("mirrored_way", DXGI_FORMAT_R32_FLOAT, seen_way.data(), 4);
        give("guide_albedo", DXGI_FORMAT_R8G8B8A8_UNORM, own_colour.data(), 4);
        give("render_motion", DXGI_FORMAT_R32G32B32A32_FLOAT, own_motion.data(), 16);
      }
      const ComPtr<ID3D12Resource> torch_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, torch_raw.data(), 8);
      const ComPtr<ID3D12Resource> shine_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, shine_raw.data(), 8);
      const ComPtr<ID3D12Resource> paths_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, paths_raw.data(), 8);
      if (!execute()) return false;
      out->diffuse_texture = apart ? texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT) : torch_texture;
      out->specular_texture = apart ? texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT) : shine_texture;
      std::map<std::string, ID3D12Resource*> inputs = {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"guide_normals", lane_normal_texture.Get()},
                                  {"guide_roughness", lane_rough_texture.Get()}, {"bounce", paths_texture.Get()}, {"light_surface", surface_texture.Get()},
                                  {"specular_f0_guide", f0_texture.Get()}, {"reflection", raw_reflection_texture.Get()},
                                  {"hit_distance", ((flags & COMPRESSED) != 0) ? compressed_texture.Get() : metres_texture.Get()}, {"pair_diffuse", torch_texture.Get()}, {"pair_specular", shine_texture.Get()},
                                  {"pair_out_diffuse", out->diffuse_texture.Get()}, {"pair_out_specular", out->specular_texture.Get()}};
      inputs.insert(behind.begin(), behind.end());
      out->result = run(apart ? pair_apart : std::vector<std::wstring>{L"NRD_FRONT_PAIR"}, inputs, Signal::COLOUR, true, 0u, L"rt_nrd_front.hlsl", a);
      out->diffuse.resize(WIDTH * HEIGHT);
      out->specular.resize(WIDTH * HEIGHT);
      bool read = out->result.ran && copy(out->diffuse_texture.Get(), out->diffuse.data(), 8, false) && copy(out->specular_texture.Get(), out->specular.data(), 8, false);
      if (read && mirrors) {
        out->motion.resize(WIDTH * HEIGHT);
        out->matte_colour.resize(WIDTH * HEIGHT);
        out->shine_colour.resize(WIDTH * HEIGHT);
        read = copy(out->mirrors[0].Get(), out->motion.data(), 16, false) && copy(out->mirrors[1].Get(), out->matte_colour.data(), 4, false)
               && copy(out->mirrors[2].Get(), out->shine_colour.data(), 4, false)
               && copy(out->threshold_texture.Get(), out->threshold.data(), 1, false);
      }
      if (read && apart) {
        std::vector<Half4> kept(WIDTH * HEIGHT);
        if (!copy(torch_texture.Get(), kept.data(), 8, false)) return false;
        expect("PAIR.apart.raw_diffuse", [&](size_t index) { return kept[index] != torch_raw[index]; });
        if (!copy(shine_texture.Get(), kept.data(), 8, false)) return false;
        expect("PAIR.apart.raw_specular", [&](size_t index) { return kept[index] != shine_raw[index]; });
      }
      staging.clear();
      return read;
    };
    // The light a front of these flags hands on: matte, shine and their metres.
    const auto matte_of = [&](size_t index, uint32_t flags, float strength) {
      std::array<float, 3> light = {};
      const std::array<float, 3> paths = path_light(index);
      for (size_t channel = 0; channel < 3; ++channel) {
        if ((flags & PATHS) != 0) light[channel] += paths[channel] * strength;
        if ((flags & (TORCHES | ADD)) == (TORCHES | ADD)) light[channel] += torch(index, channel);
      }
      return light;
    };
    // As deep as what the denoiser hears of there lies: behind a mirror on along the same line.
    const auto depth_at = [&](size_t index) { return mirrored(index) ? view_z[index] * (1.f + (seen_way[index] / positions[index][3])) : view_z[index]; };
    const auto normalized = [&](size_t index, float distance_metres, float a, float roughness) {
      const float lobe = (1.f - std::exp2(-200.f * roughness * roughness)) * std::sqrt(roughness);
      return (distance_metres > 0.f) ? 2.f * distance_metres / (distance_metres + ((a + (0.1f * depth_at(index))) * (20.f + ((1.f - 20.f) * lobe)))) : 0.f;
    };
    struct Case {
      const char* name;
      uint32_t flags;
      float strength;
      float a;
      bool apart;
    };
    const std::array<Case, 24> cases = {{
        {"both", TORCHES | PATHS | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"both_half", TORCHES | PATHS | GUIDES | ADD | PACK, 0.5f, 60.f, false},
        {"both_four", TORCHES | PATHS | GUIDES | ADD | PACK, 4.f, 3.f, false},
        {"torches", TORCHES | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"paths", PATHS | GUIDES | ADD | PACK, 0.5f, 3.f, false},
        {"neither", GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"no_guides", TORCHES | PATHS | ADD | PACK, 1.f, 3.f, false},
        {"paths_no_guides", PATHS | ADD | PACK, 1.f, 3.f, false},
        {"paths_shine", TORCHES | PATHS | PATHS_SHINE | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"paths_shine_alone", PATHS | PATHS_SHINE | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"no_add", TORCHES | PATHS | GUIDES | PACK, 1.f, 3.f, false},
        {"no_pack", TORCHES | PATHS | GUIDES | ADD, 0.5f, 3.f, false},
        {"no_add_no_pack", TORCHES | PATHS | GUIDES, 0.5f, 3.f, false},
        {"torches_no_pack", TORCHES | GUIDES | ADD, 1.f, 3.f, false},
        {"apart", TORCHES | PATHS | GUIDES | ADD | PACK, 1.f, 3.f, true},
        {"apart_no_pack", TORCHES | PATHS | GUIDES, 0.5f, 3.f, true},
        {"both_compressed", TORCHES | PATHS | GUIDES | ADD | PACK | COMPRESSED, 1.f, 3.f, false},
        {"paths_shine_compressed", PATHS | PATHS_SHINE | GUIDES | ADD | PACK | COMPRESSED, 1.f, 3.f, false},
        {"no_pack_compressed", TORCHES | PATHS | GUIDES | ADD | COMPRESSED, 0.5f, 3.f, false},
        {"squared_lobe", TORCHES | PATHS | GUIDES | ADD | PACK | SQUARED_LOBE, 1.f, 3.f, false},
        {"mirrors", TORCHES | PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK, 0.5f, 3.f, false},
        {"mirrors_alone", PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"mirrors_fine", PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK, 1.f, 3.e4f, false},  // units of a tenth of a millimetre: a strand as wide as a pixel
        {"mirrors_apart", TORCHES | PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK, 1.f, 60.f, true},
    }};
    // The linear roughness of the game's highlight on all but skin, at each gloss byte: its spread as the shader itself works it out
    // (tw_point_light.hlsli lobe_sigma, by the constants of the game's HDR) with that of the light's half degree in it (a flat piece of
    // half width h: h^2 / 3), as Phong's exponent 1 / spread^2, then as skin's.
    std::array<float, 256> game_shine = {};
    for (size_t byte = 0; byte < game_shine.size(); ++byte) {
      constexpr double HALF_DEGREE = 0.00872664619;
      const double gloss = static_cast<double>(byte) / 255.0;
      const double t = 0.004 + (0.995899975 * gloss * gloss);
      const double log_q = std::log2(std::max(1.0 - (t * t), 0.001));
      const double b = (log_q * 0.346573591) + 4.54688501;
      const double sigma = HALF_DEGREE / (std::sqrt(2.0) * std::sqrt(std::sqrt((b * b) - (log_q * 4.95061684)) - b));
      game_shine[byte] = static_cast<float>(std::pow(2.0 / ((4.0 / ((sigma * sigma) + (HALF_DEGREE * HALF_DEGREE / 3.0))) + 2.0), 0.25));
    }
    for (const Case& one : cases) {
      const std::string row = std::string("PAIR.") + one.name;
      if (!wants(row)) continue;
      Front made;
      CHECK(front(one.flags, one.strength, one.a, one.apart, &made));
      const bool pack = (one.flags & PACK) != 0;
      const bool guides = (one.flags & GUIDES) != 0;
      // The linear roughness NRD must hear (sqrt(alpha)).
      const bool torch_lobe = (one.flags & (TORCHES | PATHS_SHINE)) == TORCHES;  // beside the paths' shine the guides'
      const auto told_roughness = [&](size_t index) {
        const bool squared = (one.flags & SQUARED_LOBE) != 0;
        if (mirrored(index)) return std::max(seen_normal[index][3], squared ? 0.04f : 0.08f);
        // Never under the lobes' narrowest (rr_specular.hlsli ReflectAlphaOf).
        if (!torch_lobe) return guides ? std::max(lane_rough[index], squared ? 0.04f : 0.08f) : 1.f;
        const float gloss = static_cast<float>(surfaces[index][0] >> 24) / 255.f;
        // GGX of 1 - the gloss as its texture stores it (rr_specular.hlsli GlossRoughness), at least 0.04 [NV: RTXPT BxDF.hlsli:744].
        if (squared) return std::max(1.f - ((gloss <= 0.0031308f) ? 12.92f * gloss : (1.055f * std::pow(gloss, 1.f / 2.4f)) - 0.055f), 0.04f);
        // Skin's Phong with the exponent 63 gloss + 1.6: Blinn's with four times it, alpha^2 = 2 / (exponent + 2).
        if (surfaces[index][3] == 3) return std::pow(2.f / ((4.f * ((63.f * gloss) + 1.6f)) + 2.f), 0.25f);
        return game_shine[surfaces[index][0] >> 24];
      };
      // The front's closed form of the game's highlight lies this far from it at most (at gloss 1; under 0.9 a thousandth); the others are exact.
      const auto told_apart = [&](size_t index) {
        if (!torch_lobe || (one.flags & SQUARED_LOBE) != 0 || surfaces[index][3] == 3) return 0.f;
        return ((surfaces[index][0] >> 24) < 230u) ? 0.001f : 0.007f;
      };
      const bool added = (one.flags & (TORCHES | ADD)) == (TORCHES | ADD);
      // No base colour (the paths' w 0): metal's id; and with nothing beside the paths beyond NRD's range, light 0.
      const auto uncoloured = [&](size_t index) { return pack && (one.flags & PATHS) != 0 && positions[index][3] > 0.f && index % 23 == 0 && !mirrored(index); };
      const auto there = [&](size_t index) { return positions[index][3] > 0.f && !(uncoloured(index) && (one.flags & (TORCHES | PATHS_SHINE)) == 0); };
      const auto same_light = [&](const Half4& found, const std::array<float, 3>& light, float room = 0.f) {
        const std::array<float, 3> packed = {(light[0] * 0.25f) + (light[1] * 0.5f) + (light[2] * 0.25f), (light[0] - light[2]) * 0.5f,
                                             (light[1] * 0.5f) - ((light[0] + light[2]) * 0.25f)};
        bool same = true;
        for (size_t channel = 0; channel < 3; ++channel) {
          const float expected = pack ? packed[channel] : light[channel];
          same = same && std::abs(half_of(found[channel]) - expected) <= (2.f * half_step(expected)) + (1e-6f * std::max({light[0], light[1], light[2]})) + room;
        }
        return same;
      };
      // What 0.004 of the paths' shine is over a mirrored pixel's colours, and float's own rounding of the rest.
      const auto seen_same = [&](const Half4& found, const Seen& seen, bool matte) {
        if (seen.tie) return true;  // the colour's own row judges it, the finish's all the light
        std::array<float, 3> light = {};
        float room = 0.f;
        for (size_t channel = 0; channel < 3; ++channel) {
          light[channel] = static_cast<float>(matte ? seen.torch[channel] + seen.paths[channel] : seen.shine[channel]);
          const double colour = (matte ? seen.matte_colour : seen.f0)[channel];
          if (colour > 0.0) room = std::max(room, static_cast<float>(0.004 * seen.shine_paths[channel] / colour) + (light[channel] * 1e-5f));
        }
        return same_light(found, light, room);
      };
      expect(row + ".matte", [&](size_t index) {
        if (mirrored(index)) return !seen_same(made.diffuse[index], seen_at(index, one.flags, one.strength), true);
        const std::array<float, 3> light = there(index) ? matte_of(index, one.flags, one.strength) : std::array<float, 3>{};
        return !same_light(made.diffuse[index], light);
      });
      expect(row + ".shine", [&](size_t index) {
        if (mirrored(index)) return !seen_same(made.specular[index], seen_at(index, one.flags, one.strength), false);
        return !same_light(made.specular[index], (positions[index][3] > 0.f) ? shine_of(index, one.flags) : std::array<float, 3>{});
      });
      expect(row + ".matte_distance", [&](size_t index) {
        const float found = half_of(made.diffuse[index][3]);
        if (!there(index)) return found != 0.f;
        const float paths_metres = ((one.flags & PATHS) != 0) ? path_metres(index) : 0.f;
        const float plain_metres = (paths_metres > 0.f || !added) ? paths_metres : torch(index, 3);
        // Metres out of a compressed distance: near 2 its float keeps fewer digits of them (at 65504 m a thousandth).
        if (!pack) return !(std::abs(found - plain_metres) <= half_step(plain_metres) + (((one.flags & COMPRESSED) != 0) ? plain_metres * 5e-3f : 0.f));
        const float near_torch = added ? normalized(index, torch(index, 3), one.a, 1.f) : 0.f;
        const float paths_hit = normalized(index, paths_metres, one.a, 1.f);
        float expected = std::max(near_torch, paths_hit);  // one of them 0: the other
        if (near_torch > 0.f && paths_hit > 0.f) {
          float torch_light = luminance({torch(index, 0), torch(index, 1), torch(index, 2)});
          float all_light = torch_light + (((one.flags & PATHS) != 0) ? luminance(path_light(index)) * one.strength : 0.f);
          if (mirrored(index)) {
            const Seen seen = seen_at(index, one.flags, one.strength);
            const auto single = [](const std::array<double, 3>& light) { return std::array<float, 3>{static_cast<float>(light[0]), static_cast<float>(light[1]), static_cast<float>(light[2])}; };
            torch_light = luminance(single(seen.torch));
            all_light = torch_light + luminance(single(seen.paths));
          }
          expected = std::lerp(paths_hit, near_torch, std::min(torch_light / std::max(all_light, 1e-6f), 0.5f));
          if (mirrored(index)) return !(std::abs(found - expected) <= 1e-3f + (0.01f * std::abs(near_torch - paths_hit)));  // the share's own room
        }
        return !(std::abs(found - expected) <= 1e-3f);
      });
      expect(row + ".shine_distance", [&](size_t index) {
        const float found = half_of(made.specular[index][3]);
        const bool there = positions[index][3] > 0.f;
        float shine_metres = (there && added) ? shine(index, 3) : 0.f;
        if (!pack) return !(std::abs(found - shine_metres) <= half_step(shine_metres));
        if (there && (one.flags & PATHS_SHINE) != 0 && path_metres(index) > 0.f) shine_metres = path_metres(index);
        const float told = told_roughness(index);
        const float expected = normalized(index, shine_metres, one.a, told);
        const float room = std::max(std::abs(normalized(index, shine_metres, one.a, told - told_apart(index)) - expected),
                                    std::abs(normalized(index, shine_metres, one.a, told + told_apart(index)) - expected));
        return !(std::abs(found - expected) <= 1e-3f + room);
      });
      if (!pack) {
        expect(row + ".view_untouched", [&](size_t index) { return made.result.view_z[index] != 0.f || made.result.normal_roughness[index] != 0u; });
        continue;
      }
      expect(row + ".view_z", [&](size_t index) {
        const float expected = there(index) ? depth_at(index) : SKY_VIEW_Z;
        return !(std::abs(made.result.view_z[index] - expected) <= 2e-5f * expected);
      });
      expect_normal(row + ".normal", made.result.normal_roughness, guides, false, false, [&](size_t index) { return uncoloured(index) || mirrored(index); });
      if (mirrors) {
        expect(row + ".seen_normal", [&](size_t index) {
          const std::array<float, 4> found = decoded(made.result.normal_roughness[index]);
          return mirrored(index) && !(Dot({found[0], found[1], found[2]}, {seen_normal[index][0], seen_normal[index][1], seen_normal[index][2]}) >= 0.9999f
                                      && (made.result.normal_roughness[index] >> 30) == 0u);
        });
        expect(row + ".motion", [&](size_t index) {
          if (positions[index][3] <= 0.f) return made.motion[index] != seen_motion[index];
          const std::array<float, 4>& from = mirrored(index) ? seen_motion[index] : own_motion[index];
          return made.motion[index] != std::array<float, 4>{from[0], from[1], from[2], mirrored(index) ? from[3] : 0.f};
        });
        // [NV: RTXPT PostProcess.hlsl:67-99 of the normals the mirrors show; NRD.hlsli NRD_GetNormalizedStrandThickness, PixelRadiusToWorld]
        expect(row + ".threshold", [&](size_t index) {
          if (positions[index][3] <= 0.f) return made.threshold[index] != 7u;
          double told = 0.0;
          if (mirrored(index)) {
            const auto unit_at = [&](size_t at) {
              const std::array<float, 4>& normal = seen_normal[at];
              const double length = std::sqrt((double{normal[0]} * normal[0]) + (double{normal[1]} * normal[1]) + (double{normal[2]} * normal[2]));
              return std::array<double, 3>{normal[0] / length, normal[1] / length, normal[2] / length};
            };
            const std::array<double, 3> own = unit_at(index);
            const size_t x = index % WIDTH, y = index / WIDTH;
            double turned = 0.0;
            for (const size_t at : {(x > 0) ? index - 1 : index, (x + 1 < WIDTH) ? index + 1 : index, (y > 0) ? index - WIDTH : index, (y + 1 < HEIGHT) ? index + WIDTH : index}) {
              const std::array<double, 3> other = unit_at(at);
              turned += (seen_motion[at][3] == static_cast<float>(STAMP)) ? 1.0 - ((own[0] * other[0]) + (own[1] * other[1]) + (own[2] * other[2])) : 0.02;
            }
            told = std::clamp((turned - 0.00002) * 25.0, 0.0, 1.0);
          } else if (!uncoloured(index) && std::fmod(lane_normal[index][3], GUIDE_LIT_BEHIND) == 2.f) {
            told = std::clamp(0.5 * (2.0 * view_z[index] * tan_y / HEIGHT) / ((80e-6 * one.a / 3.0) + 1e-6), 0.0, 1.0);
          }
          return std::abs(made.threshold[index] - (told * 255.0)) > 0.62;  // a store into UNORM is off by .6 of a step at most (D3D11.3 functional spec 3.2.3.6)
        });
        expect(row + ".colours", [&](size_t index) {
          if (!mirrored(index)) return made.matte_colour[index] != seen_matte[index] || made.shine_colour[index] != seen_f0[index];
          const Seen seen = seen_at(index, one.flags, one.strength);
          const std::array<double, 3> matte = unpacked(made.matte_colour[index]), f0_found = unpacked(made.shine_colour[index]);
          const double room = seen.tie ? 1.01 / 1023.0 : 1e-9;
          bool same = true;
          for (size_t channel = 0; channel < 3; ++channel) same = same && std::abs(matte[channel] - seen.matte_colour[channel]) < room && std::abs(f0_found[channel] - seen.f0[channel]) < room;
          return !same;
        });
      }
      expect(row + ".colourless_id", [&](size_t index) { return uncoloured(index) && (made.result.normal_roughness[index] >> 30) != (there(index) ? 1u : 0u); });
      expect(row + ".roughness", [&](size_t index) {
        const float expected = there(index) ? told_roughness(index) : 1.f;
        return !(std::abs(decoded(made.result.normal_roughness[index])[3] - expected) <= (1.01f / 511.f) + told_apart(index));
      });
    }

    // The rect smaller than the textures, as DLSS draws it: the whole picture's values in it, nothing past it.
    if (wants("PAIR.rect")) {
      Front whole;
      Front part;
      CHECK(front(cases[0].flags, cases[0].strength, cases[0].a, false, &whole));
      pair_rect = {(WIDTH * 2) / 3, (HEIGHT * 2) / 3};
      const bool made = front(cases[0].flags, cases[0].strength, cases[0].a, false, &part);
      const std::array<uint32_t, 2> rect = std::exchange(pair_rect, {WIDTH, HEIGHT});
      CHECK(made);
      const auto inside = [&](size_t index) { return index % WIDTH < rect[0] && index / WIDTH < rect[1]; };
      expect("PAIR.rect.matte", [&](size_t index) { return part.diffuse[index] != (inside(index) ? whole.diffuse[index] : torch_raw[index]); });
      expect("PAIR.rect.shine", [&](size_t index) { return part.specular[index] != (inside(index) ? whole.specular[index] : shine_raw[index]); });
      expect("PAIR.rect.view_z", [&](size_t index) { return part.result.view_z[index] != (inside(index) ? whole.result.view_z[index] : 0.f); });
      expect("PAIR.rect.normal", [&](size_t index) { return part.result.normal_roughness[index] != (inside(index) ? whole.result.normal_roughness[index] : 0u); });
    }

    // The finish over the front's own output. The few texels of the test's plane past the front's mark of the sky (1e7, up to 5e7 m
    // at its horizon; NRD's own range ends at 1e6; no game's far plane) are its sky.
    const auto finished = [&](size_t index) { return positions[index][3] > 0.f && depth_at(index) < 1e7f; };
    const std::array<Case, 12> finishes = {{
        {"torches", TORCHES | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"torches_r11g11b10", TORCHES | GUIDES | ADD | PACK | R11G11B10, 1.f, 3.f, false},
        {"paths_half", PATHS | GUIDES | ADD | PACK, 0.5f, 3.f, false},
        {"paths_four", PATHS | GUIDES | ADD | PACK, 4.f, 3.f, false},
        {"both", TORCHES | PATHS | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"paths_shine_alone", PATHS | PATHS_SHINE | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"both_four_r11g11b10", TORCHES | PATHS | GUIDES | ADD | PACK | R11G11B10, 4.f, 3.f, false},
        {"both_shine", TORCHES | PATHS | PATHS_SHINE | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"both_shine_r11g11b10", TORCHES | PATHS | PATHS_SHINE | GUIDES | ADD | PACK | R11G11B10, 0.5f, 3.f, false},
        {"mirrors", TORCHES | PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK, 0.5f, 3.f, false},
        {"mirrors_alone", PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK, 1.f, 3.f, false},
        {"mirrors_r11g11b10", TORCHES | PATHS | PATHS_SHINE | MIRRORS | GUIDES | ADD | PACK | R11G11B10, 1.f, 3.f, false},
    }};
    for (const Case& one : finishes) {
      const std::string row = std::string("PAIR_FINISH.") + one.name;
      if (!wants(row) && !(&one == finishes.data() && only_row == "PAIR_FINISH.layout")) continue;
      Front made;
      CHECK(front(one.flags, one.strength, one.a, false, &made));
      // The front left it out (no base colour, no shine in the frame): its bounce stays as it was.
      const auto left_out = [&](size_t index) { return (one.flags & PATHS) != 0 && (one.flags & (TORCHES | PATHS_SHINE)) == 0 && index % 23 == 0; };
      const bool in_11_bits = (one.flags & R11G11B10) != 0;
      constexpr float BEFORE = 0.25f;  // what stood in the torch texture
      std::vector<Half4> light(WIDTH * HEIGHT, Half4{XMConvertFloatToHalf(BEFORE), XMConvertFloatToHalf(BEFORE), XMConvertFloatToHalf(BEFORE), 0});
      const DirectX::XMFLOAT3 before(BEFORE, BEFORE, BEFORE);
      DirectX::PackedVector::XMFLOAT3PK before_small;
      DirectX::PackedVector::XMStoreFloat3PK(&before_small, DirectX::XMLoadFloat3(&before));
      std::vector<uint32_t> light_small(WIDTH * HEIGHT, before_small.v);
      std::vector<Half4> bounced = paths_raw;
      const ComPtr<ID3D12Resource> light_texture = in_11_bits ? filled(DXGI_FORMAT_R11G11B10_FLOAT, light_small.data(), 4) : filled(DXGI_FORMAT_R16G16B16A16_FLOAT, light.data(), 8);
      const ComPtr<ID3D12Resource> bounced_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, bounced.data(), 8);
      std::vector<Half4> reflected = reflection_raw;
      const ComPtr<ID3D12Resource> reflected_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, reflected.data(), 8);
      const ComPtr<ID3D12Resource> depth_texture = filled(DXGI_FORMAT_R32_FLOAT, made.result.view_z.data(), 4);
      CHECK(execute());
      std::map<std::string, ID3D12Resource*> inputs = {{"denoised", made.diffuse_texture.Get()}, {"denoised_shine", made.specular_texture.Get()}, {"view_z", depth_texture.Get()},
                                                       {"light_surface", surface_texture.Get()}, {"positions", positions_texture.Get()}, {"bounce", bounced_texture.Get()},
                                                       {"torch_light", light_texture.Get()}, {"specular_f0_guide", f0_texture.Get()}, {"reflection", reflected_texture.Get()}};
      if (mirrors) inputs.insert({{"mirrored_motion", made.mirrors[0].Get()}, {"seen_matte_colour", made.mirrors[1].Get()}, {"seen_shine_colour", made.mirrors[2].Get()}});
      const Result done = run({L"NRD_FINISH_PAIR"}, inputs, Signal::COLOUR, true, 0u, L"rt_nrd_finish.hlsl");
      CHECK(done.ran && copy(bounced_texture.Get(), bounced.data(), 8, false) && copy(reflected_texture.Get(), reflected.data(), 8, false)
            && copy(light_texture.Get(), in_11_bits ? static_cast<void*>(light_small.data()) : static_cast<void*>(light.data()), in_11_bits ? 4 : 8, false));
      staging.clear();
      const auto light_at = [&](size_t index) {
        if (!in_11_bits) return std::array<float, 3>{half_of(light[index][0]), half_of(light[index][1]), half_of(light[index][2])};
        DirectX::XMFLOAT3 value;
        const DirectX::PackedVector::XMFLOAT3PK packed(light_small[index]);
        DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed));
        return std::array<float, 3>{value.x, value.y, value.z};
      };
      expect(row + ".torch_light", [&](size_t index) {
        const std::array<float, 3> found = light_at(index);
        if ((one.flags & TORCHES) == 0) return found != std::array<float, 3>{BEFORE, BEFORE, BEFORE};
        const uint32_t model = surfaces[index][3];
        if (!finished(index) || model == 0 || (one.flags & PATHS_SHINE) != 0) return found != std::array<float, 3>{};
        const auto texel = [&](size_t word, uint32_t byte) { return static_cast<float>((surfaces[index][word] >> (byte * 8)) & 255u) / 255.f; };
        const std::array<float, 3> matte = matte_of(index, one.flags, one.strength);
        bool same = true;
        for (uint32_t channel = 0; channel < 3; ++channel) {
          const float colour = (model == 3) ? texel(1, channel) : (texel(1, channel) * texel(1, channel) * (1.f - texel(1, 3)));
          const float shine_tint = shine_colour(index, one.flags, channel);
          const bool matte_too = (one.flags & PATHS) == 0;
          const float expected = (shine(index, channel) * shine_tint) + (matte_too ? matte[channel] * colour : 0.f);
          const float packing = 4.f * ((half_step(std::max({shine(index, 0), shine(index, 1), shine(index, 2)})) * shine_tint)
                                       + (matte_too ? half_step(std::max({matte[0], matte[1], matte[2]})) * colour : 0.f));
          same = same && std::abs(found[channel] - expected) <= (half_step(expected) * (in_11_bits ? ((channel == 2) ? 32.f : 16.f) : 1.f)) + packing;
        }
        return !same;
      });
      // The sum with its colour back in the paths' own place, at every pixel, of the game's light models or none; else that texture stays.
      expect(row + ".reflection", [&](size_t index) {
        if ((one.flags & PATHS_SHINE) == 0 || !finished(index)) return std::memcmp(reflected[index].data(), reflection_raw[index].data(), 8) != 0;
        if (mirrored(index)) {  // all of its light, whatever the split
          const Seen seen = seen_at(index, one.flags, one.strength);
          std::array<double, 3> matte = {};
          for (size_t channel = 0; channel < 3; ++channel) matte[channel] = seen.torch[channel] + seen.paths[channel];
          const float matte_step = half_step(static_cast<float>(std::ranges::max(matte)));
          const float shine_step = half_step(static_cast<float>(std::ranges::max(seen.shine)));
          bool same = half_of(reflected[index][3]) == 2.f;
          for (size_t channel = 0; channel < 3; ++channel) {
            const double all = (matte[channel] * seen.matte_colour[channel]) + (seen.shine[channel] * seen.f0[channel]);
            const double packing = 4.0 * ((matte_step * seen.matte_colour[channel]) + (shine_step * seen.f0[channel]));
            same = same && std::abs(half_of(reflected[index][channel]) - all) <= half_step(static_cast<float>(all)) + packing + (all * 1e-5);
          }
          return !same;
        }
        const std::array<float, 3> light = shine_of(index, one.flags);
        const float brightest = std::max({light[0], light[1], light[2]});
        bool same = half_of(reflected[index][3]) == 2.f;
        for (uint32_t channel = 0; channel < 3; ++channel) {
          const float colour = shine_colour(index, one.flags, channel);
          same = same && std::abs(half_of(reflected[index][channel]) - (light[channel] * colour)) <= half_step(light[channel] * colour) + (4.f * half_step(brightest) * colour);
        }
        return !same;
      });
      expect(row + ".bounce", [&](size_t index) {
        if ((one.flags & PATHS) == 0 || !finished(index) || left_out(index)) return std::memcmp(bounced[index].data(), paths_raw[index].data(), 6) != 0;
        if (mirrored(index)) return half_of(bounced[index][0]) != 0.f || half_of(bounced[index][1]) != 0.f || half_of(bounced[index][2]) != 0.f;
        const std::array<float, 3> matte = matte_of(index, one.flags, one.strength);
        const float brightest = std::max({matte[0], matte[1], matte[2]}) / one.strength;
        bool same = true;
        for (size_t channel = 0; channel < 3; ++channel) same = same && std::abs(half_of(bounced[index][channel]) - (matte[channel] / one.strength)) <= 4.f * half_step(brightest);
        return !same;
      });
      expect(row + ".bounce_w", [&](size_t index) {
        const float was = half_of(paths_raw[index][3]);
        const float found = half_of(bounced[index][3]);
        if ((one.flags & (TORCHES | PATHS)) != (TORCHES | PATHS) || !finished(index) || was != 0.f || mirrored(index)) return found != was;
        return !(std::abs(found - std::min(positions[index][3], FAR_AWAY)) <= half_step(std::min(positions[index][3], FAR_AWAY)));
      });
    }
  }
  // 8: a light of its own at every texel, never 0.
  if (!pair_alone && wants("BOUNCE_FINISH")) {
    std::vector<std::array<float, 4>> whole(WIDTH * HEIGHT);  // the paths' own output at every pixel: light, distance; the sky 0
    for (size_t index = 0; index < whole.size(); ++index) {
      if (positions[index][3] > 0.f) whole[index] = {lane_light[index][0] + 0.25f, lane_light[index][1] + 0.5f, lane_light[index][2] + 0.75f, positions[index][3]};
    }
    const auto pack = [&](std::vector<std::array<float, 4>>* light, uint32_t field) {
      const ComPtr<ID3D12Resource> light_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, light->data(), 16);
      std::map<std::string, ID3D12Resource*> inputs = lane_inputs;
      inputs["bounce"] = light_texture.Get();
      if (!execute()) return Result{};
      staging.clear();
      bounce_bits = field << 2;
      Result packed = run({L"NRD_FRONT_BOUNCE"}, inputs, Signal::COLOUR, true);
      bounce_bits = 0u;
      return packed;
    };
    const auto finish = [&](std::vector<std::array<float, 4>> signal, std::vector<std::array<float, 4>>* written, uint32_t packed) {
      const ComPtr<ID3D12Resource> signal_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, signal.data(), 16);
      const ComPtr<ID3D12Resource> written_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, written->data(), 16);
      if (!execute()) return false;
      staging.clear();
      light_packed = packed;
      const bool ran = run({L"NRD_FINISH_BOUNCE"}, {{"denoised", signal_texture.Get()}, {"positions", positions_texture.Get()}, {"written", written_texture.Get()}},
                           Signal::COLOUR, true, 0u, L"rt_nrd_finish.hlsl")
                           .ran;
      light_packed = 0u;
      return ran && copy(written_texture.Get(), written->data(), 16, false);
    };
    const auto light_is = [&](const std::array<float, 4>& found, const std::array<float, 4>& expected) {
      bool same = found[3] == expected[3];
      for (size_t channel = 0; channel < 3; ++channel) same = same && std::abs(found[channel] - expected[channel]) <= 1e-4f;
      return same;
    };
    const Result denoised = pack(&whole, 0u);  // no denoiser between
    CHECK(denoised.ran);
    std::vector<std::array<float, 4>> full(WIDTH * HEIGHT);
    for (size_t index = 0; index < full.size(); ++index) {
      if (whole[index][3] > 0.f) full[index] = {9.f, 9.f, 9.f, whole[index][3]};
    }
    CHECK(finish(denoised.signal, &full, 0u));
    expect("BOUNCE_FINISH.full", [&](size_t index) { return !light_is(full[index], whole[index]); });
    for (const uint32_t field : {1u, 2u}) {
      const std::string row = "BOUNCE_FINISH.field" + std::to_string(field);
      const auto traced = [&](size_t index) {  // the traced pixel of its row pair
        const size_t x = index % WIDTH;
        const size_t y = index / WIDTH;
        return (y * WIDTH) + (x & ~size_t{1}) + ((y + field) & 1u);
      };
      std::vector<std::array<float, 4>> half(WIDTH * HEIGHT);  // the half wide paths', nothing right of them
      for (size_t index = 0; index < half.size(); ++index) half[((index / WIDTH) * WIDTH) + ((index % WIDTH) >> 1)] = whole[traced(index)];
      const Result packed = pack(&half, field);
      CHECK(packed.ran);
      std::vector<std::array<float, 4>> shown = half;
      CHECK(finish(denoised.signal, &shown, 1u));
      expect(row + ".picture", [&](size_t index) { return shown[index] != full[index]; });
      expect(row + ".lit", [&](size_t index) { return (positions[index][3] > 0.f) != (shown[index][0] > 0.f && shown[index][3] > 0.f); });
      shown = half;
      CHECK(finish(packed.signal, &shown, 2u));
      expect(row + ".refused", [&](size_t index) {
        std::array<float, 4> expected = whole[traced(index)];
        expected[3] = whole[index][3];
        return !light_is(shown[index], (whole[index][3] > 0.f) ? expected : std::array<float, 4>{});
      });
    }
  }
  // 11: what a player sees of cloth with light behind it. The light on it is worked out here as a sum over the whole sphere.
  if (!pair_alone && wants("SH_SHEET")) {
    constexpr double THROUGH = 0.35;  // rt_scene.hlsli THIN_TRANSMITTANCE; the bars hold for any
    constexpr double PI = 3.14159265358979;
    using Way = std::array<double, 3>;
    struct Shown {
      double light = 0.;
      Way raw = {};     // the sum of each way x its light: what NRD gets
      Way turned = {};  // the same with the ways from behind mirrored to the front, as the paths sent them until 12-29
    };
    // The light behind the sail: over sunlit ground, its front to ground in shade; the awning's: the ground under it, the sky over it.
    const auto sail_light = [](const Way& way) { return (way[2] > 0.) ? 1. : (way[0] > 0. ? 0.1 : 1.5); };
    const auto awning_light = [](const Way& way) { return (way[2] > 0.) ? 1. : 0.15; };
    const auto shown_by = [&](const Way& normal, double through, const auto& light_from) {
      constexpr int RINGS = 200;
      Shown sum;
      for (int ring = 0; ring < RINGS; ++ring) {
        const double height = ((ring + 0.5) / RINGS * 2.) - 1.;
        const double round = std::sqrt(1. - (height * height));
        for (int step = 0; step < 2 * RINGS; ++step) {
          const double turn = (step + 0.5) / RINGS * PI;
          const Way way = {round * std::cos(turn), round * std::sin(turn), height};
          const double along = (way[0] * normal[0]) + (way[1] * normal[1]) + (way[2] * normal[2]);
          const double part = std::abs(along) * ((along > 0.) ? 1. - through : through) * light_from(way) * 2. / (RINGS * RINGS);
          sum.light += part;
          for (size_t axis = 0; axis < 3; ++axis) {
            sum.raw[axis] += part * way[axis];
            sum.turned[axis] += part * (way[axis] - (2. * std::min(along, 0.) * normal[axis]));
          }
        }
      }
      return sum;
    };
    // Four bands: a flat sail, a flat awning from below, a sail's folds of 15 degrees each way, whose texels all hold the folds' mean (NRD's
    // blur), and the flat sail with a pole of 5 pixels before it, .5 % nearer: within the 1 % the upsampling takes for one surface.
    constexpr uint32_t BAND = WIDTH / 4;
    constexpr uint32_t FOLDS = 13;
    constexpr uint32_t SCALE = 2;
    const Shown sail = shown_by({1., 0., 0.}, THROUGH, sail_light);
    const Shown awning = shown_by({0., 0., -1.}, THROUGH, awning_light);
    const Shown pole = shown_by({1., 0., 0.}, 0., sail_light);
    std::array<Way, FOLDS> fold_normals = {};
    std::array<Shown, FOLDS> folds = {};
    Shown fold_mean;
    for (uint32_t fold = 0; fold < FOLDS; ++fold) {
      const double angle = (-15. + (30. * fold / (FOLDS - 1))) * PI / 180.;
      fold_normals[fold] = {std::cos(angle), 0., -std::sin(angle)};
      folds[fold] = shown_by(fold_normals[fold], THROUGH, sail_light);
      fold_mean.light += folds[fold].light / FOLDS;
      for (size_t axis = 0; axis < 3; ++axis) {
        fold_mean.raw[axis] += folds[fold].raw[axis] / FOLDS;
        fold_mean.turned[axis] += folds[fold].turned[axis] / FOLDS;
      }
    }
    const auto band_of = [](uint32_t x) { return x / BAND; };
    const auto fold_of = [](uint32_t x) { return (x / 2) % FOLDS; };
    const auto on_pole = [&](uint32_t x) { return band_of(x) == 3 && x % 64 >= 29 && x % 64 < 34; };
    const auto own = [&](uint32_t x) -> const Shown& { return on_pole(x) ? pole : ((band_of(x) == 1) ? awning : ((band_of(x) == 2) ? folds[fold_of(x)] : sail)); };
    std::vector<std::array<float, 4>> places(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> marked(WIDTH * HEIGHT);
    std::vector<float> texels_z(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> texels_sh0(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> texels_raw(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> texels_turned(WIDTH * HEIGHT);
    const auto depth_of = [&](uint32_t x) { return on_pole(x) ? 19.9f : 20.f; };
    tw_test::InParallel(HEIGHT, [&](size_t y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const size_t index = (y * WIDTH) + x;
        const Vec3 way = Normalize(Add(forward, Add(Scale(right, ((x + 0.5f) / WIDTH * 2.f - 1.f) * tan_x), Scale(up, (1.f - (y + 0.5f) / HEIGHT * 2.f) * tan_y))));
        const float distance_there = depth_of(x) / Dot(way, forward);
        const Vec3 place = Add(camera, Scale(way, distance_there));
        places[index] = {place.x, place.y, place.z, distance_there};
        const Way normal = (band_of(x) == 1) ? Way{0., 0., -1.} : ((band_of(x) == 2) ? fold_normals[fold_of(x)] : Way{1., 0., 0.});
        marked[index] = {static_cast<float>(normal[0]), static_cast<float>(normal[1]), static_cast<float>(normal[2]), on_pole(x) ? 0.f : GUIDE_SHEET + 2.f};
      }
      if (y >= HEIGHT / SCALE) return;
      for (uint32_t u = 0; u < WIDTH / SCALE; ++u) {
        const size_t texel = (y * WIDTH) + u;
        texels_z[texel] = depth_of((u * SCALE) + (SCALE / 2));
        Shown mean;
        for (uint32_t pixel = 0; pixel < SCALE; ++pixel) {
          const Shown& part = (band_of(u * SCALE) == 2) ? fold_mean : own((u * SCALE) + pixel);
          mean.light += part.light / SCALE;
          for (size_t axis = 0; axis < 3; ++axis) {
            mean.raw[axis] += part.raw[axis] / SCALE;
            mean.turned[axis] += part.turned[axis] / SCALE;
          }
        }
        texels_sh0[texel] = {static_cast<float>(mean.light), 0.f, 0.f, 0.5f};
        texels_raw[texel] = {static_cast<float>(mean.raw[0]), static_cast<float>(mean.raw[1]), static_cast<float>(mean.raw[2]), 0.f};
        texels_turned[texel] = {static_cast<float>(mean.turned[0]), static_cast<float>(mean.turned[1]), static_cast<float>(mean.turned[2]), 0.f};
      }
    }, 8);
    const ComPtr<ID3D12Resource> places_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, places.data(), 16);
    const ComPtr<ID3D12Resource> marked_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, marked.data(), 16);
    const ComPtr<ID3D12Resource> texels_z_texture = filled(DXGI_FORMAT_R32_FLOAT, texels_z.data(), 4);
    const ComPtr<ID3D12Resource> sh0_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_sh0.data(), 16);
    const ComPtr<ID3D12Resource> raw_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_raw.data(), 16);
    const ComPtr<ID3D12Resource> turned_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels_turned.data(), 16);
    const ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    CHECK(execute());
    resolve = {WIDTH / SCALE, HEIGHT / SCALE, WIDTH, HEIGHT, SCALE};
    const auto finish = [&](ID3D12Resource* ways, uint32_t with_sheets, std::vector<std::array<float, 4>>* light) {
      sheets = with_sheets;
      const bool ran = run({}, {{"sh0", sh0_texture.Get()}, {"sh1", ways}, {"positions", places_texture.Get()}, {"guide_normals", marked_texture.Get()},
                                {"texel_view_z", texels_z_texture.Get()}, {"written", written_texture.Get()}},
                           Signal::OCCLUSION, true, 0u, L"rt_nrd_finish_sh.hlsl")
                           .ran;
      sheets = 0u;
      light->resize(WIDTH * HEIGHT);
      return ran && copy(written_texture.Get(), light->data(), 16, false);
    };
    std::vector<std::array<float, 4>> ships;
    std::vector<std::array<float, 4>> resolve_left_on;  // the planted fault
    std::vector<std::array<float, 4>> before;           // the mirrored ways with the resolve, until 12-29
    CHECK(finish(raw_texture.Get(), 1u, &ships) && finish(raw_texture.Get(), 0u, &resolve_left_on) && finish(turned_texture.Get(), 0u, &before));
    struct Error {
      double rms = 0.;
      double least = 1e30;  // shown for its own light
      double most = 0.;
      double Worst() const { return std::max(most - 1., 1. - least); }
      double Off() const { return std::max(most, 1. / least); }
    };
    const auto error_of = [&](const std::vector<std::array<float, 4>>& light, uint32_t band, bool poles) {
      Error error;
      uint64_t pixels = 0;
      for (uint32_t y = 4; y < HEIGHT - 4; ++y) {
        for (uint32_t x = (band * BAND) + 4; x < ((band + 1) * BAND) - 4; ++x) {
          if (on_pole(x) != poles) continue;
          const double share = light[(size_t{y} * WIDTH) + x][0] / own(x).light;
          error.least = std::min(error.least, share);
          error.most = std::max(error.most, share);
          error.rms += (share - 1.) * (share - 1.);
          ++pixels;
        }
      }
      error.rms = std::sqrt(error.rms / static_cast<double>(pixels));
      return error;
    };
    const auto say = [&](const std::string& row, bool good, const std::string& numbers) {
      if (!only_row.empty() && row != only_row) return;
      std::printf("%s %s: %s\n", good ? "ok  " : "FAIL", row.c_str(), numbers.c_str());
      failures += good ? 0 : 1;
      if (!only_row.empty()) throw RowDone();
    };
    const auto shares = [](const Error& error) { return std::format("{:.3f} to {:.3f}", error.least, error.most); };
    constexpr double FLAT = 0.03;
    constexpr double FOLDED = 0.08;
    for (const auto& [row, band] : {std::pair{"SH_SHEET.sail", 0u}, std::pair{"SH_SHEET.awning", 1u}}) {
      const Error now = error_of(ships, band, false);
      const Error fault = error_of(resolve_left_on, band, false);
      say(row, now.Worst() <= FLAT && fault.Worst() > 3. * FLAT, std::format("{} of the light that is right (within {}); her resolve left on {}; the ways mirrored {}", shares(now), FLAT, shares(fault), shares(error_of(before, band, false))));
    }
    const Error fold = error_of(ships, 2, false);
    const Error fold_fault = error_of(resolve_left_on, 2, false);
    say("SH_SHEET.fold", fold.rms <= FOLDED && fold_fault.rms > 3. * FOLDED, std::format("rms {:.1f} % off (at most {:.0f}); her resolve left on {:.1f}; the ways mirrored {:.1f}", 100. * fold.rms, 100. * FOLDED, 100. * fold_fault.rms, 100. * error_of(before, 2, false).rms));
    const Error rim = error_of(ships, 3, true);
    const Error rim_before = error_of(before, 3, true);
    say("SH_SHEET.pole", rim.Off() <= rim_before.Off() && rim_before.Off() > 1.1, std::format("the pole {} of its light, with the ways mirrored {}", shares(rim), shares(rim_before)));
    expect("SH_SHEET.others", [&](size_t index) { return marked[index][3] == 0.f && std::memcmp(&ships[index], &resolve_left_on[index], 16) != 0; });
  }

  // 10.
  if (!pair_alone && wants("REFLECT_MATERIAL")) {
    std::vector<std::array<uint8_t, 4>> f0(WIDTH * HEIGHT);
    std::vector<std::array<float, 4>> light(WIDTH * HEIGHT);
    for (size_t index = 0; index < f0.size(); ++index) {
      const auto random = static_cast<uint32_t>(index * 2654435761u);
      f0[index] = {static_cast<uint8_t>(random >> 24), static_cast<uint8_t>(random >> 16), static_cast<uint8_t>(random >> 8), static_cast<uint8_t>((index / 3) % 4 == 0 ? 255 : 0)};
      if ((index / 7) % 5 == 0) f0[index] = {0, 0, 255, f0[index][3]};  // no F0 in two channels
      light[index] = {lane_light[index][0] + 0.25f, lane_light[index][1] + 0.5f, lane_light[index][2] + 0.75f, lane_hit[index]};
    }
    const ComPtr<ID3D12Resource> f0_texture = filled(DXGI_FORMAT_R8G8B8A8_UNORM, f0.data(), 4);
    // NRD's specular factor [NV: NRD 8f54396 NRD.hlsli:728-739 and its _NRD_EnvironmentTerm_Rtg], in doubles.
    const auto factor = [&](size_t index, bool squared) {
      const Vec3 view = Normalize(Add(camera, {-positions[index][0], -positions[index][1], -positions[index][2]}));
      const Vec3 guide = {lane_normal[index][0], lane_normal[index][1], lane_normal[index][2]};
      const double across = (Dot(guide, guide) > 0.f) ? std::abs(static_cast<double>(Dot(Normalize(guide), view))) : 1.0;
      const double rough = squared ? std::max(static_cast<double>(lane_rough[index]), 0.04) : static_cast<double>(lobe_roughness(lane_rough[index]));
      const double m = std::min(rough * rough, 1.0);
      const auto row = [](double a, double b, double c, const std::array<double, 3>& by) { return (a * by[0]) + (b * by[1]) + (c * by[2]); };
      const std::array<double, 3> cubed = {1.0, across, across * across * across};
      const std::array<double, 3> squares = {1.0, across * across, across * across * across};
      const double bias = ((0.99044 - (1.28514 * across)) + ((1.29678 - (0.755907 * across)) * m))
                          / (row(1.0, 2.92338, 59.4188, cubed) + (row(20.3225, -27.0302, 222.592, cubed) * m) + (row(121.563, 626.13, 316.627, cubed) * m * m * m));
      const double scale = ((0.0365463 + (3.32707 * across)) + ((9.0632 - (9.04756 * across)) * m))
                           / (row(1.0, 3.59685, -1.36772, squares) + (row(9.04401, -16.3174, 9.22949, squares) * m) + (row(5.56589, 19.7886, -20.2123, squares) * m * m * m));
      std::array<double, 3> out = {};
      for (size_t k = 0; k < 3; ++k) {
        const double shine = std::clamp((std::pow(f0[index][k] / 255.0, 2.2) * scale) + bias, 0.0, 1.0) * (0.1 + (0.9 * rough));
        out[k] = 0.02 + (0.98 * shine);
      }
      return out;
    };
    for (const bool squared : {false, true}) {
      const std::string row = std::string("REFLECT_MATERIAL.") + (squared ? "squared" : "default");
      if (!wants(row) && !(!squared && only_row == "REFLECT_MATERIAL.layout")) continue;
      const uint32_t path_flags = PATH_GUIDES | PATH_REFLECT_ENVIRONMENT | PATH_REFLECT_MATERIAL | (squared ? PATH_SQUARED_LOBE : 0u);
      lights_in_bounce = squared ? LIGHTS_LOBE_GUIDE : 0u;
      lobe = squared ? 3u : 0u;
      const ComPtr<ID3D12Resource> signal_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, light.data(), 16);
      CHECK(execute());
      std::map<std::string, ID3D12Resource*> inputs = lane_inputs;
      inputs["signal"] = signal_texture.Get();
      inputs["specular_f0_guide"] = f0_texture.Get();
      CHECK(run({L"NRD_FRONT_REFLECT"}, inputs, Signal::OCCLUSION, true, path_flags).ran);
      std::vector<std::array<float, 4>> packed(WIDTH * HEIGHT);
      CHECK(copy(signal_texture.Get(), packed.data(), 16, false));
      const auto seen = [&](size_t index) { return positions[index][3] > 0.f && view_z[index] <= far_z; };
      const auto unpacked = [&](size_t index) {  // Y, Co, Cg [NV: NRD.hlsli _NRD_YCoCgToLinear]
        const auto& value = packed[index];
        const double t = static_cast<double>(value[0]) - value[2];
        return std::array<double, 3>{t + value[1], static_cast<double>(value[0]) + value[2], t - value[1]};
      };
      expect(row + ".front", [&](size_t index) {
        if (!seen(index)) return false;
        const auto wanted = factor(index, squared);
        const auto found = unpacked(index);
        double most = 0.0;
        for (size_t k = 0; k < 3; ++k) most = std::max(most, light[index][k] / ((f0[index][3] == 255) ? 1.0 : wanted[k]));
        bool same = true;
        for (size_t k = 0; k < 3; ++k) same = same && std::abs(found[k] - (light[index][k] / ((f0[index][3] == 255) ? 1.0 : wanted[k]))) <= 1e-3 * most;
        return !same;
      });
      std::vector<std::array<float, 4>> shown(WIDTH * HEIGHT);
      for (size_t index = 0; index < shown.size(); ++index) shown[index] = {9.f, 9.f, 9.f, (f0[index][3] == 255) ? 1.f : 2.f};
      const ComPtr<ID3D12Resource> shown_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, shown.data(), 16);
      CHECK(execute());
      std::map<std::string, ID3D12Resource*> outputs = lane_inputs;
      outputs["denoised"] = signal_texture.Get();
      outputs["written"] = shown_texture.Get();
      outputs["specular_f0_guide"] = f0_texture.Get();
      CHECK(run({L"NRD_FINISH_REFLECT"}, outputs, Signal::COLOUR, true, 0u, L"rt_nrd_finish.hlsl").ran);
      CHECK(copy(shown_texture.Get(), shown.data(), 16, false));
      expect(row + ".round_trip", [&](size_t index) {
        if (!seen(index)) return false;
        bool same = shown[index][3] == ((f0[index][3] == 255) ? 1.f : 2.f);
        for (size_t k = 0; k < 3; ++k) same = same && std::abs(shown[index][k] - light[index][k]) <= 1e-3f * light[index][k];
        return !same;
      });
      staging.clear();
    }
    lobe = 0u;
    // The land's shine came with ReSTIR PT's paths: beyond NRD's range whatever lies in the signal; the water (the F0's alpha) as before.
    if (wants("REFLECT_MATERIAL.in_paths")) {
      std::map<std::string, ID3D12Resource*> inputs = lane_inputs;
      inputs["specular_f0_guide"] = f0_texture.Get();
      const auto front = [&](uint32_t bits, Result* made, std::vector<std::array<float, 4>>* packed) {
        lights_in_bounce = bits;
        const ComPtr<ID3D12Resource> signal_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, light.data(), 16);
        if (!execute()) return false;
        inputs["signal"] = signal_texture.Get();
        *made = run({L"NRD_FRONT_REFLECT"}, inputs, Signal::OCCLUSION, true, PATH_GUIDES | PATH_REFLECT_ENVIRONMENT | PATH_REFLECT_MATERIAL);
        packed->resize(WIDTH * HEIGHT);
        const bool read = made->ran && copy(signal_texture.Get(), packed->data(), 16, false);
        staging.clear();
        return read;
      };
      Result whole;
      Result water;
      std::vector<std::array<float, 4>> whole_packed;
      std::vector<std::array<float, 4>> water_packed;
      CHECK(front(0u, &whole, &whole_packed) && front(LIGHTS_SHINE_IN_PATHS, &water, &water_packed));
      const auto land = [&](size_t index) { return positions[index][3] > 0.f && f0[index][3] != 255; };
      expect("REFLECT_MATERIAL.in_paths.view_z", [&](size_t index) { return water.view_z[index] != (land(index) ? SKY_VIEW_Z : whole.view_z[index]); });
      expect("REFLECT_MATERIAL.in_paths.light", [&](size_t index) { return water_packed[index] != (land(index) ? std::array<float, 4>{} : whole_packed[index]); });
    }
    lights_in_bounce = 0u;
  }
  return 0;
  };
  if (argc > 4) {
    // The parts, or `only_row` alone: whether it was asked, and the run's exit code.
    const auto ask = [&]() -> std::pair<bool, int> {
      // As at the start: a row that ends a run leaves its pass's own values here, and may leave copies recorded.
      execute();
      staging.clear();
      staged = 0;
      resolve = {WIDTH, HEIGHT, WIDTH, HEIGHT, 1u};
      pair_flags = bounce_bits = light_packed = lobe = lights_in_bounce = late_layer = 0u;
      pair_rect = {WIDTH, HEIGHT};
      pair_strength = 1.f;
      failures = 0;
      bool asked = false;
      try {
        if (const int code = parts(); code != 0) return {false, code};
      } catch (const RowDone&) {
        asked = true;
      }
      std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
      return {asked, (failures == 0) ? 0 : 1};
    };
    if (faults.empty()) return ask().second;
    std::vector<std::string> rows;
    for (size_t index = 0; index < faults.size(); ++index) {
      planted = faults[index].folder;
      only_row = faults[index].row;
      if (std::ranges::find(rows, only_row) == rows.end()) rows.push_back(only_row);
      std::printf("== FAULT %zu\n", index);
      const int code = ask().second;
      std::printf("== CODE %d\n", code);
      std::fflush(stdout);
    }
    planted.clear();
    int unsound = 0;
    for (const std::string& row : rows) {
      only_row = row;
      const auto [asked, code] = ask();
      // A layout's row speaks only when it is wrong.
      const bool sound = code == 0 && (asked || row.ends_with(".layout"));
      unsound += sound ? 0 : 1;
      std::printf("== SOUND %s: %s\n", row.c_str(), sound ? "ok" : (code != 0) ? "red without a fault" : "never asked");
      std::fflush(stdout);
    }
    return (unsound == 0) ? 0 : 1;
  }
  if (const int code = parts(); code != 0) return code;

  for (const bool control : {false, true}) {
    const auto with = [&](const wchar_t* signal) {
      std::vector<std::wstring> defines = {signal};
      if (control) defines.emplace_back(L"NRD_FRONT_DISTANCE_Z");
      return defines;
    };
    const Result ambient = run(with(L"NRD_FRONT_AMBIENT"), ambient_inputs, Signal::AMBIENT, true);
    const Result bounce_result = run(with(L"NRD_FRONT_BOUNCE"), bounce_inputs, Signal::COLOUR, true);
    CHECK(ambient.ran && bounce_result.ran);
    const uint32_t ambient_wrong = wrong_texels(ambient, false);
    const uint32_t bounce_wrong = wrong_texels(bounce_result, true);
    std::printf("%s: AMBIENT view z wrong at %u of %u texels, BOUNCE view z / hit distance wrong at %u (bottom-left view z %.4f, %.4f)\n",
                control ? "CONTROL (-D NRD_FRONT_DISTANCE_Z)" : "X19", ambient_wrong, WIDTH * HEIGHT, bounce_wrong, ambient.view_z[corner],
                bounce_result.view_z[corner]);
    if (control) {
      if (ambient_wrong == 0 || bounce_wrong == 0) {
        std::printf("FAIL: the control passed (the checks cannot see the camera distance)\n");
        ++failures;
      }
    } else if (ambient_wrong != 0 || bounce_wrong != 0) {
      std::printf("FAIL: view z is not the view's z\n");
      ++failures;
    }
  }
  if (!run({L"NRD_FRONT_SUN"}, {}, Signal::COLOUR, false).ran) {
    std::printf("FAIL: NRD_FRONT_SUN does not compile\n");
    ++failures;
  }

  // 4: share 1 and share 0 in blocks of 8 x 8, an occlusion of its own at every pixel.
  std::vector<std::array<float, 4>> reflected(WIDTH * HEIGHT);
  std::vector<float> open(WIDTH * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      const size_t index = (size_t{y} * WIDTH) + x;
      reflected[index] = {0.5f, 0.5f, 0.5f, (((x / 8) + (y / 8)) % 2 == 0) ? 1.f : 0.f};
      open[index] = static_cast<float>((index * 7919u) % 65536u) / 65535.f;
    }
  }
  std::vector<std::array<float, 4>> guide_normal(WIDTH * HEIGHT, {0.f, 1.f, 0.f, 0.f});
  std::vector<float> guide_rough(WIDTH * HEIGHT, 0.5f);
  ComPtr<ID3D12Resource> reflection_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ComPtr<ID3D12Resource> open_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  ComPtr<ID3D12Resource> guide_normal_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ComPtr<ID3D12Resource> guide_rough_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  CHECK(copy(reflection_texture.Get(), reflected.data(), 16, true) && copy(open_texture.Get(), open.data(), 4, true)
        && copy(guide_normal_texture.Get(), guide_normal.data(), 16, true) && copy(guide_rough_texture.Get(), guide_rough.data(), 4, true));
  CHECK(execute());
  const std::map<std::string, ID3D12Resource*> reflect_inputs = {
      {"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"reflection", reflection_texture.Get()}, {"specular_open", open_texture.Get()},
      {"guide_normals", guide_normal_texture.Get()}, {"guide_roughness", guide_rough_texture.Get()}};
  std::vector<float> occlusion_view_z;  // the environment's REFLECT_OCCLUSION front: part 5's input
  // R-2322 Y14: NRD_FRONT_REFLECT's own input says which pixels it leaves out: ReflectPixel's hit distance -1 where no rays
  // were traced (with the environment alone; else a distance, 10 m here). It reads no `reflection` (u20): its inputs leave
  // that out, and a pass that bound it would not run.
  ComPtr<ID3D12Resource> signal_input_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  std::map<std::string, ID3D12Resource*> light_inputs = reflect_inputs;
  light_inputs.erase("reflection");
  light_inputs["signal"] = signal_input_texture.Get();
  for (const auto& [path_flags, nrd_rays] : {std::pair{PATH_REFLECT_ENVIRONMENT, true}, std::pair{PATH_REFLECT_ENVIRONMENT, false}, std::pair{0u, true}}) {
    std::vector<std::array<float, 4>> signal_input(WIDTH * HEIGHT);
    for (size_t index = 0; index < signal_input.size(); ++index) {
      const float share = reflected[index][3];
      signal_input[index] = {0.5f * share, 0.5f * share, 0.5f * share, (path_flags != 0u && share <= 0.f) ? -1.f : 10.f};
    }
    CHECK(copy(signal_input_texture.Get(), signal_input.data(), 16, true));
    CHECK(execute());
    const Result light = run({L"NRD_FRONT_REFLECT"}, light_inputs, Signal::COLOUR, true, path_flags);
    trace_flags = nrd_rays ? NRD_AMBIENT : 0u;
    const Result occlusion = run({L"NRD_FRONT_REFLECT_OCCLUSION"}, reflect_inputs, Signal::OCCLUSION, true, path_flags);
    trace_flags = 0u;
    CHECK(light.ran && occlusion.ran);
    if (path_flags != 0u) occlusion_view_z = occlusion.view_z;
    uint32_t light_wrong = 0;
    uint32_t light_before = 0;
    uint32_t occlusion_wrong = 0;
    for (size_t index = 0; index < positions.size(); ++index) {
      const bool surface = positions[index][3] > 0.f;
      const bool whole = reflected[index][3] > 0.f;
      const auto off = [&](float found, bool held) { return std::abs(found - (held ? view_z[index] : SKY_VIEW_Z)) > 2e-5f * (held ? view_z[index] : SKY_VIEW_Z); };
      light_wrong += off(light.view_z[index], surface && whole) ? 1u : 0u;
      light_before += off(light.view_z[index], surface) ? 1u : 0u;
      const bool held = surface && !whole;
      const float of_a_ray = nrd_rays ? 2.f * open[index] : ((open[index] >= 1.f) ? 2.f : 2.f * open[index] / (open[index] + 1.f));
      occlusion_wrong += (off(occlusion.view_z[index], held) || std::abs(half_of(occlusion.occlusion[index]) - (held ? of_a_ray : 0.f)) > 1e-3f) ? 1u : 0u;
    }
    std::printf("%s, %s rays: REFLECT wrong at %u texels (every surface its own: %u), REFLECT_OCCLUSION wrong at %u\n",
                (path_flags != 0u) ? "the game's environment" : "CONTROL (no environment)", nrd_rays ? "NRD's" : "AMD's", light_wrong, light_before, occlusion_wrong);
    if ((path_flags != 0u) ? (light_wrong != 0 || occlusion_wrong != 0) : (light_wrong == 0 || light_before != 0)) {
      std::printf("FAIL: %s\n", (path_flags != 0u) ? "a pixel is not in its own signal alone" : "the control passed, or the pass without the environment changed");
      ++failures;
    }
  }

  // 5: NRD_FINISH_REFLECT_OCCLUSION (rt_nrd_finish.hlsl) over part 4's occlusion front: half of REBLUR's x (a value of its own, 0 to 2, at
  // every pixel) where the front held the pixel, 1 where it left it out (the rays' light, the sky); every pixel written over
  // what stood there (0.25). CONTROL: that everywhere must fail (the left-out pixels told apart).
  std::vector<uint16_t> denoised(WIDTH * HEIGHT);
  for (size_t index = 0; index < denoised.size(); ++index) denoised[index] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>((index * 104729u) % 65536u) / 32767.5f);
  std::vector<uint16_t> before(WIDTH * HEIGHT, 0x3400);  // halves of 0.25
  ComPtr<ID3D12Resource> finish_view_z = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  ComPtr<ID3D12Resource> denoised_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
  ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
  for (const bool saturated : {false, true}) {
    CHECK(copy(finish_view_z.Get(), occlusion_view_z.data(), 4, true) && copy(denoised_texture.Get(), denoised.data(), 2, true)
          && copy(written_texture.Get(), before.data(), 2, true));
    CHECK(execute());
    std::vector<std::wstring> finish = {L"NRD_FINISH_REFLECT_OCCLUSION"};
    if (saturated) finish.emplace_back(L"NRD_AO_SATURATE");
    CHECK(run(finish, {{"denoised", denoised_texture.Get()}, {"view_z", finish_view_z.Get()}, {"written", written_texture.Get()}}, Signal::OCCLUSION, true, 0u,
              L"rt_nrd_finish.hlsl")
              .ran);
    std::vector<uint16_t> written(WIDTH * HEIGHT);
    CHECK(copy(written_texture.Get(), written.data(), 2, false));
    uint32_t left_out = 0;
    uint32_t finish_wrong = 0;
    uint32_t control_wrong = 0;  // against REBLUR's everywhere
    for (size_t index = 0; index < written.size(); ++index) {
      const float found = DirectX::PackedVector::XMConvertHalfToFloat(written[index]);
      const float reblur = std::min(half_of(denoised[index]) * (saturated ? 1.f : 0.5f), 1.f);
      const bool out = occlusion_view_z[index] >= SKY_VIEW_Z;
      left_out += out ? 1u : 0u;
      finish_wrong += (std::abs(found - (out ? 1.f : reblur)) > 1e-3f) ? 1u : 0u;
      control_wrong += (std::abs(found - reblur) > 1e-3f) ? 1u : 0u;
    }
    std::printf("NRD_FINISH_REFLECT_OCCLUSION%s: wrong at %u of %u texels (%u left out by the front: 1 there); CONTROL REBLUR's everywhere: wrong at %u\n",
                saturated ? " (NRD_AO_SATURATE)" : "", finish_wrong, WIDTH * HEIGHT, left_out, control_wrong);
    if (finish_wrong != 0 || left_out == 0 || left_out == WIDTH * HEIGHT || control_wrong == 0) {
      std::printf("FAIL: the finish's two cases\n");
      ++failures;
    }
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return (failures == 0) ? 0 : 1;
}
