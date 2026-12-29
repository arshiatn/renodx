// The HUD's own opacity as DLSS Frame Generation's UI alpha (R-2402), through NGX itself: D3D12, 3840 x 2160, HDR10, 2x, no window and no
// Streamline. A textured wall slides behind a panel of 1200 x 600 that stands still; ten frames, the last generated one against the exact
// middle one inside the panel [NV: DLSS-FG Programming Guide, chapters 5 and 6; nvsdk_ngx_defs_dlssg.h, UserInterfaceRecompositionEnabled].
// Arms: `mask`, the helper's fg_ui.cs_6_0.hlsl as before (how far the picture is from the HUD-less one); `layer`, the same shader with the
// HUD's own opacity. Blended in the PQ signal, and as the game does it (the frame's gamma 2.2, then PQ).
// Bars, written before any run (E0: the same area's error with no panel at all; signal: parts of the PQ range):
// T3a brown 30 % in the signal: layer - E0 at most .5 x (mask - E0). As the game: layer at most 4.9 ten-bit steps, what NVIDIA's formula
//     leaves there with the gamma's opacity in a PQ picture (3.9, the panel's layer of the newer frame laid still) and 1 for rounding.
// T3b black 80 % in the signal: at most .5 x.
// T3d solid, both blends: layer at most the mask's + 1 ten-bit step.
// T3e planted: the opacity turned round, and none, each fail T3d; none fails T3a as the game, too.
// Until 12-29 T3a as the game asked for .5 x and T3c, black 50 % as the game, for .75 x of the mask's error. Both were worked out with a mask
// that stands still; DLSS-G moves that picture itself and is 10 times nearer. The shipped default is asked there instead: T4f and T4g.
// Every frame a bar judges must be a generated one: where DLSS-G does not interpolate it copies the frame it got
// [NV: the same guide, NVSDK_NGX_DLSSG_Parameter_OutputDisableInterpolation: the first byte is 0]. The byte is set to 255 before each frame.
// S1 the test's own wiring: the motion turned round gives at least 3 x E0.
// Reported: black 50 % and 80 % as the game, white 10 %, every arm once more (the answers are not the same bits twice); as the game, the opacity that
// holds in the PQ signal (hud.hlsl OpacityInSignal; no add-on code makes it); nothing moves, over a scene around .05 and 1 nit: how far the
// generated frame is from the frame, with no panel at all, too. No bar there (T3f until 12-27): a standing frame comes back with any
// opacity [NV: ProgrammingGuideDLSS_G.md, Final = UI + (1 - alpha) x HUD-less]; black 80 % with it turned round, or none, is as near.
// T3a or T3b missed: no tuning; colour + alpha (NVIDIA's pUI) is then an open question again.
// With `text` (its own run, T3a to T3g left out): still text and icons ON the panel (hud.hlsl Coverage), blended as the game does it and
// shown by the add-on's HDR10 output with BT.2020, over a wall with another start, at 12, 24 and 40 pixels a frame. Arms: the mask; the two
// choices of See-Through Panels, each by the add-on's own pass from the float picture and through fg_ui.cs_6_0.hlsl as in the helper:
// NVIDIA (fg_hud_alpha.cs_5_0.hlsl) and matched (fg_hud_alpha_shown.cs_5_0.hlsl). A cell is one panel, speed, text colour and stroke. Four
// generated frames together, every channel a value of its own, in ten-bit steps; letters: pixels a stroke covers whole, edges: in part,
// beside: within 8 pixels of either, rest: the field's other pixels.
// Bars, written before any run (T4a to T4c: review of 12-27; T4d in the words of that day's ruling, T4e and T4f before the passes' first run):
// T4a letters, and edges, each: matched's mean at most the mask's + 1 step, its 99.9 % value not above the mask's.
// T4b beside: matched - bare at most .5 x (mask - bare); bare: the same pixels with no HUD at all.
// T4c matched's mean is under the mask's by more than 1 step in at least one part of one cell; if not there is nothing to gain.
// T4d planted: matched's letters moved by 1 pixel, held against T4a's two limits with matched's own unmoved letters in the mask's place, fail
//     in every cell.
// T4e planted, through DLSS-G: the panel's number under its text too: the letters' mean is more than 1 step above matched's in every cell.
// T4f black 50 % without text: matched - bare at most .5 x (mask - bare); planted: NVIDIA's choice is further off than the mask there, as
//     the setting's tooltip says.   S1 at every speed.
// T4g brown 30 % without text: matched no further off than the mask.
// Reported: the rest, NVIDIA's choice everywhere, blue 60 % and red 60 % without text (one number can't serve three channels there: matched
// was .4 and 1.3 steps worse than the mask at 12 pixels a frame on 12-27). The crop (fg_hud_crop.bin): black 50 %, every speed; truth, mask,
// NVIDIA, matched.
// fg_hud.exe <repository> <folder of nvngx_dlssg.dll> [text]: exit 0 PASS, 1 FAIL, 16 NGX did not make the feature (its code is said).
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_dlssg.h>

#include "../../src/games/twattila/shared.h"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_file_includes.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int FRAMES = 10;
constexpr int NOT_RUN = 16;
constexpr float FOCAL = 2.f;
constexpr UINT READ = 3;     // t0 - t2
constexpr UINT WRITTEN = 7;  // u0 - u6
constexpr std::array<UINT, 4> PANEL = {1200, 700, 2400, 1300};  // left, top, right, bottom
constexpr int TEXT_FRAMES = 4;  // the last ones, judged together
constexpr UINT FIELD = 300;     // hud.hlsl Coverage's
constexpr float TEXT_START = 1.1f;  // the wall's with text (SceneConstants::seed)
constexpr std::array<UINT, 4> CROP = {1390, 725, 160, 120};  // left, top, width, height: white letters of 2 and of 3 pixels

#define REQUIRE(x)                                     \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("SETUP FAIL %d: %s\n", __LINE__, #x); \
      std::exit(2);                                    \
    }                                                  \
  } while (false)

