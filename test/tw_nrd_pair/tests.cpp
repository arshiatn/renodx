// The pair's finishing pass as the helper calls it (R-2412): dlaa_helper/nrd_d3d12.hpp Nrd12 with NVIDIA's own
// REBLUR_DIFFUSE_SPECULAR, Run and FinishPair under D3D12's debug layer (test/tw_nrd_front part 7 runs the shader alone, bound
// by names). A wall 10 m from a still camera, a sky beside it, a rect of 2560 x 1440 in textures of 3840 x 2160; the light one
// colour times a random share of 0 to 2 a pixel, new each frame, packed as rt_nrd_front.hlsl packs it.
// Every list is asked of the debug layer before it goes to the card: with an error said, the test ends there ("FAIL debug").
// Rows (bars set before the first run):
// - run_packed, run_denoised: 8 frames through Run, then FinishPair on Run's list, `denoised` off and on. Off: the packed light
//   within a step of the texture plus 4 half steps of the brightest channel (tw_nrd_front's bar). On: over the wall 64 pixels in
//   from every side, the mean within 5 % of the light without its noise, the root mean square off it at most 0.35 of the packed
//   one's (8 frames put together alone leave 0.35: one frame's light can not pass).
// - motion_kept, history_cleared: the caller's motion, no texel of it 0, through NRD's first use, a frame that goes on and a restart:
//   every texel as it came. The restart still clears the rest: the matte output, filled with 7 before it, is 0 over the rect's sky,
//   which REBLUR never writes.
// - restart_whole: a restart has no history for the motion to find, so with the caller's motion and with none it is one picture: over the wall
//   64 pixels in, the root mean square between the two matte outputs at most 0.2 % of the mean. That output lent to a pass before the last
//   (Reblur_DiffuseSpecular.hpp DIFF_TEMP1) holds light without the last pass too, only not that light.
// - refused_first: Run refuses before it ever went through: nothing of a last Run (its rect) may be asked.
// - refused_both, refused_torches, refused_paths: Run refuses (a view that is not rigid) and FinishPair is called as if nothing
//   had happened (`ran` false, `denoised` on), with another heap and root signature on the list, as the helper's: the packed
//   light, the bar as above. Three slots on one list; the paths' 100 times, more than a slot has tables. The torches alone at
//   Strength 0, without a bounce, into R11G11B10; the paths alone without a light texture.
// - parts_matte, parts_shine: the torches alone in their two parts (rt_nrd_finish.hlsl NRD_FINISH_PARTS, dlaa_bridge.h RT_DI_PARTS), after a Run that
//   refused: the matte light without the material's colour, the shine with it, each in its R11G11B10 texture; the bar as above.
// - outside each rect and in the sky: as rt_nrd_finish.hlsl says, in the same rows.
// tests.exe <finish_pair.cso> <finish_parts.cso>
//
// Built with an empty rt_recorder_build.h on its path (R-3741) it is another program, for the header's test part alone: NVIDIA's own
// validation picture of the pair (NRD README.md:541-578, REBLUR_Validation.cs.hlsl: sixteen fields, each the whole picture small).
// 24 frames of the same wall and sky; the camera goes 3.25 pixels sideways a frame, with DLSS's jitter and the true motion.
// Rows, over the wall 8 pixels of the picture off its end, the fields' names left out (bars set before the first run)
// [OURS OP-574: NVIDIA leaves the judgement to the eye]:
// - validation_there: the picture is there and not empty; the six fields the shader leaves empty are.
// - validation_jitter: the small box holds the jitter's gray dot and nothing red.
// - validation_roughness, validation_normals: the values handed over, within 2 / 255.
// - validation_depth: green, z / (10 + z) within 2 / 255; the sky red.
// - validation_motion: at most 5 % brighter than a tenth of a pixel; validation_magenta: at most 0.2 %.
// - validation_history: under half of the full history on at most 1 % of the wall that was in sight in every frame, both lobes.
// tests.exe <finish_pair.cso> half: the left half of both outputs is the input to the bit; in the right one, 64 pixels in from every side, the
// root mean square off the light without its noise is at most 0.35 of the left one's.
// tests.exe <finish_pair.cso> <pair_*>: one wrong input (nrd_d3d12.hpp AddTestSettings), which must fail the row run.ps1 names.
// On the graphics card only, never WARP.
#include <windows.h>

#include <crtdbg.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <io.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "nrd_d3d12.hpp"
#include "tw_device.hpp"
#include "tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;
using namespace twattila::dlaa_helper;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t RECT_WIDTH = 2560;
constexpr uint32_t RECT_HEIGHT = 1440;
constexpr uint32_t SKY_FROM = 2400;  // the rect's columns from here on
constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
constexpr uint32_t SLOTS = 3;
constexpr uint32_t FRAMES = 8;
constexpr float WALL = 10.f;
constexpr float BEFORE = 0.25f;  // what stood in a light texture
constexpr std::array<float, 3> MATTE = {0.8f, 0.5f, 0.3f};
constexpr std::array<float, 3> SHINE = {0.6f, 0.7f, 0.2f};
constexpr std::array<uint32_t, 4> SURFACE = {0x80FF8080u, 0x33996680u, 0x0064C8FFu, 1u};  // rt_di_surface.hlsli's texel, the slm model

using Half4 = std::array<uint16_t, 4>;

float HalfStep(float value) { return std::exp2(std::floor(std::log2(std::max(std::abs(value), std::exp2(-14.f)))) - 10.f); }

}  // namespace

int main(int argc, char** argv) {
  // A failed assert ends the program with 3 and a line among the others, no window.
  _dup2(_fileno(stdout), _fileno(stderr));
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  _set_error_mode(_OUT_TO_STDERR);
  if (argc < 3) {
    std::printf("usage: tests.exe <finish_pair.cso> <finish_parts.cso> [the validation build: an arm]\n");
    return 2;
  }
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> finish_code{std::istreambuf_iterator<char>(file), {}};
  std::ifstream parts_file(argv[2], std::ios::binary);
  const std::vector<char> parts_code{std::istreambuf_iterator<char>(parts_file), {}};
  CHECK(!finish_code.empty() && !parts_code.empty());
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Debug> debug;
  CHECK(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))));
  debug->EnableDebugLayer();
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12InfoQueue> said;
  CHECK(SUCCEEDED(device.As(&said)));
  said->SetMessageCountLimit(~0ull);
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));

  int failures = 0;
  uint64_t fence_value = 0;
  std::vector<ComPtr<ID3D12Resource>> staging;
  const auto errors = [&]() {
    uint32_t count = 0;
    for (UINT64 index = 0; index < said->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      said->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> storage(bytes);
      auto* const message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
      if (FAILED(said->GetMessage(index, message, &bytes)) || message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      if (++count <= 5) std::printf("debug layer: %s\n", message->pDescription);
    }
    said->ClearStoredMessages();
    return count;
  };
  // The list to the card, only when the debug layer has nothing against it.
  const auto execute = [&]() {
    const HRESULT closed = list->Close();
    if (const uint32_t count = errors(); count != 0 || FAILED(closed)) {
      std::printf("FAIL debug: %u errors in a list, not sent to the card\n", count);
      return false;
    }
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    staging.clear();
    if (const uint32_t count = errors(); count != 0) {
      std::printf("FAIL debug: %u errors as a list ran\n", count);
      return false;
    }
    return device->GetDeviceRemovedReason() == S_OK;
  };
  const auto resource_of = [&](D3D12_HEAP_TYPE type, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    ComPtr<ID3D12Resource> made;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made));
    return made;
  };
  const auto barrier = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER transition = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                               .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &transition);
  };
  // A texture's texels (rows packed) in, by the open list; or out, by a list of its own. `state`: its own before and after.
  const auto copy = [&](ID3D12Resource* target, void* texels, uint32_t texel_size, bool in, D3D12_RESOURCE_STATES state) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const D3D12_RESOURCE_DESC buffer = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = total, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                        .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    const ComPtr<ID3D12Resource> stage = resource_of(in ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK, buffer, in ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_TEXTURE_COPY_LOCATION texture_place = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION buffer_place = {.pResource = stage.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const size_t row = static_cast<size_t>(desc.Width) * texel_size;
    uint8_t* mapped = nullptr;
    if (in) {
      if (!stage || FAILED(stage->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) return false;
      for (uint32_t y = 0; y < desc.Height; ++y) std::memcpy(mapped + (size_t{y} * footprint.Footprint.RowPitch), static_cast<uint8_t*>(texels) + (y * row), row);
      stage->Unmap(0, nullptr);
    }
    const D3D12_RESOURCE_STATES copied = (in ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE);
    barrier(target, state, copied);
    list->CopyTextureRegion(in ? &texture_place : &buffer_place, 0, 0, 0, in ? &buffer_place : &texture_place, nullptr);
    barrier(target, copied, state);
    if (in) {
      staging.push_back(stage);
      return true;
    }
    if (!stage || !execute() || FAILED(stage->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) return false;
    for (uint32_t y = 0; y < desc.Height; ++y) std::memcpy(static_cast<uint8_t*>(texels) + (y * row), mapped + (size_t{y} * footprint.Footprint.RowPitch), row);
    stage->Unmap(0, nullptr);
    return true;
  };
  const auto texture = [&](DXGI_FORMAT format, void* texels, uint32_t texel_size, D3D12_RESOURCE_STATES state) {
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = WIDTH, .Height = HEIGHT, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> made = resource_of(D3D12_HEAP_TYPE_DEFAULT, desc, state);
    if (made && !copy(made.Get(), texels, texel_size, true, state)) made.Reset();
    return made;
  };

  // The picture.
  const float y_scale = 1.f / std::tan(30.f * 3.14159265f / 180.f);
  const float x_scale = y_scale * 9.f / 16.f;
  const std::array<float, 16> camera = {x_scale, 0.f, 0.f, 0.f, 0.f, y_scale, 0.f, 0.f, 0.f, 0.f, 1.0001f, -0.5f, 0.f, 0.f, 1.f, 0.f};
  std::array<float, 16> not_rigid = camera;
  not_rigid[14] = 2.f;
  std::vector<std::array<float, 4>> positions(PIXELS);
  std::vector<float> view_z(PIXELS);
  std::vector<uint32_t> normals(PIXELS, 512u | (512u << 10) | (256u << 20));  // toward the camera, roughness 0.5 [NV: NRD.hlsli, R10G10B10A2]
  std::vector<std::array<uint32_t, 4>> surfaces(PIXELS, SURFACE);
  for (size_t index = 0; index < PIXELS; index += 29) surfaces[index][3] = 0u;  // no light model: the torches' light is 0 there
  std::vector<Half4> bounce_before(PIXELS);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      const size_t index = (size_t{y} * WIDTH) + x;
      const bool wall = x < SKY_FROM && y < RECT_HEIGHT;
      const float across = (((static_cast<float>(x) + 0.5f) / RECT_WIDTH * 2.f) - 1.f) / x_scale * WALL;
      const float along = (1.f - ((static_cast<float>(y) + 0.5f) / RECT_HEIGHT * 2.f)) / y_scale * WALL;
      positions[index] = {across, along, WALL, wall ? std::sqrt((across * across) + (along * along) + (WALL * WALL)) : 0.f};
      view_z[index] = wall ? WALL : 1.0e7f;
      const uint16_t before = XMConvertFloatToHalf(BEFORE);
      bounce_before[index] = {before, before, before, XMConvertFloatToHalf((index % 23 == 0) ? 0.f : 7.f)};  // 0: no path traced
    }
  }
  constexpr D3D12_RESOURCE_STATES SHOWN = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  constexpr D3D12_RESOURCE_STATES WRITTEN = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  constexpr D3D12_SHADER_RESOURCE_VIEW_DESC POSITIONS_VIEW = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                              .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
  const ComPtr<ID3D12Resource> positions_texture = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, positions.data(), 16, SHOWN);
  const ComPtr<ID3D12Resource> surface_texture = texture(DXGI_FORMAT_R32G32B32A32_UINT, surfaces.data(), 16, SHOWN);
  CHECK(positions_texture && surface_texture && execute());

  Nrd12 denoiser;
  std::string error;
  if (!denoiser.Create(device.Get(), nrd::Denoiser::REBLUR_DIFFUSE_SPECULAR, SLOTS, WIDTH, HEIGHT, finish_code.data(), finish_code.size(), &error)) {
    std::printf("FAIL setup: %s\n", error.c_str());
    return 1;
  }
  denoiser.fixed_frame_ms = Nrd12::STEADY_FRAME_MS;
  CHECK(denoiser.Add(nrd::ResourceType::IN_MV, DXGI_FORMAT_R16G16_FLOAT, 1u << 16) != nullptr);
  ID3D12Resource* const in_view_z = denoiser.Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT);
  ID3D12Resource* const in_normals = denoiser.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM);
  const std::array<ID3D12Resource*, 2> in_light = {denoiser.Add(nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT),
                                                   denoiser.Add(nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT)};
  CHECK(in_view_z != nullptr && in_normals != nullptr && in_light[0] != nullptr && in_light[1] != nullptr
        && denoiser.Add(nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT) != nullptr
        && denoiser.Add(nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT) != nullptr);
  CHECK(copy(in_view_z, view_z.data(), 4, true, WRITTEN) && copy(in_normals, normals.data(), 4, true, WRITTEN) && execute());

  // A frame's light: the shares it was drawn with, packed into the inputs.
  std::mt19937 draw(2412);
  std::array<std::vector<float>, 2> shares = {std::vector<float>(PIXELS), std::vector<float>(PIXELS)};
  std::vector<Half4> packed(PIXELS);
  const auto new_light = [&]() {
    denoiser.ToWritten(list.Get());
    for (size_t part = 0; part < shares.size(); ++part) {
      const std::array<float, 3>& colour = (part == 0) ? MATTE : SHINE;
      for (size_t index = 0; index < PIXELS; ++index) {
        const float share = shares[part][index] = (view_z[index] < 1.0e7f) ? static_cast<float>(draw() >> 8) * (2.f / 16777216.f) : 0.f;
        const std::array<float, 3> light = {colour[0] * share, colour[1] * share, colour[2] * share};
        packed[index] = {XMConvertFloatToHalf((light[0] * 0.25f) + (light[1] * 0.5f) + (light[2] * 0.25f)), XMConvertFloatToHalf((light[0] - light[2]) * 0.5f),
                         XMConvertFloatToHalf((light[1] * 0.5f) - ((light[0] + light[2]) * 0.25f)), XMConvertFloatToHalf((share > 0.f) ? 0.5f : 0.f)};
      }
      if (!copy(in_light[part], packed.data(), 8, true, WRITTEN)) return false;
    }
    return true;
  };

  // One finish: its flags, its Strength, its two textures as they were and as they are after it.
  struct Finish {
    const char* name;
    uint32_t flags;
    float strength;
    ComPtr<ID3D12Resource> bounce, light;
    std::vector<Half4> bounce_now, light_now;
    std::vector<uint32_t> light_small;
    enum : uint8_t { WHOLE, MATTE_PART, SHINE_PART } holds = WHOLE;  // what `light` gets
  };
  constexpr uint32_t ALWAYS = PAIR_GUIDES | PAIR_ADD | PAIR_PACK;
  const auto prepared = [&](const char* name, uint32_t flags, float strength, Finish* finish) {
    *finish = {.name = name, .flags = ALWAYS | flags, .strength = strength};
    if ((flags & PAIR_PATHS) != 0) {
      finish->bounce_now = bounce_before;
      finish->bounce = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, finish->bounce_now.data(), 8, WRITTEN);
      if (!finish->bounce) return false;
    }
    if ((flags & PAIR_TORCHES) == 0) return true;
    if ((flags & PAIR_R11G11B10) != 0) {
      DirectX::PackedVector::XMFLOAT3PK before;
      DirectX::PackedVector::XMStoreFloat3PK(&before, DirectX::XMVectorReplicate(BEFORE));
      finish->light_small.assign(PIXELS, before.v);
      finish->light = texture(DXGI_FORMAT_R11G11B10_FLOAT, finish->light_small.data(), 4, WRITTEN);
    } else {
      const uint16_t before = XMConvertFloatToHalf(BEFORE);
      finish->light_now.assign(PIXELS, Half4{before, before, before, 0});
      finish->light = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, finish->light_now.data(), 8, WRITTEN);
    }
    return finish->light != nullptr;
  };
  const auto finished = [&](const Finish& finish, UINT slot, bool ran, bool denoised) {
    denoiser.FinishPair(list.Get(), slot, ran, denoised, surface_texture.Get(), positions_texture.Get(), POSITIONS_VIEW, finish.bounce.Get(), finish.light.Get(),
                        ((finish.flags & PAIR_R11G11B10) != 0) ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT, RECT_WIDTH, RECT_HEIGHT, finish.strength, finish.flags);
  };
  const auto read = [&](Finish* finish) {
    return (!finish->bounce || copy(finish->bounce.Get(), finish->bounce_now.data(), 8, false, WRITTEN))
           && (!finish->light
               || (((finish->flags & PAIR_R11G11B10) != 0) ? copy(finish->light.Get(), finish->light_small.data(), 4, false, WRITTEN)
                                                            : copy(finish->light.Get(), finish->light_now.data(), 8, false, WRITTEN)));
  };
  const auto light_at = [](const Finish& finish, size_t index) {
    if (finish.light_small.empty()) {
      return std::array<float, 3>{XMConvertHalfToFloat(finish.light_now[index][0]), XMConvertHalfToFloat(finish.light_now[index][1]), XMConvertHalfToFloat(finish.light_now[index][2])};
    }
    DirectX::XMFLOAT3 value;
    const DirectX::PackedVector::XMFLOAT3PK packed_light(finish.light_small[index]);
    DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed_light));
    return std::array<float, 3>{value.x, value.y, value.z};
  };
  // What the light and the bounce of `finish` hold where the matte light is `matte` and the shine `shine`.
  const auto torch_light = [](const Finish& finish, size_t channel, float matte, float shine) {
    const auto texel = [](size_t word, size_t byte) { return static_cast<float>((SURFACE[word] >> (byte * 8)) & 255u) / 255.f; };
    if (finish.holds == Finish::MATTE_PART) return matte;
    if (finish.holds == Finish::SHINE_PART) matte = 0.f;
    const float matte_colour = texel(1, channel) * texel(1, channel) * (1.f - texel(1, 3));
    return (shine * std::max(0.01f, texel(1, 3) * texel(2, channel))) + (((finish.flags & PAIR_PATHS) == 0) ? matte * matte_colour : 0.f);
  };
  // The packed light of the last frame, every texel.
  const auto judge_packed = [&](const Finish& finish) {
    uint32_t light_wrong = 0;
    uint32_t bounce_wrong = 0;
    for (size_t index = 0; index < PIXELS; ++index) {
      const bool in_rect = index % WIDTH < RECT_WIDTH && index / WIDTH < RECT_HEIGHT;
      const bool wall = view_z[index] < 1.0e7f;
      if (finish.light) {
        const bool lit = wall && surfaces[index][3] != 0u;
        const std::array<float, 3> found = light_at(finish, index);
        for (size_t channel = 0; channel < 3; ++channel) {
          const float expected = lit ? torch_light(finish, channel, MATTE[channel] * shares[0][index], SHINE[channel] * shares[1][index]) : (in_rect ? 0.f : BEFORE);
          const float step = HalfStep(expected) * ((finish.light_small.empty()) ? 1.f : ((channel == 2) ? 32.f : 16.f));
          const float packing = lit ? 4.f * torch_light(finish, channel, HalfStep(MATTE[0] * shares[0][index]), HalfStep(SHINE[1] * shares[1][index])) : 0.f;
          light_wrong += (std::abs(found[channel] - expected) <= (in_rect ? step + packing : 0.f)) ? 0 : 1;
        }
      }
      if (finish.bounce) {
        const Half4& found = finish.bounce_now[index];
        for (size_t channel = 0; channel < 3; ++channel) {
          const float expected = wall ? MATTE[channel] * shares[0][index] / finish.strength : BEFORE;
          bounce_wrong += (std::abs(XMConvertHalfToFloat(found[channel]) - expected) <= (wall ? 4.f * HalfStep(MATTE[0] * shares[0][index] / finish.strength) : 0.f)) ? 0 : 1;
        }
        const float before = XMConvertHalfToFloat(bounce_before[index][3]);
        const float distance = (wall && before == 0.f && (finish.flags & PAIR_TORCHES) != 0) ? positions[index][3] : before;
        bounce_wrong += (std::abs(XMConvertHalfToFloat(found[3]) - distance) <= HalfStep(distance)) ? 0 : 1;
      }
    }
    const bool right = light_wrong == 0 && bounce_wrong == 0;
    std::printf("%s %s: %u values of the light wrong, %u of the bounce, of %u texels\n", right ? "ok  " : "FAIL", finish.name, light_wrong, bounce_wrong, static_cast<uint32_t>(PIXELS));
    failures += right ? 0 : 1;
  };

  const nrd::ReblurSettings settings = twattila::NrdResampledSettings(60.f, 1.f);