// tw_fg_pictures/scene.hlsl's.
struct SceneConstants {
  float size[2] = {WIDTH, HEIGHT};
  float render[2] = {WIDTH, HEIGHT};
  float time = 0.f;
  float bent = 0.f;
  float seed = 0.f;
  float flat_grey = 0.f;
  float wall_step[2] = {-12.f, 0.f};
  float box_step[2] = {0.f, 0.f};
  float box_start[2] = {3200.f, 300.f};  // beside the panel
  float box_half[2] = {200.f, 150.f};
  float marker[2] = {-1000.f, -1000.f};
  float motion_scale = 1.f;
  float depth_turned = 0.f;
};
static_assert(sizeof(SceneConstants) == 80);

// hud.hlsl's.
struct PanelConstants {
  std::array<float, 4> colour = {};
  std::array<float, 4> area = {PANEL[0], PANEL[1], PANEL[2], PANEL[3]};
  float level = 0.5f;
  uint32_t as_game = 0;
  uint32_t planted = 0;
  uint32_t text = 0;
};

struct MaskConstants {
  uint32_t size[2] = {WIDTH, HEIGHT};
  float threshold = 2.5f / 1023.f;  // fg_d3d12.hpp's
  uint32_t debug = 0;
  uint32_t pq = 1;
  uint32_t layer = 0;
  uint32_t fill[2] = {};
};

enum class Arm : uint32_t { MASK, LAYER, TURNED, NONE, SIGNAL, PANEL_ALONE };

struct Cell {
  std::array<float, 4> colour = {};
  bool as_game = false;
  Arm arm = Arm::MASK;
  float level = 0.5f;
  bool still = false;
  float motion_scale = 1.f;
  float speed = 12.f;   // the wall's, pixels a frame
  bool shown = false;   // as the game, through the add-on's output; LAYER and SIGNAL are then See-Through Panels' two choices
  bool text = false;
};

using Picture = std::vector<uint32_t>;  // R10G10B10A2

struct Answer {
  double middle = 0.;    // the mean difference to the exact middle picture inside the panel, parts of the signal
  uint32_t largest = 0;  // the largest to the frame itself, ten-bit steps
  size_t over_two = 0;   // channels of the panel more than two steps from it
  bool generated = false;  // DLSS-G says so
};

// The last TEXT_FRAMES generated frames and the exact middles they stand for.
struct Take {
  std::vector<Picture> middles;
  std::vector<Picture> generated;
  bool all_generated = false;
};

enum Part : size_t { LETTERS, EDGES, BESIDE, REST, PARTS };
constexpr size_t FIELDS = 8;  // four strokes in white, four in black

// The differences of one part of one field, ten-bit steps.
struct Differences {
  std::array<uint64_t, 1024> counts = {};

  [[nodiscard]] uint64_t Count() const { return std::accumulate(counts.begin(), counts.end(), uint64_t{0}); }
  [[nodiscard]] double Mean() const {
    double sum = 0.;
    for (size_t steps = 0; steps < counts.size(); ++steps) {
      sum += static_cast<double>(counts[steps]) * static_cast<double>(steps);
    }
    return sum / static_cast<double>(Count());
  }
  // The smallest difference that at least 99.9 % do not go over.
  [[nodiscard]] uint32_t High() const {
    const uint64_t count = Count();
    uint64_t under = 0;
    uint32_t steps = 0;
    while (((under += counts[steps]) * 1000) < count * 999) {
      ++steps;
    }
    return steps;
  }
};
using Areas = std::vector<std::array<Differences, PARTS>>;  // a field each

ComPtr<ID3D12Resource> Committed(ID3D12Device* device, D3D12_HEAP_TYPE heap, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state) {
  const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
  ComPtr<ID3D12Resource> resource;
  REQUIRE(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource))));
  return resource;
}

D3D12_RESOURCE_DESC BufferDesc(UINT64 bytes) {
  return {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
          .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
}

}  // namespace