#if __has_include("rt_recorder_build.h")
  {
    const std::string arm = (argc > 3) ? argv[3] : "";
    const bool half = arm == "half";
    SetEnvironmentVariableW(L"RENODX_TW_PLAY_NRD_INPUTS", L"1");
    if (half) {
      SetEnvironmentVariableW(L"RENODX_TW_PLAY_NRD_PASSTHROUGH", L"0.5");
      denoiser.passthrough = true;
    } else {
      SetEnvironmentVariableA("RENODX_TW_TEST_SIGMA_FAULT", arm.c_str());
    }
    constexpr uint32_t MOVING_FRAMES = 24;
    constexpr float MOVED = 3.25f;  // pixels a frame
    std::vector<std::array<uint16_t, 2>> motion(PIXELS);
    for (size_t index = 0; index < PIXELS; ++index) {
      motion[index] = {XMConvertFloatToHalf((view_z[index] < 1.0e7f) ? MOVED : 0.f), 0};
    }
    const ComPtr<ID3D12Resource> motion_texture = texture(DXGI_FORMAT_R16G16_FLOAT, motion.data(), 4, SHOWN);
    CHECK(motion_texture && execute());
    const auto radical_inverse = [](uint32_t base, uint32_t index) {
      float value = 0.f;
      for (float share = 1.f / static_cast<float>(base); index != 0; index /= base, share /= static_cast<float>(base)) value += share * static_cast<float>(index % base);
      return value;
    };
    for (uint32_t frame = 1; frame <= MOVING_FRAMES; ++frame) {
      const std::array<float, 4> eye = {static_cast<float>(frame) * MOVED * 2.f / RECT_WIDTH / x_scale * WALL, 0.f, 0.f, 0.f};
      const std::array<float, 2> jitter = {radical_inverse(2, frame) - 0.5f, radical_inverse(3, frame) - 0.5f};
      CHECK(new_light());
      CHECK(denoiser.Run(list.Get(), 0, camera, eye, jitter, frame, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, motion_texture.Get(), false));
      if (!execute()) return 1;
    }
    const auto row = [&](const char* name, bool right, const std::string& found) {
      std::printf("%s %s: %s\n", right ? "ok  " : "FAIL", name, found.c_str());
      failures += right ? 0 : 1;
    };
    if (half) {
      for (size_t part = 0; part < 2; ++part) {
        const nrd::ResourceType type = (part == 0) ? nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST : nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST;
        const nrd::ResourceType in = (part == 0) ? nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST : nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST;
        std::vector<Half4> out(PIXELS);
        std::vector<Half4> given(PIXELS);
        CHECK(copy(denoiser.Added(type), out.data(), 8, false, denoiser.StateOf(type)) && copy(denoiser.Added(in), given.data(), 8, false, denoiser.StateOf(in)));
        const std::array<float, 3>& colour = (part == 0) ? MATTE : SHINE;
        const double light = (colour[0] * 0.25) + (colour[1] * 0.5) + (colour[2] * 0.25);
        size_t other = 0;
        std::array<double, 2> squares = {};
        std::array<double, 2> counts = {};
        for (uint32_t y = 0; y < RECT_HEIGHT; ++y) {
          for (uint32_t x = 0; x < SKY_FROM; ++x) {
            const size_t index = (size_t{y} * WIDTH) + x;
            const size_t side = (x < RECT_WIDTH / 2) ? 0 : 1;
            if (side == 0) other += (out[index] == given[index]) ? 0 : 1;
            if (y < 64 || y >= RECT_HEIGHT - 64 || x < 64 || x >= SKY_FROM - 64 || (side == 1 && x < (RECT_WIDTH / 2) + 64)) continue;
            const double off = XMConvertHalfToFloat(out[index][0]) - light;
            squares[side] += off * off;
            counts[side] += 1.0;
          }
        }
        const double share = std::sqrt((squares[1] / counts[1]) / (squares[0] / counts[0]));
        row((part == 0) ? "half_matte" : "half_shine", other == 0 && share <= 0.35,
            std::format("{} texels of the raw half are not the input, the other half's noise {:.3f} of the raw one's", other, share));
      }
      std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
      return (failures == 0) ? 0 : 1;
    }

    ID3D12Resource* const picture = denoiser.Added(nrd::ResourceType::OUT_VALIDATION);
    if (picture == nullptr) {
      row("validation_there", false, "NRD has no texture to write it into");
      return 1;
    }
    std::vector<std::array<uint8_t, 4>> shown(PIXELS);
    CHECK(copy(picture, shown.data(), 4, false, denoiser.StateOf(nrd::ResourceType::OUT_VALIDATION)));
    constexpr uint32_t FIELD_WIDTH = RECT_WIDTH / 4;
    constexpr uint32_t FIELD_HEIGHT = RECT_HEIGHT / 4;
    constexpr uint32_t NAMES = 24;                      // the fields' rows with their names
    constexpr uint32_t BAR = FIELD_HEIGHT * 95 / 100;   // from here on fields 8 and 11 show their colours' scale
    constexpr uint32_t BOX = HEIGHT / 15;               // the jitter's small box, 16 rows down
    // The share of a field's texels over the wall (its columns from `wall_begin` to `wall_end`), or over the sky, for which `wrong` holds.
    const auto share_of = [&](uint32_t field, bool sky, const auto& wrong, uint32_t wall_end = SKY_FROM - 8, uint32_t wall_begin = 0) {
      size_t count = 0;
      size_t found = 0;
      for (uint32_t y = NAMES; y < BAR; ++y) {
        for (uint32_t x = 0; x < FIELD_WIDTH; ++x) {
          const uint32_t source = (4 * x) + 2;  // the picture's column it shows
          if (sky ? (source < SKY_FROM + 8) : (source < wall_begin || source >= wall_end)) continue;
          ++count;
          found += wrong(shown[(size_t{(field / 4 * FIELD_HEIGHT) + y} * WIDTH) + (field % 4 * FIELD_WIDTH) + x]) ? 1 : 0;
        }
      }
      return static_cast<double>(found) / static_cast<double>(count);
    };
    const auto off = [](const std::array<uint8_t, 4>& texel, const std::array<int, 3>& right) {
      return std::abs(texel[0] - right[0]) > 2 || std::abs(texel[1] - right[1]) > 2 || std::abs(texel[2] - right[2]) > 2;
    };
    const auto lit = [](const std::array<uint8_t, 4>& texel) { return texel[0] != 0 || texel[1] != 0 || texel[2] != 0; };
    double beside = 0.0;
    for (const uint32_t field : {5u, 6u, 9u, 10u, 13u, 14u}) beside += share_of(field, false, lit) + share_of(field, true, lit);
    const double something = share_of(4, false, lit);
    row("validation_there", something == 1.0 && beside == 0.0, std::format("{:.4f} of the normals' field holds something, {:.4f} of the empty ones", something, beside));
    size_t gray = 0;
    size_t red = 0;
    for (uint32_t y = 16; y < 16 + BOX; ++y) {
      for (uint32_t x = 0; x < BOX; ++x) {
        const std::array<uint8_t, 4>& texel = shown[(size_t{y} * WIDTH) + x];
        gray += off(texel, {168, 168, 168}) ? 0 : 1;
        red += (texel[0] > 200 && texel[1] < 50 && texel[2] < 50) ? 1 : 0;
      }
    }
    row("validation_jitter", gray > 0 && red == 0, std::format("{} gray and {} red texels in the jitter's box", gray, red));
    const double roughness = share_of(1, false, [&](const auto& texel) { return off(texel, {127, 127, 127}); });
    row("validation_roughness", roughness == 0.0, std::format("{:.4f} of the wall is not 0.5", roughness));
    const double depth = share_of(2, false, [&](const auto& texel) { return off(texel, {0, 128, 0}); });
    const double sky = share_of(2, true, [&](const auto& texel) { return off(texel, {255, 0, 0}); });
    row("validation_depth", depth == 0.0 && sky == 0.0, std::format("{:.4f} of the wall is not 10 m, {:.4f} of the sky not beyond the range", depth, sky));
    const auto magenta = [](const auto& texel) { return texel[0] > 200 && texel[1] < 50 && texel[2] > 200; };
    const double moved = share_of(3, false, [&](const auto& texel) { return !magenta(texel) && std::max({texel[0], texel[1], texel[2]}) > 26; });
    const double jittered = share_of(3, false, magenta);
    row("validation_motion", moved <= 0.05, std::format("{:.4f} of the wall is over a tenth of a pixel off", moved));
    row("validation_magenta", jittered <= 0.002, std::format("{:.4f} of the wall is moved by the jitter", jittered));
    const double normal = share_of(4, false, [&](const auto& texel) { return off(texel, {128, 128, 0}); });
    row("validation_normals", normal == 0.0, std::format("{:.4f} of the wall does not look at the camera", normal));
    const auto red_side = [](const auto& texel) { return texel[0] > texel[2]; };  // NRD's colours: nearly black the full history, then violet, blue, green, yellow; red none
    // The wall comes out from behind the sky's edge: there its history is rightly young.
    constexpr uint32_t ALWAYS_SEEN = SKY_FROM - 8 - static_cast<uint32_t>(MOVED * MOVING_FRAMES);
    const double matte_young = share_of(8, false, red_side, ALWAYS_SEEN);
    const double shine_young = share_of(11, false, red_side, ALWAYS_SEEN);
    row("validation_history", std::max(matte_young, shine_young) <= 0.01, std::format("{:.4f} of the wall's matte light and {:.4f} of its shine under half", matte_young, shine_young));

    // As behind a bumpy mirror: the wall's depth jumps by 4 % every frame, more than disocclusionThreshold and less than the alternate one. With
    // `threshold_mix` 1 (the left half) the history holds, with 0 it starts again [NV: NRD README.md:475-477].
    if (arm.empty()) {
      std::vector<uint8_t> mix(PIXELS);
      for (size_t index = 0; index < PIXELS; ++index) mix[index] = (index % WIDTH < SKY_FROM / 2) ? 255u : 0u;
      const ComPtr<ID3D12Resource> mix_texture = texture(DXGI_FORMAT_R8_UNORM, mix.data(), 1, SHOWN);
      CHECK(mix_texture && execute());
      const std::array<float, 4> eye = {static_cast<float>(MOVING_FRAMES) * MOVED * 2.f / RECT_WIDTH / x_scale * WALL, 0.f, 0.f, 0.f};
      std::vector<float> jumping = view_z;
      for (uint32_t frame = MOVING_FRAMES + 1; frame <= 2 * MOVING_FRAMES; ++frame) {
        for (size_t index = 0; index < PIXELS; ++index) {
          if (view_z[index] < 1.0e7f) jumping[index] = WALL * ((frame % 2 == 0) ? 1.04f : 1.f);
        }
        CHECK(new_light() && copy(in_view_z, jumping.data(), 4, true, WRITTEN));
        CHECK(denoiser.Run(list.Get(), 0, camera, eye, {}, frame, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, false, {}, mix_texture.Get()));
        if (!execute()) return 1;
      }
      CHECK(copy(picture, shown.data(), 4, false, denoiser.StateOf(nrd::ResourceType::OUT_VALIDATION)));
      const double looser = std::max(share_of(8, false, red_side, (SKY_FROM / 2) - 8), share_of(11, false, red_side, (SKY_FROM / 2) - 8));
      const double strict = std::min(share_of(8, false, red_side, SKY_FROM - 8, (SKY_FROM / 2) + 8), share_of(11, false, red_side, SKY_FROM - 8, (SKY_FROM / 2) + 8));
      row("validation_mix", looser <= 0.01 && strict >= 0.99, std::format("under half their history: {:.4f} of the wall with the looser test, {:.4f} without", looser, strict));
    }
    std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
  }