int main(int argc, char** argv) {
  const bool text_cells = argc == 4 && std::strcmp(argv[3], "text") == 0;
  REQUIRE(argc == 3 || text_cells);
  const std::filesystem::path root = argv[1];
  const std::wstring runtime = std::filesystem::path(argv[2]).wstring();
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter);
  constexpr D3D12_COMMAND_QUEUE_DESC QUEUE_DESC = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  REQUIRE(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  REQUIRE(SUCCEEDED(device->CreateCommandQueue(&QUEUE_DESC, IID_PPV_ARGS(&queue))));
  REQUIRE(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  REQUIRE(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  REQUIRE(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  UINT64 fence_value = 0;
  // The list's work done, the list open again.
  const auto finish = [&] {
    REQUIRE(SUCCEEDED(list->Close()));
    ID3D12CommandList* const lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    REQUIRE(SUCCEEDED(queue->Signal(fence.Get(), ++fence_value)));
    REQUIRE(SUCCEEDED(fence->SetEventOnCompletion(fence_value, nullptr)));
    REQUIRE(SUCCEEDED(device->GetDeviceRemovedReason()));
    REQUIRE(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)));
  };

  // The passes: b0, b1, a table of t0 - t2 and u0 - u6, the add-on's constants.
  const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = READ},
                                                        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = WRITTEN, .OffsetInDescriptorsFromTableStart = READ}}};
  std::array<D3D12_ROOT_PARAMETER, 4> parameters = {};
  parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 0}};
  parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 1}};
  parameters[2] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
  parameters[3] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 13}};
  const D3D12_ROOT_SIGNATURE_DESC signature_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> signature_code, errors;
  ComPtr<ID3D12RootSignature> signature;
  REQUIRE(SUCCEEDED(D3D12SerializeRootSignature(&signature_desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature_code, &errors)));
  REQUIRE(SUCCEEDED(device->CreateRootSignature(0, signature_code->GetBufferPointer(), signature_code->GetBufferSize(), IID_PPV_ARGS(&signature))));
  const auto pipeline = [&](const char* path, const char* entry, const char* before = "") {
    const auto code = tw_test::CompileFile(root / path, entry, "cs_5_0", before);
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = signature.Get(), .CS = {code->GetBufferPointer(), code->GetBufferSize()}};
    ComPtr<ID3D12PipelineState> made;
    REQUIRE(SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&made))));
    return made;
  };
  constexpr const char* HUD = "test/tw_fg_hud/hud.hlsl";
  const auto hud_pass = pipeline(HUD, "Hud");
  const auto guides_pass = pipeline(HUD, "Guides");
  // Shader Model 6's select.
  const auto mask_pass = pipeline("src/games/twattila/dlaa_helper/fg_ui.cs_6_0.hlsl", "main", "#define select(condition, a, b) ((condition) ? (a) : (b))\n");
  const auto nvidia_pass = pipeline("src/games/twattila/fg_hud_alpha.cs_5_0.hlsl", "main");
  const auto matched_pass = pipeline("src/games/twattila/fg_hud_alpha_shown.cs_5_0.hlsl", "main");

  // The textures, all written by the passes or by NGX. State: UNORDERED_ACCESS between the frames.
  enum : size_t { FRAME, HUDLESS, OPACITY, UI, DEPTH, MOTION, GENERATED, GAME_PICTURE, TEXTURES };
  constexpr std::array<DXGI_FORMAT, TEXTURES> FORMATS = {DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM,
                                                         DXGI_FORMAT_R32_FLOAT,         DXGI_FORMAT_R16G16_FLOAT,      DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT};
  std::array<ComPtr<ID3D12Resource>, TEXTURES> textures;
  for (size_t index = 0; index < TEXTURES; ++index) {
    textures[index] = Committed(device.Get(), D3D12_HEAP_TYPE_DEFAULT,
                                {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = WIDTH, .Height = HEIGHT, .DepthOrArraySize = 1, .MipLevels = 1, .Format = FORMATS[index],
                                 .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS},
                                D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  }
  const auto move = [&](const std::vector<size_t>& which, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (const size_t index : which) {
      barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                          .Transition = {.pResource = textures[index].Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}});
    }
    list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
  };
  constexpr D3D12_RESOURCE_STATES WRITE = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  constexpr D3D12_RESOURCE_STATES NGX_READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

  constexpr UINT PASSES = 4;  // a frame
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = PASSES * (READ + WRITTEN), .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> heap;
  REQUIRE(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
  const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  constexpr UINT CONSTANT_BYTES = 256;
  constexpr UINT64 ADDON_CONSTANTS = UINT64{PASSES} * 2 * CONSTANT_BYTES;
  constexpr UINT64 ADDON_CONSTANT_BYTES = (sizeof(ShaderInjectData) + CONSTANT_BYTES - 1) / CONSTANT_BYTES * CONSTANT_BYTES;
  const auto constants = Committed(device.Get(), D3D12_HEAP_TYPE_UPLOAD, BufferDesc(ADDON_CONSTANTS + ADDON_CONSTANT_BYTES), D3D12_RESOURCE_STATE_GENERIC_READ);
  uint8_t* constant_bytes = nullptr;
  REQUIRE(SUCCEEDED(constants->Map(0, nullptr, reinterpret_cast<void**>(&constant_bytes))));
  // hud.hlsl Output's HDR10 chain.
  const ShaderInjectData addon_constants = {.peak_white_nits = 1000.f, .diffuse_white_nits = 203.f, .graphics_white_nits = 203.f, .gamma_correction = 1.f,
                                            .swap_chain_encoding = 0.f, .hdr = 1.f};
  std::memcpy(constant_bytes + ADDON_CONSTANTS, &addon_constants, sizeof(addon_constants));
  // Pass `slot` of the frame: `read` at t0 on, `written` at u0 on (TEXTURES: none there).
  const auto dispatch = [&](UINT slot, ID3D12PipelineState* pass, const void* first, size_t first_bytes, const PanelConstants& second, const std::vector<size_t>& read,
                            const std::vector<size_t>& written) {
    const UINT64 place = UINT64{slot} * 2 * CONSTANT_BYTES;
    std::memcpy(constant_bytes + place, first, first_bytes);
    std::memcpy(constant_bytes + place + CONSTANT_BYTES, &second, sizeof(second));
    const D3D12_CPU_DESCRIPTOR_HANDLE cpu = heap->GetCPUDescriptorHandleForHeapStart();
    const UINT table = slot * (READ + WRITTEN);
    for (UINT index = 0; index < READ + WRITTEN; ++index) {
      const bool reads = index < READ;
      const auto& textures_of = (reads ? read : written);
      const size_t at = (reads ? index : index - READ);
      const size_t which = (at < textures_of.size() ? textures_of[at] : static_cast<size_t>(TEXTURES));
      const DXGI_FORMAT format = (which == TEXTURES ? DXGI_FORMAT_R8G8B8A8_UNORM : FORMATS[which]);
      ID3D12Resource* const resource = (which == TEXTURES ? nullptr : textures[which].Get());
      const D3D12_CPU_DESCRIPTOR_HANDLE handle = {cpu.ptr + (SIZE_T{table + index} * step)};
      if (reads) {
        const D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
        device->CreateShaderResourceView(resource, &desc, handle);
      } else {
        const D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
        device->CreateUnorderedAccessView(resource, nullptr, &desc, handle);
      }
    }
    ID3D12DescriptorHeap* const heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(signature.Get());
    list->SetPipelineState(pass);
    list->SetComputeRootConstantBufferView(0, constants->GetGPUVirtualAddress() + place);
    list->SetComputeRootConstantBufferView(1, constants->GetGPUVirtualAddress() + place + CONSTANT_BYTES);
    list->SetComputeRootConstantBufferView(3, constants->GetGPUVirtualAddress() + ADDON_CONSTANTS);
    list->SetComputeRootDescriptorTable(2, {heap->GetGPUDescriptorHandleForHeapStart().ptr + (UINT64{table} * step)});
    list->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  };
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
  UINT64 read_bytes = 0;
  const D3D12_RESOURCE_DESC picture_desc = textures[FRAME]->GetDesc();
  device->GetCopyableFootprints(&picture_desc, 0, 1, 0, &footprint, nullptr, nullptr, &read_bytes);
  const auto readback = Committed(device.Get(), D3D12_HEAP_TYPE_READBACK, BufferDesc(read_bytes), D3D12_RESOURCE_STATE_COPY_DEST);
  // A picture in UNORDERED_ACCESS; the list's work before it is done here too.
  const auto read_picture = [&](size_t which) {
    move({which}, WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = textures[which].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    move({which}, D3D12_RESOURCE_STATE_COPY_SOURCE, WRITE);
    finish();
    const uint8_t* bytes = nullptr;
    REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&bytes)))));
    Picture picture(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(picture.data() + (size_t{y} * WIDTH), bytes + (size_t{y} * footprint.Footprint.RowPitch), WIDTH * sizeof(uint32_t));
    }
    readback->Unmap(0, nullptr);
    return picture;
  };

  // DLSS-G's word for each frame, whether it did not interpolate; as a D3D12 buffer in COMMON between the lists.
  constexpr UINT64 FLAG_BYTES = 256;
  constexpr uint8_t NOT_WRITTEN = 255;
  D3D12_RESOURCE_DESC flag_desc = BufferDesc(FLAG_BYTES);
  const auto unset_flag = Committed(device.Get(), D3D12_HEAP_TYPE_UPLOAD, flag_desc, D3D12_RESOURCE_STATE_GENERIC_READ);
  const auto read_flag = Committed(device.Get(), D3D12_HEAP_TYPE_READBACK, flag_desc, D3D12_RESOURCE_STATE_COPY_DEST);
  flag_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  const auto flag = Committed(device.Get(), D3D12_HEAP_TYPE_DEFAULT, flag_desc, D3D12_RESOURCE_STATE_COMMON);
  uint8_t* unset_bytes = nullptr;
  REQUIRE(SUCCEEDED(unset_flag->Map(0, nullptr, reinterpret_cast<void**>(&unset_bytes))));
  std::memset(unset_bytes, NOT_WRITTEN, FLAG_BYTES);
  unset_flag->Unmap(0, nullptr);
  const auto move_flag = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = flag.Get(), .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  };

  // NGX.
  const wchar_t* const paths[] = {runtime.c_str()};
  const NVSDK_NGX_FeatureCommonInfo common_info = {.PathListInfo = {.Path = paths, .Length = 1}};
  const NVSDK_NGX_Result started = NVSDK_NGX_D3D12_Init_with_ProjectID("7d0f2a54-1f0b-4c4e-9a53-1c6a0d6b2402", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", L".", device.Get(), &common_info);
  NVSDK_NGX_Parameter* ngx = nullptr;
  if (NVSDK_NGX_FAILED(started) || NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&ngx))) {
    std::printf("NOT RUN: NGX did not start: 0x%08X\n", static_cast<uint32_t>(started));
    return NOT_RUN;
  }
  int available = 0;
  int found = 0;
  ngx->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
  ngx->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &found);
  NVSDK_NGX_Parameter_SetUI(ngx, NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, 1);
  NVSDK_NGX_DLSSG_Create_Params create = {.Width = WIDTH, .Height = HEIGHT, .NativeBackbufferFormat = DXGI_FORMAT_R10G10B10A2_UNORM, .RenderWidth = WIDTH, .RenderHeight = HEIGHT};
  NVSDK_NGX_Handle* feature = nullptr;
  const NVSDK_NGX_Result created = NGX_D3D12_CREATE_DLSSG(list.Get(), 1, 1, &feature, ngx, &create);
  if (NVSDK_NGX_FAILED(created) || feature == nullptr) {
    std::printf("NOT RUN: NGX made no frame generation here: 0x%08X (available %d, 0x%08X)\n", static_cast<uint32_t>(created), available, static_cast<uint32_t>(found));
    return NOT_RUN;
  }
  finish();

  // The camera stands still and looks along z; all motion is in the motion texture.
  NVSDK_NGX_DLSSG_Opt_Eval_Params view = {};
  const auto set = [](float (&matrix)[4][4], const std::array<float, 16>& values) { std::memcpy(matrix, values.data(), sizeof(matrix)); };
  constexpr std::array<float, 16> IDENTITY = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  constexpr float FAR_PLANE = 2000.f;
  constexpr float DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - 1.f);  // near 1 (scene.hlsl Guides)
  set(view.cameraViewToClip, {FOCAL * 0.5625f, 0, 0, 0, 0, FOCAL, 0, 0, 0, 0, DEPTH_SCALE, 1, 0, 0, -DEPTH_SCALE, 0});
  set(view.clipToCameraView, {1.f / (FOCAL * 0.5625f), 0, 0, 0, 0, 1.f / FOCAL, 0, 0, 0, 0, 0, -1.f / DEPTH_SCALE, 0, 0, 1, 1});
  set(view.clipToLensClip, IDENTITY);
  set(view.clipToPrevClip, IDENTITY);
  set(view.prevClipToClip, IDENTITY);
  view.mvecScale[0] = view.mvecScale[1] = 1.f;  // pixels
  view.cameraUp[1] = view.cameraRight[0] = view.cameraFwd[2] = 1.f;
  view.cameraNear = 1.f;
  view.cameraFar = FAR_PLANE;
  view.cameraFOV = 2.f * std::atan(1.f / FOCAL);
  view.cameraAspectRatio = 16.f / 9.f;
  view.colorBuffersHDR = true;
  view.cameraMotionIncluded = true;
  view.motionVectorsInvalidValue = FLT_MAX;

  bool flags_said = false;
  const auto run = [&](const Cell& cell, Take* take = nullptr) {
    SceneConstants scene = {.seed = (cell.shown ? TEXT_START : 0.f), .motion_scale = (cell.still ? 0.f : cell.motion_scale)};
    scene.wall_step[0] = (cell.still ? 0.f : -cell.speed);
    const uint32_t planted_opacity = [&] {
      switch (cell.arm) {
        case Arm::TURNED:      return 1u;
        case Arm::NONE:        return 2u;
        case Arm::SIGNAL:      return 3u;
        case Arm::PANEL_ALONE: return 4u;
        default:               return 0u;
      }
    }();
    const PanelConstants panel = {.colour = cell.colour, .level = cell.level, .as_game = (cell.shown ? 2u : (cell.as_game ? 1u : 0u)), .planted = planted_opacity,
                                  .text = (cell.text ? 1u : 0u)};
    // The frame and what goes with it at `time`; its picture is left in UNORDERED_ACCESS.
    const auto draw = [&](float time) {
      scene.time = time;
      dispatch(0, hud_pass.Get(), &scene, sizeof(scene), panel, {}, {FRAME, TEXTURES, TEXTURES, TEXTURES, HUDLESS, OPACITY, GAME_PICTURE});
    };
    // The exact middle before each judged frame.
    const int first_judged = FRAMES - (take != nullptr ? TEXT_FRAMES : 1);
    std::vector<Picture> middles;
    std::vector<Picture> generated_frames;
    for (int frame = first_judged; frame < FRAMES; ++frame) {
      draw(static_cast<float>(frame) - 0.5f);
      middles.push_back(read_picture(FRAME));
    }
    std::array<uint8_t, FRAMES> not_interpolated = {};
    for (int frame = 0; frame < FRAMES; ++frame) {
      draw(static_cast<float>(frame));
      dispatch(1, guides_pass.Get(), &scene, sizeof(scene), panel, {}, {TEXTURES, DEPTH, MOTION});
      const bool planted = panel.planted != 0u && !cell.shown;
      if (cell.shown && cell.arm != Arm::MASK) {
        const auto& pass = (cell.arm == Arm::LAYER ? nvidia_pass : matched_pass);
        move({GAME_PICTURE, HUDLESS}, WRITE, NGX_READ);
        dispatch(3, pass.Get(), &scene, sizeof(scene), panel, {GAME_PICTURE, HUDLESS}, {OPACITY});
        move({GAME_PICTURE, HUDLESS}, NGX_READ, WRITE);
      }
      move({FRAME, HUDLESS, OPACITY, DEPTH, MOTION}, WRITE, NGX_READ);
      if (!planted) {
        const MaskConstants mask = {.layer = (cell.arm != Arm::MASK ? 1u : 0u)};
        dispatch(2, mask_pass.Get(), &mask, sizeof(mask), panel, {FRAME, HUDLESS, OPACITY}, {UI});
      }
      move({UI}, WRITE, NGX_READ);
      NVSDK_NGX_D3D12_DLSSG_Eval_Params inputs = {.pBackbuffer = textures[FRAME].Get(), .pDepth = textures[DEPTH].Get(), .pMVecs = textures[MOTION].Get(),
                                                  .pHudless = textures[HUDLESS].Get(), .pUIAlpha = textures[planted ? OPACITY : UI].Get(),
                                                  .pOutputInterpFrame = textures[GENERATED].Get(), .pOutputDisableInterpolation = flag.Get()};
      view.reset = frame == 0;
      list->CopyBufferRegion(flag.Get(), 0, unset_flag.Get(), 0, FLAG_BYTES);
      move_flag(D3D12_RESOURCE_STATE_COPY_DEST, WRITE);
      const NVSDK_NGX_Result evaluated = NGX_D3D12_EVALUATE_DLSSG(list.Get(), feature, ngx, &inputs, &view);
      if (NVSDK_NGX_FAILED(evaluated)) {
        std::printf("SETUP FAIL: DLSS-G did not evaluate: 0x%08X\n", static_cast<uint32_t>(evaluated));
        std::exit(2);
      }
      move({FRAME, HUDLESS, OPACITY, DEPTH, MOTION, UI}, NGX_READ, WRITE);
      move_flag(WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list->CopyBufferRegion(read_flag.Get(), 0, flag.Get(), 0, FLAG_BYTES);
      finish();
      const uint8_t* flag_bytes = nullptr;
      REQUIRE(SUCCEEDED(read_flag->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&flag_bytes)))));
      not_interpolated[frame] = flag_bytes[0];
      read_flag->Unmap(0, nullptr);
      if (frame >= first_judged) generated_frames.push_back(read_picture(GENERATED));
    }
    const Picture& generated = generated_frames.back();
    const Picture& middle = middles.back();
    const Picture shown = read_picture(FRAME);
    Answer answer = {.generated = not_interpolated.back() == 0};
    if (!answer.generated) {
      std::printf("     the next line's frame is not generated: DLSS-G's byte is %u (%u: never written)\n", not_interpolated.back(), NOT_WRITTEN);
    }
    if (!std::exchange(flags_said, true)) {
      std::printf("DLSS-G's byte, frame by frame (the first is after a reset):");
      for (const uint8_t byte : not_interpolated) {
        std::printf(" %u", byte);
      }
      std::printf("\n");
    }
    for (UINT y = PANEL[1]; y < PANEL[3]; ++y) {
      for (UINT x = PANEL[0]; x < PANEL[2]; ++x) {
        const size_t pixel = (size_t{y} * WIDTH) + x;
        for (int shift = 0; shift < 30; shift += 10) {
          const auto channel = [&](const Picture& picture) { return static_cast<int>((picture[pixel] >> shift) & 1023u); };
          answer.middle += std::abs(channel(generated) - channel(middle));
          const auto steps = static_cast<uint32_t>(std::abs(channel(generated) - channel(shown)));
          answer.largest = std::max(answer.largest, steps);
          answer.over_two += (steps > 2u ? 1u : 0u);
        }
      }
    }
    answer.middle /= 3. * 1023. * (PANEL[2] - PANEL[0]) * (PANEL[3] - PANEL[1]);
    if (take != nullptr) {
      take->all_generated = std::all_of(not_interpolated.begin() + first_judged, not_interpolated.end(), [](uint8_t byte) { return byte == 0; });
      take->middles = std::move(middles);
      take->generated = std::move(generated_frames);
    }
    return answer;
  };

  int failures = 0;
  const auto say = [&](const std::string& what, bool ok) {
    std::printf("%s %s\n", (ok ? "ok  " : "FAIL"), what.c_str());
    failures += (ok ? 0 : 1);
  };
  const auto number = [](double value) {
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%.6f", value);
    return std::string(text);
  };
  constexpr std::array<float, 4> BROWN = {0.35f, 0.2f, 0.1f, 0.3f};
  constexpr std::array<float, 4> BLACK_HALF = {0.f, 0.f, 0.f, 0.5f};
  constexpr std::array<float, 4> BLACK_DEEP = {0.f, 0.f, 0.f, 0.8f};
  constexpr std::array<float, 4> SOLID = {0.35f, 0.2f, 0.1f, 1.f};
  constexpr std::array<float, 4> WHITE_THIN = {1.f, 1.f, 1.f, 0.1f};
  const auto end = [&](const char* name) {
    NVSDK_NGX_D3D12_ReleaseFeature(feature);
    NVSDK_NGX_D3D12_DestroyParameters(ngx);
    NVSDK_NGX_D3D12_Shutdown1(device.Get());
    if (failures == 0) {
      std::printf("PASS: %s\n", name);
    } else {
      std::printf("FAILED: %d bars\n", failures);
    }
    return failures == 0 ? 0 : 1;
  };
  if (text_cells) {
    constexpr UINT PANEL_WIDTH = PANEL[2] - PANEL[0];
    constexpr UINT PANEL_HEIGHT = PANEL[3] - PANEL[1];
    // Which part each pixel of the panel belongs to.
    const SceneConstants scene = {};
    const auto cover_pass = pipeline(HUD, "Cover");
    dispatch(0, cover_pass.Get(), &scene, sizeof(scene), {.text = 1}, {}, {FRAME});
    const Picture covered = read_picture(FRAME);
    std::vector<Part> parts(size_t{PANEL_WIDTH} * PANEL_HEIGHT, REST);
    const auto cover = [&](int x, int y) { return covered[(size_t{PANEL[1] + static_cast<UINT>(y)} * WIDTH) + PANEL[0] + static_cast<UINT>(x)] & 1023u; };
    constexpr int REACH = 8;
    for (int y = 0; y < static_cast<int>(PANEL_HEIGHT); ++y) {
      for (int x = 0; x < static_cast<int>(PANEL_WIDTH); ++x) {
        if (cover(x, y) == 0u) continue;
        REQUIRE(x >= REACH && y >= REACH && x + REACH < static_cast<int>(PANEL_WIDTH) && y + REACH < static_cast<int>(PANEL_HEIGHT));
        for (int down = -REACH; down <= REACH; ++down) {
          for (int right = -REACH; right <= REACH; ++right) {
            if ((down * down) + (right * right) > REACH * REACH) continue;
            Part& part = parts[(static_cast<size_t>(y + down) * PANEL_WIDTH) + static_cast<size_t>(x + right)];
            if (cover(x + right, y + down) == 0u) part = BESIDE;
          }
        }
        parts[(static_cast<size_t>(y) * PANEL_WIDTH) + static_cast<size_t>(x)] = (cover(x, y) == 1023u ? LETTERS : EDGES);
      }
    }
    // `moved`: the generated frame's pixels taken that many to the left.
    const auto areas_of = [&](const Take& take, UINT moved = 0) {
      Areas areas(FIELDS);
      for (size_t frame = 0; frame < take.middles.size(); ++frame) {
        for (UINT y = 0; y < PANEL_HEIGHT; ++y) {
          for (UINT x = 0; x < PANEL_WIDTH; ++x) {
            const size_t pixel = (size_t{PANEL[1] + y} * WIDTH) + PANEL[0] + x;
            Differences& differences = areas[(size_t{y / FIELD} * 4) + (x / FIELD)][parts[(size_t{y} * PANEL_WIDTH) + x]];
            for (int shift = 0; shift < 30; shift += 10) {
              ++differences.counts[static_cast<size_t>(std::abs(static_cast<int>((take.generated[frame][pixel - moved] >> shift) & 1023u)
                                                                - static_cast<int>((take.middles[frame][pixel] >> shift) & 1023u)))];
            }
          }
        }
      }
      return areas;
    };
    const auto take_of = [&](const Cell& cell) {
      Take take;
      run(cell, &take);
      return take;
    };
    const auto steps_of = [](const Differences& differences) {
      char words[48] = {};
      std::snprintf(words, sizeof(words), "%.2f / %u", differences.Mean(), differences.High());
      return std::string(words);
    };
    constexpr std::array<const char*, FIELDS> FIELD_NAMES = {"white 2", "white 3", "white 6", "white icon", "black 2", "black 3", "black 6", "black icon"};
    constexpr std::array<const char*, PARTS> PART_NAMES = {"letters", "edges", "beside", "rest"};
    std::ofstream crop("fg_hud_crop.bin", std::ios::binary);
    const auto write_crop = [&](const Picture& picture) {
      for (UINT y = 0; y < CROP[3]; ++y) {
        crop.write(reinterpret_cast<const char*>(picture.data() + (size_t{CROP[1] + y} * WIDTH) + CROP[0]), std::streamsize{CROP[2]} * sizeof(uint32_t));
      }
    };
    double most_gained = 0.;
    std::string most_gained_at = "nowhere";
    std::array<int, PARTS> gained = {};  // cells
    int text_red = 0;
    int beside_red = 0;
    std::printf("mean / 99.9 %% value, ten-bit steps, %d generated frames together\n", TEXT_FRAMES);
    for (const float speed : {12.f, 24.f, 40.f}) {
      const std::string over = ", " + std::to_string(static_cast<int>(speed)) + " pixels a frame";
      Take bare_take;
      const Answer bare_answer = run({.speed = speed, .shown = true}, &bare_take);
      const Areas bare = areas_of(bare_take);
      const Answer turned = run({.motion_scale = -1.f, .speed = speed, .shown = true});
      say("S1 the motion turned round" + over + ": " + number(turned.middle / bare_answer.middle) + " x (3), no HUD " + number(bare_answer.middle),
          bare_take.all_generated && turned.generated && turned.middle >= 3. * bare_answer.middle);
      for (const auto& [name, colour] : {std::pair{"black 50 %", BLACK_HALF}, std::pair{"black 80 %", BLACK_DEEP}, std::pair{"brown 30 %", BROWN}}) {
        bool all_generated = true;
        Areas planted;
        const auto played = [&](Arm arm) {
          const Take take = take_of({.colour = colour, .arm = arm, .speed = speed, .shown = true, .text = true});
          all_generated = all_generated && take.all_generated;
          if (colour == BLACK_HALF && arm == Arm::MASK) write_crop(take.middles.back());
          if (colour == BLACK_HALF && arm != Arm::PANEL_ALONE) write_crop(take.generated.back());
          if (arm == Arm::SIGNAL) planted = areas_of(take, 1);
          return areas_of(take);
        };
        const Areas mask = played(Arm::MASK);
        const Areas nvidia = played(Arm::LAYER);
        const Areas matched = played(Arm::SIGNAL);
        const Areas panel_alone = played(Arm::PANEL_ALONE);
        say(std::string("every judged frame is generated: ") + name + over, all_generated);
        for (size_t field = 0; field < FIELDS; ++field) {
          const std::string where = std::string(name) + over + ", " + FIELD_NAMES[field];
          for (size_t part = 0; part < PARTS; ++part) {
            const Differences& of_mask = mask[field][part];
            const Differences& of_matched = matched[field][part];
            REQUIRE(of_mask.Count() >= 3000);
            const std::string numbers = where + ", " + PART_NAMES[part] + ": mask " + steps_of(of_mask) + ", NVIDIA " + steps_of(nvidia[field][part]) + ", matched "
                                        + steps_of(of_matched) + ", bare " + steps_of(bare[field][part]);
            const double gain = of_mask.Mean() - of_matched.Mean();
            gained[part] += (gain > 1. ? 1 : 0);
            if (gain > most_gained) {
              most_gained = gain;
              most_gained_at = where + ", " + PART_NAMES[part];
            }
            const auto text_holds = [](const Differences& judged, const Differences& limit) { return judged.Mean() <= limit.Mean() + 1. && judged.High() <= limit.High(); };
            if (part == LETTERS || part == EDGES) {
              const bool holds = text_holds(of_matched, of_mask);
              text_red += (holds ? 0 : 1);
              say("T4a " + numbers, holds);
              if (part == LETTERS) {
                const Differences& moved = planted[field][part];
                const Differences& under_text = panel_alone[field][part];
                say("T4d CONTROL " + where + ", matched's letters moved by 1 pixel: " + steps_of(moved), !text_holds(moved, of_matched));
                say("T4e CONTROL " + where + ", letters with the panel's number: " + steps_of(under_text), under_text.Mean() > of_matched.Mean() + 1.);
              }
            } else if (part == BESIDE) {
              const double none = bare[field][part].Mean();
              const bool holds = of_matched.Mean() - none <= 0.5 * (of_mask.Mean() - none);
              beside_red += (holds ? 0 : 1);
              say("T4b " + numbers, holds);
            } else {
              std::printf("     %s\n", numbers.c_str());
            }
          }
        }
      }
      const auto whole_panel = [](const Areas& areas) {
        Differences all;
        for (const auto& field : areas) {
          for (const Differences& part : field) {
            std::transform(all.counts.begin(), all.counts.end(), part.counts.begin(), all.counts.begin(), std::plus<>{});
          }
        }
        return all;
      };
      for (const auto& [name, colour] : {std::pair{"black 50 %", BLACK_HALF}, std::pair{"brown 30 %", BROWN}, std::pair{"blue 60 %", std::array{0.05f, 0.1f, 0.4f, 0.6f}}, std::pair{"red 60 %", std::array{0.5f, 0.05f, 0.05f, 0.6f}}}) {
        bool all_generated = true;
        const auto played = [&](Arm arm) {
          const Take take = take_of({.colour = colour, .arm = arm, .speed = speed, .shown = true});
          all_generated = all_generated && take.all_generated;
          return whole_panel(areas_of(take));
        };
        const Differences mask = played(Arm::MASK);
        const Differences nvidia = played(Arm::LAYER);
        const Differences matched = played(Arm::SIGNAL);
        const Differences none = whole_panel(bare);
        const std::string line = std::string(name) + over + ", no text: mask " + steps_of(mask) + ", NVIDIA " + steps_of(nvidia) + ", matched " + steps_of(matched) + ", bare "
                                 + steps_of(none) + (all_generated ? "" : " (not generated)");
        const auto holds = [&](const Differences& judged, double bar) { return judged.Mean() - none.Mean() <= bar * (mask.Mean() - none.Mean()); };
        if (colour == BLACK_HALF) {
          say("T4f " + line, all_generated && holds(matched, 0.5));
          say(std::string("T4f CONTROL NVIDIA's choice behind ") + name + over + ", no text", all_generated && !holds(nvidia, 1.));
        } else if (colour == BROWN) {
          say("T4g " + line, all_generated && holds(matched, 1.));
        } else {
          std::printf("     %s\n", line.c_str());
        }
      }
    }
    say("T4c the largest gain over the mask: " + number(most_gained) + " steps, " + most_gained_at + "; cells with more than 1: letters " + std::to_string(gained[LETTERS])
            + ", edges " + std::to_string(gained[EDGES]) + ", beside " + std::to_string(gained[BESIDE]) + ", rest " + std::to_string(gained[REST]),
        most_gained > 1.);
    std::printf("ANSWER: T4a red %d of %zu, T4b red %d of %zu\n", text_red, FIELDS * 18, beside_red, FIELDS * 9);
    return end("text on a see-through panel, DLSS-G with See-Through Panels at HDR-Matched");
  }
  const Answer no_panel = run({});
  const double bare = no_panel.middle;
  const Answer turned_motion = run({.motion_scale = -1.f});
  std::printf("E0, no panel: %.6f; the motion turned round: %.6f\n", bare, turned_motion.middle);
  say("S1 the motion turned round: " + number(turned_motion.middle / bare) + " x (3)",
      no_panel.generated && turned_motion.generated && turned_motion.middle >= 3. * bare);
  // The layer's own error against the mask's, each over E0 (`bar`), or in ten-bit steps (`most`); the second time only reported.
  const auto compare = [&](const char* name, const std::array<float, 4>& colour, bool as_game, double bar, double most = 0.) {
    const std::string text = std::string(name) + (as_game ? ", as the game" : ", in the signal");
    for (int time = 0; time < 2; ++time) {
      const Answer mask_answer = run({.colour = colour, .as_game = as_game});
      const Answer layer_answer = run({.colour = colour, .as_game = as_game, .arm = Arm::LAYER});
      const double mask = mask_answer.middle;
      const double layer = layer_answer.middle;
      const std::string numbers = text + ": mask " + number(mask) + ", layer " + number(layer) + ", their part over E0 " + number((layer - bare) / (mask - bare));
      if (bar > 0. && time == 0) {
        say(numbers + " (" + number(bar) + ")", mask_answer.generated && layer_answer.generated && mask > bare && layer - bare <= bar * (mask - bare));
      } else if (most > 0. && time == 0) {
        say(numbers + "; layer " + number(layer * 1023.) + " steps (" + number(most) + ")", layer_answer.generated && layer * 1023. <= most);
      } else {
        std::printf("     %s%s\n", numbers.c_str(), (time == 0 ? "" : ", once more"));
      }
      if (as_game && time == 0) {
        const Answer signal = run({.colour = colour, .as_game = true, .arm = Arm::SIGNAL});
        std::printf("     %s, the opacity that holds in the signal: %.6f, its part over E0 %.6f%s\n", text.c_str(), signal.middle, (signal.middle - bare) / (mask - bare),
                    (signal.generated ? "" : " (not generated)"));
      }
    }
  };
  compare("T3a brown 30 %", BROWN, false, 0.5);
  constexpr double FORMULA_LEAVES = 4.9;  // T3a as the game, ten-bit steps
  compare("T3a brown 30 %", BROWN, true, 0., FORMULA_LEAVES);
  const Answer no_opacity = run({.colour = BROWN, .as_game = true, .arm = Arm::NONE});
  say("T3e CONTROL no opacity, brown 30 %, as the game: " + number(no_opacity.middle * 1023.) + " steps", no_opacity.generated && no_opacity.middle * 1023. > FORMULA_LEAVES);
  compare("T3b black 80 %", BLACK_DEEP, false, 0.5);
  compare("black 50 %", BLACK_HALF, true, 0.);
  compare("black 50 %", BLACK_HALF, false, 0.);
  compare("black 80 %", BLACK_DEEP, true, 0.);
  compare("white 10 %", WHITE_THIN, false, 0.);
  compare("white 10 %", WHITE_THIN, true, 0.);
  for (const bool as_game : {false, true}) {
    const std::string blend = (as_game ? ", as the game" : ", in the signal");
    const Answer mask = run({.colour = SOLID, .as_game = as_game});
    const auto at_most = [&](const Answer& answer) { return answer.middle <= mask.middle + (1. / 1023.); };
    const Answer layer = run({.colour = SOLID, .as_game = as_game, .arm = Arm::LAYER});
    say("T3d solid" + blend + ": mask " + number(mask.middle) + ", layer " + number(layer.middle), mask.generated && layer.generated && at_most(layer));
    const Answer turned = run({.colour = SOLID, .as_game = as_game, .arm = Arm::TURNED});
    say("T3e CONTROL the opacity turned round" + blend + ": " + number(turned.middle), !at_most(turned));
    const Answer none = run({.colour = SOLID, .as_game = as_game, .arm = Arm::NONE});
    say("T3e CONTROL no opacity" + blend + ": " + number(none.middle), !at_most(none));
  }
  // PQ of .05 and 1 nit.
  for (const auto& [level, nits] : {std::pair{0.0461f, ".05 nit"}, std::pair{0.1499f, "1 nit"}}) {
    const Answer bare_still = run({.level = level, .still = true});
    std::printf("     nothing moves, no panel, over %s: at most %u steps from the frame, %zu channels more than 2%s\n", nits, bare_still.largest, bare_still.over_two,
                (bare_still.generated ? "" : " (not generated)"));
    const Answer masked_deep = run({.colour = BLACK_DEEP, .level = level, .still = true});
    for (const auto& [name, arm] : {std::pair{"turned round", Arm::TURNED}, std::pair{"none", Arm::NONE}}) {
      const Answer planted = run({.colour = BLACK_DEEP, .arm = arm, .level = level, .still = true});
      std::printf("     nothing moves, black 80 %%, in the signal, over %s, planted, the opacity %s: at most %u steps from the frame, the mask's %u; channels more than 2: %zu, the mask's %zu\n",
                  nits, name, planted.largest, masked_deep.largest, planted.over_two, masked_deep.over_two);
    }
    for (const auto& [name, colour] : {std::pair{"brown 30 %", BROWN}, std::pair{"black 50 %", BLACK_HALF}, std::pair{"black 80 %", BLACK_DEEP}, std::pair{"solid", SOLID}, std::pair{"white 10 %", WHITE_THIN}}) {
      for (const bool as_game : {false, true}) {
        const Answer layer = run({.colour = colour, .as_game = as_game, .arm = Arm::LAYER, .level = level, .still = true});
        const Answer masked = run({.colour = colour, .as_game = as_game, .level = level, .still = true});
        std::printf("     nothing moves, %s%s, over %s: at most %u steps from the frame, the mask's %u; channels more than 2: %zu, the mask's %zu\n", name,
                    (as_game ? ", as the game" : ", in the signal"), nits, layer.largest, masked.largest, layer.over_two, masked.over_two);
      }
    }
  }
  return end("DLSS-G with the HUD's own opacity");
}