#endif

  // The caller's own heap and root signature.
  const D3D12_DESCRIPTOR_HEAP_DESC other_heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 16, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> other_heap;
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&other_heap_desc, IID_PPV_ARGS(&other_heap))));
  const std::array<D3D12_DESCRIPTOR_RANGE, 1> ranges = {{{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 16}}};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = ranges.data()}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC other_root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3D12RootSignature> other_root;
  CHECK(SUCCEEDED(D3D12SerializeRootSignature(&other_root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr))
        && SUCCEEDED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&other_root))));
  const auto other_on_list = [&]() {
    ID3D12DescriptorHeap* heaps[] = {other_heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(other_root.Get());
  };

  // Run refuses in the first frame.
  {
    Finish first;
    CHECK(prepared("refused_first", PAIR_TORCHES | PAIR_PATHS, 4.f, &first) && new_light() && execute());
    other_on_list();
    const bool ran = denoiser.Run(list.Get(), 1, not_rigid, {}, {}, 0, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, false);
    CHECK(!ran);
    finished(first, 1, ran, true);
    if (!execute()) return 1;
    CHECK(read(&first));
    judge_packed(first);
  }

  {
    std::vector<std::array<uint16_t, 2>> motion(PIXELS);
    for (size_t index = 0; index < PIXELS; ++index) {
      motion[index] = {XMConvertFloatToHalf(0.25f * static_cast<float>(1 + (index % 61))), XMConvertFloatToHalf(-0.25f * static_cast<float>(1 + (index % 37)))};
    }
    std::vector<std::array<uint16_t, 2>> now = motion;
    const ComPtr<ID3D12Resource> motion_texture = texture(DXGI_FORMAT_R16G16_FLOAT, now.data(), 4, SHOWN);
    CHECK(motion_texture && execute());
    constexpr nrd::ResourceType MATTE_OUT = nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST;
    std::vector<Half4> matte(PIXELS);
    constexpr std::array<const char*, 3> TIMES = {"NRD's first use", "a frame that goes on", "a restart"};
    for (uint32_t time = 0; time < TIMES.size(); ++time) {
      const bool restart = time == 2;
      if (restart) {
        const uint16_t seven = XMConvertFloatToHalf(7.f);
        std::ranges::fill(matte, Half4{seven, seven, seven, seven});
        CHECK(copy(denoiser.Added(MATTE_OUT), matte.data(), 8, true, denoiser.StateOf(MATTE_OUT)));
      }
      CHECK(denoiser.Run(list.Get(), 0, camera, {}, {}, 100 + time, restart, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, motion_texture.Get(), false));
      CHECK(copy(motion_texture.Get(), now.data(), 4, false, SHOWN));
      size_t wrong = 0;
      for (size_t index = 0; index < PIXELS; ++index) wrong += (now[index] == motion[index]) ? 0 : 1;
      std::printf("%s motion_kept: %s: %zu texels of the caller's motion not as they came\n", (wrong == 0) ? "ok  " : "FAIL", TIMES[time], wrong);
      failures += (wrong == 0) ? 0 : 1;
      if (wrong != 0) CHECK(copy(motion_texture.Get(), motion.data(), 4, true, SHOWN) && execute());
    }
    CHECK(copy(denoiser.Added(MATTE_OUT), matte.data(), 8, false, denoiser.StateOf(MATTE_OUT)));
    size_t left = 0;
    for (size_t index = 0; index < PIXELS; ++index) {
      const bool sky = index % WIDTH >= SKY_FROM && index % WIDTH < RECT_WIDTH && index / WIDTH < RECT_HEIGHT;
      left += (sky && matte[index] != Half4{}) ? 1 : 0;
    }
    std::vector<Half4> without(PIXELS);
    CHECK(denoiser.Run(list.Get(), 0, camera, {}, {}, 102, true, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, false));
    CHECK(copy(denoiser.Added(MATTE_OUT), without.data(), 8, false, denoiser.StateOf(MATTE_OUT)));
    double mean = 0.0;
    double square = 0.0;
    for (uint32_t y = 64; y < RECT_HEIGHT - 64; ++y) {
      for (uint32_t x = 64; x < SKY_FROM - 64; ++x) {
        const size_t index = (size_t{y} * WIDTH) + x;
        const double light = XMConvertHalfToFloat(without[index][0]);
        const double off = XMConvertHalfToFloat(matte[index][0]) - light;
        const double count = double{RECT_HEIGHT - 128} * (SKY_FROM - 128);
        mean += light / count;
        square += off * off / count;
      }
    }
    const bool whole = mean > 0.0 && std::sqrt(square) <= 0.002 * mean;
    std::printf("%s restart_whole: with the caller's motion %.6f off, the light's mean %.6f\n", whole ? "ok  " : "FAIL", std::sqrt(square), mean);
    failures += whole ? 0 : 1;
    std::printf("%s history_cleared: %zu texels of the sky still hold what stood in the output before the restart\n", (left == 0) ? "ok  " : "FAIL", left);
    failures += (left == 0) ? 0 : 1;
  }

  // Run goes through.
  Finish run_packed;
  Finish run_denoised;
  CHECK(prepared("run_packed", PAIR_TORCHES | PAIR_PATHS, 2.f, &run_packed) && prepared("run_denoised", PAIR_TORCHES | PAIR_PATHS, 2.f, &run_denoised) && execute());
  for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
    CHECK(new_light());
    CHECK(denoiser.Run(list.Get(), 0, camera, {}, {}, frame, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, false));
    if (frame == FRAMES) {
      finished(run_packed, 0, true, false);
      finished(run_denoised, 0, true, true);
    }
    if (!execute()) return 1;
  }
  CHECK(read(&run_packed) && read(&run_denoised));
  judge_packed(run_packed);
  {
    // Light and bounce, the packed and the denoised one: their mean over what it should be, their root mean square off it.
    struct Spread {
      double sum = 0.0, squares = 0.0, count = 0.0;
      void Add(double value) { sum += value, squares += (value - 1.0) * (value - 1.0), count += 1.0; }
      [[nodiscard]] double Mean() const { return sum / count; }
      [[nodiscard]] double Off() const { return std::sqrt(squares / count); }
    };
    std::array<std::array<Spread, 2>, 2> spreads = {};
    for (uint32_t y = 64; y < RECT_HEIGHT - 64; ++y) {
      for (uint32_t x = 64; x < SKY_FROM - 64; ++x) {
        const size_t index = (size_t{y} * WIDTH) + x;
        for (size_t form = 0; form < 2; ++form) {
          const Finish& finish = (form == 0) ? run_packed : run_denoised;
          const std::array<float, 3> light = light_at(finish, index);
          for (size_t channel = 0; channel < 3; ++channel) {
            if (surfaces[index][3] != 0u) {
              spreads[form][0].Add(light[channel] / torch_light(finish, channel, MATTE[channel], SHINE[channel]));
            }
            spreads[form][1].Add(XMConvertHalfToFloat(finish.bounce_now[index][channel]) * finish.strength / MATTE[channel]);
          }
        }
      }
    }
    for (size_t part = 0; part < 2; ++part) {
      const Spread& now = spreads[1][part];
      const double share = now.Off() / spreads[0][part].Off();
      const bool right = std::abs(now.Mean() - 1.0) <= 0.05 && share <= 0.35;
      std::printf("%s run_denoised: the %s's mean %.4f of the light without noise, off it by %.4f, %.3f of the packed one's\n", right ? "ok  " : "FAIL",
                  (part == 0) ? "light" : "bounce", now.Mean(), now.Off(), share);
      failures += right ? 0 : 1;
    }
  }

  // Run refuses, on three slots, another heap and root signature on the list each time.
  std::array<Finish, SLOTS> refused;
  CHECK(prepared("refused_both", PAIR_TORCHES | PAIR_PATHS, 4.f, &refused[1]) && prepared("refused_torches", PAIR_TORCHES | PAIR_R11G11B10, 0.f, &refused[2])
        && prepared("refused_paths", PAIR_PATHS, 0.5f, refused.data()) && new_light() && execute());
  for (const UINT slot : {1u, 2u, 0u}) {
    for (uint32_t time = 0; time < ((slot == 0) ? 100u : 1u); ++time) {
      other_on_list();
      const bool ran = denoiser.Run(list.Get(), slot, not_rigid, {}, {}, FRAMES + 1, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, false);
      CHECK(!ran);
      finished(refused[slot], slot, ran, true);
    }
  }
  if (!execute()) return 1;
  for (Finish& finish : refused) {
    CHECK(read(&finish));
    judge_packed(finish);
  }
  {
    std::array<Finish, 2> parts;
    CHECK(prepared("parts_matte", PAIR_TORCHES | PAIR_R11G11B10, 0.f, parts.data()) && prepared("parts_shine", PAIR_TORCHES | PAIR_R11G11B10, 0.f, &parts[1])
          && new_light() && denoiser.MakePartsFinish(parts_code.data(), parts_code.size()) && execute());
    parts[0].holds = Finish::MATTE_PART;
    parts[1].holds = Finish::SHINE_PART;
    other_on_list();
    const bool ran = denoiser.Run(list.Get(), 1, not_rigid, {}, {}, FRAMES + 2, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, false);
    CHECK(!ran);
    denoiser.FinishPair(list.Get(), 1, ran, true, surface_texture.Get(), positions_texture.Get(), POSITIONS_VIEW, parts[0].light.Get(), parts[1].light.Get(),
                        DXGI_FORMAT_R11G11B10_FLOAT, RECT_WIDTH, RECT_HEIGHT, 0.f, parts[0].flags, true);
    if (!execute()) return 1;
    for (Finish& finish : parts) {
      CHECK(read(&finish));
      judge_packed(finish);
    }
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return (failures == 0) ? 0 : 1;
}
