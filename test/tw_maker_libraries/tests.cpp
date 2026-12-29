// What the helper's FSR and XeSS classes (dlaa_helper/upscale_d3d12.hpp, fg_proxy_d3d12.hpp) give AMD's and Intel's libraries, against a
// stand-in for them (maker.cpp). No FSR and no XeSS runs. The makers' forms: FidelityFX SDK 2.4.0 super-resolution-ml.md:126 (pictures
// as big as the drawn part), frame-interpolation-api.md "UI Composition", frame-interpolation-swap-chain.md "Backbuffer Count"; XeSS 3.0.2
// xess_d3d12.h (the build's flags "must be identical" to the start's). On a desktop of its own: nothing on the player's screen.
// NVIDIA room: none. The rows ask what our classes hand to the makers' libraries and what comes back, no light (test/AGENTS.md, rule 3).
// Bars (12-29, before any run), 3840 x 2160:
// U1 FSR 4.1.2 at 2560 x 1440 and at 1920 x 1080: colour, depth, motion and both masks are pictures of exactly that size and hold the
//    drawn part of the shared ones bit for bit (the motion its x and y). At every size AMD is told the drawn size and motion in pixels.
// U2 FSR 4.1.2 at 100 %, and FSR 3.1.6 at every size: the pictures have the display's size, colour, depth and masks are the shared ones.
// U3 Log Details: AMD's checking flag and message function are set with it and not without it.
// X1 XeSS, the exposure gone while its kernels were built: a second context, built with the flags it is started with.
// X2 the exposure as at the build: one context.
// G1 FSR's chain has two pictures. G2 with the HUD's opacity: its own picture is registered (premultiplied, without AMD's double buffering:
//    two of ours in turn), no HUD-less one beside it; laid over the HUD-less image it gives the frame within 1 ten-bit step; its alpha is the opacity where that
//    is not 0; the chain's own picture is the HUD-less image, in a menu and without the opacity the frame. G3 a frame whose opacity was not written: the picture stays, its alpha is the difference's (1 on the solid text).
// G4 a menu's frame: an empty one is registered. G5 another set: an empty one is registered and AMD's presents are waited for before the
//    pictures go; without the opacity: the HUD-less image, no picture.
// G6 a throw of AMD's in Configure, in the call back's dispatch and in both DestroyContext: an answer with code 3, the process lives; in the
//    wait for its presents: the chain is made anew.
// G7 no memory for the second picture (RENODX_TW_TEST_FG_HUD_PICTURE_REFUSED): the HUD-less image, no picture registered, the chain's own
//    picture is the frame, and the menu's line says it.
// G8 the device removed, then a set without frame generation: AMD's chain goes, and its thread with it, before the pictures.
// Planted faults (run.ps1 -Overlay, -Defines), each must be red: the motion not copied (U1), CONTROL_XESS_FLAGS_DIFFER (X1), Configure
// without FfxCaught (G6), three pictures (G1), the layer left out (G2), the frame in the chain in place of the HUD-less image (G2), the HUD's
// picture named in another state (G2), the motion's scale left at 0 (U1), the same HUD picture each frame (G2), AMD's double buffering asked
// for (G2), no wait before the pictures go (G5), the pictures let go in front of the wait (G5), the refusal overlooked (G7), the wait's
// throw passed over (G6), the chain kept on a removed device (G8).
// tests.exe [child <u | x | g>]: exit code = the parts that failed as bits (u 1, x 2, g 4), 16 not run.
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../no_dialogs.hpp"
#include "../tw_device.hpp"

#include <DirectXPackedVector.h>

#include "src/games/twattila/dlaa_helper/fg_proxy_d3d12.hpp"
#include "src/games/twattila/dlaa_helper/upscale_d3d12.hpp"

#include "./maker.h"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX maker libraries test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  [log] %s\n", message); }

using Microsoft::WRL::ComPtr;
namespace bridge_api = twattila::dlaa_bridge;
namespace helper = twattila::dlaa_helper;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int NOT_RUN = 16;

int failures = 0;

void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  if (!passed) ++failures;
}

// The helper's class starts, or its own words why not.
#define REQUIRE_START(object, ...)                                                            \
  do {                                                                                        \
    if (!(object).Initialize(__VA_ARGS__)) {                                                  \
      std::printf("SETUP FAIL %d: %s\n", __LINE__, std::string((object).Status()).c_str());   \
      std::exit(NOT_RUN);                                                                     \
    }                                                                                         \
  } while (false)

#define REQUIRE(x)                                      \
  do {                                                  \
    if (!(x)) {                                         \
      std::printf("SETUP FAIL %d: %s\n", __LINE__, #x); \
      std::exit(NOT_RUN);                               \
    }                                                   \
  } while (false)

// A picture's texels as bytes, rows without a gap.
struct Picture {
  UINT width = 0;
  UINT height = 0;
  UINT texel = 0;
  std::vector<uint8_t> bytes;
};

UINT TexelBytes(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    case DXGI_FORMAT_R8_UNORM:           return 1;
    default:                             return 4;  // R32_FLOAT, R16G16_FLOAT, R10G10B10A2_UNORM
  }
}

// One device's queue for the test's own copies, each waited for.
struct Copier {
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;

  // `own_queue`: a swap chain's, for its pictures; else one of its own.
  explicit Copier(ID3D12Device* on, ID3D12CommandQueue* own_queue = nullptr) : device(on), queue(own_queue) {
    const D3D12_COMMAND_QUEUE_DESC desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (!queue) REQUIRE(SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))));
    REQUIRE(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
    REQUIRE(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
    REQUIRE(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  }

  // `picture` into `texture`, or (`read`) the other way round.
  void Copy(ID3D12Resource* texture, Picture* picture, bool read) {
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT place = {};
    UINT64 bytes = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &place, nullptr, nullptr, &bytes);
    const D3D12_HEAP_PROPERTIES heap = {.Type = (read ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_UPLOAD)};
    const D3D12_RESOURCE_DESC buffer_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                             .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> buffer;
    REQUIRE(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer_desc,
                                                      (read ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ), nullptr, IID_PPV_ARGS(&buffer))));
    if (read) {
      *picture = {.width = static_cast<UINT>(desc.Width), .height = desc.Height, .texel = TexelBytes(desc.Format)};
      picture->bytes.resize(size_t{picture->width} * picture->height * picture->texel);
    }
    const size_t row = size_t{picture->width} * picture->texel;
    uint8_t* mapped = nullptr;
    REQUIRE(SUCCEEDED(buffer->Map(0, nullptr, reinterpret_cast<void**>(&mapped))));
    if (!read) {
      for (UINT y = 0; y < picture->height; ++y) std::memcpy(mapped + (size_t{y} * place.Footprint.RowPitch), picture->bytes.data() + (y * row), row);
    }
    const D3D12_TEXTURE_COPY_LOCATION in_texture = {.pResource = texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION in_buffer = {.pResource = buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = place};
    // From COMMON by promotion, back to it by decay.
    list->CopyTextureRegion((read ? &in_buffer : &in_texture), 0, 0, 0, (read ? &in_texture : &in_buffer), nullptr);
    REQUIRE(SUCCEEDED(list->Close()));
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    const uint64_t done = fence->GetCompletedValue() + 1;
    queue->Signal(fence.Get(), done);
    REQUIRE(SUCCEEDED(fence->SetEventOnCompletion(done, nullptr)));
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    if (read) {
      for (UINT y = 0; y < picture->height; ++y) std::memcpy(picture->bytes.data() + (y * row), mapped + (size_t{y} * place.Footprint.RowPitch), row);
    }
    buffer->Unmap(0, nullptr);
  }
};

Picture Read(ID3D12Resource* texture, ID3D12CommandQueue* queue = nullptr) {
  ComPtr<ID3D12Device> device;
  REQUIRE(SUCCEEDED(texture->GetDevice(IID_PPV_ARGS(&device))));
  Picture picture;
  Copier(device.Get(), queue).Copy(texture, &picture, true);
  return picture;
}

// The add-on's side: shared textures with their pictures, the shared fence.
struct Addon {
  ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3D12Device> device;
  std::unique_ptr<Copier> copier;
  std::vector<ComPtr<ID3D12Resource>> textures;
  ComPtr<ID3D12Fence> fence;
  uint64_t fence_handle = 0;
  uint64_t value = 0;

  Addon() {
    REQUIRE(adapter);
    REQUIRE(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
    copier = std::make_unique<Copier>(device.Get());
    REQUIRE(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence))));
    fence_handle = Share(fence.Get());
  }

  uint64_t Share(ID3D12DeviceChild* object) const {
    HANDLE handle = nullptr;
    REQUIRE(SUCCEEDED(device->CreateSharedHandle(object, nullptr, GENERIC_ALL, nullptr, &handle)));
    return reinterpret_cast<uint64_t>(handle);
  }

  uint64_t Texture(DXGI_FORMAT format, UINT width, UINT height, Picture* picture) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> texture;
    REQUIRE(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture))));
    if (picture != nullptr) copier->Copy(texture.Get(), picture, false);
    textures.push_back(texture);
    return Share(texture.Get());
  }

  // One request: `call` gets the value its inputs are written at; back once its answer is on the fence.
  template <typename Call>
  bool Ask(const Call& call) {
    value += 2;
    REQUIRE(SUCCEEDED(fence->Signal(value)));
    const bool answer = call(value);
    REQUIRE(SUCCEEDED(fence->SetEventOnCompletion(value + 1, nullptr)));
    return answer;
  }
};

// Values that are finite numbers in 16 and in 32 bits.
Picture Noise(DXGI_FORMAT format, uint32_t seed) {
  Picture picture = {.width = WIDTH, .height = HEIGHT, .texel = TexelBytes(format)};
  picture.bytes.resize(size_t{WIDTH} * HEIGHT * picture.texel);
  uint32_t state = seed;
  for (size_t at = 0; at + 4 <= picture.bytes.size(); at += 4) {
    state = (state * 1664525u) + 1013904223u;
    const uint32_t word = (state ^ (state >> 15)) & 0x3FFF3FFFu;
    std::memcpy(picture.bytes.data() + at, &word, 4);
  }
  return picture;
}

std::wstring Folder() {
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  return path.substr(0, path.find_last_of(L'\\'));
}

// The stand-in behind `name`, loaded as the helper's class loads it.
Maker* LoadMaker(const wchar_t* name) {
  const HMODULE module = LoadLibraryExW((Folder() + L"\\" + name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  REQUIRE(module != nullptr);
  return reinterpret_cast<TwMakerFunction*>(GetProcAddress(module, "TwMaker"))();
}

constexpr std::array<float, 16> VIEW_TO_CLIP = {1.125f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1.0005f, 1, 0, 0, -1.0005f, 0};

helper::Request UpscaleRequest(UINT width, UINT height) {
  return {.width = width, .height = height, .output_width = WIDTH, .output_height = HEIGHT, .view_to_clip = VIEW_TO_CLIP, .fsr_masks = true};
}

void Upscaler() {
  Maker* const maker = LoadMaker(L"amd_fidelityfx_loader_dx12.dll");
  Addon addon;
  constexpr std::array<const char*, 5> NAMES = {"colour", "depth", "motion", "reactive mask", "composition mask"};
  constexpr std::array<DXGI_FORMAT, 5> FORMATS = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM};
  std::array<Picture, 5> pictures;
  std::array<uint64_t, 5> handles = {};
  for (size_t index = 0; index < pictures.size(); ++index) {
    pictures[index] = Noise(FORMATS[index], 77u + static_cast<uint32_t>(index));
    handles[index] = addon.Texture(FORMATS[index], WIDTH, HEIGHT, &pictures[index]);
  }
  const uint64_t output = addon.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, nullptr);
  for (const char* version : {"4.1.2", "3.1.6"}) {
    const bool four = version[0] == '4';
    maker->version = version;
    helper::Upscaler12 upscaler;
    REQUIRE_START(upscaler, addon.adapter.Get(), Folder(), bridge_api::UPSCALER_FSR, four);
    static_assert(bridge_api::FSR_MASK_COMPOSITION == 0 && bridge_api::FSR_MASK_REACTIVE == 1);
    REQUIRE(upscaler.Open({handles[0], handles[1], handles[2], output}, addon.fence_handle, 0, {handles[4], handles[3]}));
    for (const auto& [width, height] : {std::pair{2560u, 1440u}, std::pair{1920u, 1080u}, std::pair{WIDTH, HEIGHT}}) {
      const uint32_t before = maker->upscales;
      for (int tries = 0; maker->upscales < before + 2 && tries < 500; ++tries) {
        addon.Ask([&](uint64_t value) {
          helper::Request request = UpscaleRequest(width, height);
          request.value = value;
          return upscaler.Evaluate(request);
        });
        if (maker->upscales == before) Sleep(10);
      }
      const std::string where = std::string("FSR ") + version + " at " + std::to_string(width) + " x " + std::to_string(height) + ": ";
      Check(maker->upscales >= before + 2, where + "it ran (" + upscaler.Status() + ")");
      if (maker->upscales == before) return;
      Check(maker->upscale_sizes == std::array{static_cast<float>(width), static_cast<float>(height), 1.f, 1.f}, where + "U1 the drawn size, the motion in pixels");
      const bool drawn_size = four && width != WIDTH;
      for (size_t index = 0; index < pictures.size(); ++index) {
        ID3D12Resource* const read = maker->read[index];
        if (read == nullptr) {
          Check(false, where + "no " + NAMES[index]);
          continue;
        }
        const D3D12_RESOURCE_DESC desc = read->GetDesc();
        const std::string size = std::to_string(desc.Width) + " x " + std::to_string(desc.Height);
        if (!drawn_size) {
          D3D12_HEAP_PROPERTIES heap = {};
          D3D12_HEAP_FLAGS flags = {};
          read->GetHeapProperties(&heap, &flags);
          // The motion with four channels is always the helper's own copy (motion_xy.hpp).
          Check(desc.Width == WIDTH && desc.Height == HEIGHT && (index == 2 || (flags & D3D12_HEAP_FLAG_SHARED) != 0), where + "U2 the shared " + NAMES[index] + ", " + size);
          continue;
        }
        const Picture got = Read(read);
        size_t wrong = 0;
        if (desc.Width == width && desc.Height == height) {
          for (UINT y = 0; y < height; ++y) {
            for (UINT x = 0; x < width; ++x) {
              const uint8_t* const wanted = pictures[index].bytes.data() + (((size_t{y} * WIDTH) + x) * pictures[index].texel);
              if (std::memcmp(got.bytes.data() + (((size_t{y} * width) + x) * got.texel), wanted, got.texel) != 0) ++wrong;
            }
          }
        }
        Check(desc.Width == width && desc.Height == height && wrong == 0, where + "U1 " + NAMES[index] + " " + size + ", " + std::to_string(wrong) + " texels differ (0)");
      }
    }
    Check(((maker->upscale_flags & FFX_UPSCALE_ENABLE_DEBUG_CHECKING) != 0) == four && maker->upscale_message == four,
          std::string("U3 AMD's checker ") + (four ? "on with Log Details" : "off without Log Details"));
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12InfoQueue> messages;
    maker->read[0]->GetDevice(IID_PPV_ARGS(&device));
    if (SUCCEEDED(device.As(&messages))) {
      size_t errors = 0;
      for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
        SIZE_T bytes = 0;
        messages->GetMessage(index, nullptr, &bytes);
        std::vector<uint8_t> store(bytes);
        auto* const message = reinterpret_cast<D3D12_MESSAGE*>(store.data());
        messages->GetMessage(index, message, &bytes);
        if (message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
        if (errors++ < 5) std::printf("  [layer] %s\n", message->pDescription);
      }
      Check(errors == 0, std::string("FSR ") + version + ": the debug layer's errors: " + std::to_string(errors) + " (0)");
    } else {
      std::puts("  REPORT: no debug layer on the helper's device");
    }
  }
}

void Xess() {
  Maker* const maker = LoadMaker(L"libxess.dll");
  Addon addon;
  const uint64_t color = addon.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, nullptr);
  const uint64_t depth = addon.Texture(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT, nullptr);
  const uint64_t motion = addon.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, nullptr);
  const uint64_t output = addon.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, nullptr);
  const uint64_t exposure = addon.Texture(DXGI_FORMAT_R32_FLOAT, 1, 1, nullptr);
  for (const bool exposure_stays : {false, true}) {
    helper::Upscaler12 upscaler;
    REQUIRE_START(upscaler, addon.adapter.Get(), Folder(), bridge_api::UPSCALER_XESS);
    REQUIRE(upscaler.Open({color, depth, motion, output}, addon.fence_handle, exposure));
    const uint32_t contexts = maker->xess_contexts;
    const uint32_t starts = maker->xess_starts;
    bool ran = false;
    for (int tries = 0; !ran && tries < 500; ++tries) {
      ran = addon.Ask([&](uint64_t value) {
        helper::Request request = UpscaleRequest(2560, 1440);
        request.value = value;
        request.exposure = exposure_stays || tries == 0;
        return upscaler.Evaluate(request);
      });
      if (!ran) Sleep(10);
    }
    const uint32_t made = maker->xess_contexts - contexts;
    const uint32_t wanted_flags = (exposure_stays ? XESS_INIT_FLAG_EXPOSURE_SCALE_TEXTURE : XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE);
    Check(ran && made == (exposure_stays ? 1u : 2u) && maker->xess_starts == starts + 1 && maker->xess_built == wanted_flags && maker->xess_started == wanted_flags,
          std::string(exposure_stays ? "X2 the exposure stays: " : "X1 the exposure goes during the build: ") + std::to_string(made) + " contexts, built with flags "
              + std::to_string(maker->xess_built) + ", started with " + std::to_string(maker->xess_started) + " (" + upscaler.Status() + ")");
  }
}

void Generation() {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwMakerLibraries"};
  RegisterClassW(&window_class);
  const HWND window = CreateWindowExW(0, window_class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, window_class.hInstance, nullptr);
  REQUIRE(window != nullptr);
  Maker* const maker = LoadMaker(L"amd_fidelityfx_loader_dx12.dll");
  Addon addon;
  // Ten-bit noise as the HUD-less image; over it a panel of 50 % and solid white text in it.
  Picture hudless = Noise(DXGI_FORMAT_R10G10B10A2_UNORM, 5u);
  Picture frame = hudless;
  Picture opacity = {.width = WIDTH, .height = HEIGHT, .texel = 1};
  opacity.bytes.resize(size_t{WIDTH} * HEIGHT);
  for (UINT y = 700; y < 1300; ++y) {
    for (UINT x = 1200; x < 2400; ++x) {
      const size_t at = (size_t{y} * WIDTH) + x;
      const bool text = (x / 8) % 4 == 0;
      uint32_t word = 0;
      std::memcpy(&word, hudless.bytes.data() + (at * 4), 4);
      uint32_t shown = 0;
      for (int shift = 0; shift < 30; shift += 10) shown |= (text ? 1023u : ((((word >> shift) & 1023u) + 300u) / 2u)) << shift;
      std::memcpy(frame.bytes.data() + (at * 4), &shown, 4);
      opacity.bytes[at] = (text ? 255 : 128);
    }
  }
  auto shared = std::make_unique<bridge_api::Shared>();
  shared->fg_frame = addon.Texture(DXGI_FORMAT_R10G10B10A2_UNORM, WIDTH, HEIGHT, &frame);
  shared->fg_hudless = addon.Texture(DXGI_FORMAT_R10G10B10A2_UNORM, WIDTH, HEIGHT, &hudless);
  shared->depth = addon.Texture(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT, nullptr);
  shared->motion = addon.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, nullptr);
  const uint64_t hud_alpha = addon.Texture(DXGI_FORMAT_R8_UNORM, WIDTH, HEIGHT, &opacity);
  shared->fence = addon.fence_handle;
  shared->fg_window = reinterpret_cast<uintptr_t>(window);
  shared->fg_multiplier = 2;
  shared->fg_inputs = 1;
  shared->fg_hudless_valid = 1;
  shared->fg_hud_alpha_written = 1;
  shared->width = WIDTH;
  shared->height = HEIGHT;
  shared->fg_near = 1.f;
  shared->fg_far = 2000.f;
  std::ranges::copy(VIEW_TO_CLIP, shared->fg_view_to_clip);
  std::ranges::copy(VIEW_TO_CLIP, shared->fg_view_projection);
  auto generation = std::make_unique<helper::ProxyFrameGeneration12>();
  REQUIRE_START(*generation, addon.adapter.Get(), Folder(), bridge_api::FG_BACKEND_FSR, true);
  const auto present = [&](int count) {
    bool shown = false;
    for (int presented = 0, tries = 0; presented < count && tries < 1000; ++tries) {
      MSG message;
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
      ++shared->fg_frame_index;
      shown = addon.Ask([&](uint64_t value) {
        shared->value = value;
        return generation->Present(shared.get(), 1.f);
      });
      if (shown) {
        ++presented;
      } else {
        Sleep(10);
      }
    }
    return shown;
  };
  // The HUD's picture over the HUD-less image against the frame, in ten-bit steps, and its alpha against `wanted`.
  const auto compose = [&](const auto& wanted, const char* what) {
    if (maker->hud == nullptr) {
      Check(false, std::string(what) + ": no picture of the HUD");
      return;
    }
    const Picture hud = Read(maker->hud);
    double most = 0.;
    double alpha_off = 0.;
    for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
      std::array<uint16_t, 4> halves = {};
      std::memcpy(halves.data(), hud.bytes.data() + (at * 8), 8);
      const float alpha = DirectX::PackedVector::XMConvertHalfToFloat(halves[3]);
      uint32_t over = 0, under = 0;
      std::memcpy(&over, frame.bytes.data() + (at * 4), 4);
      std::memcpy(&under, hudless.bytes.data() + (at * 4), 4);
      for (int channel = 0; channel < 3; ++channel) {
        const double scene = static_cast<double>((under >> (channel * 10)) & 1023u);
        const double sum = (DirectX::PackedVector::XMConvertHalfToFloat(halves[channel]) * 1023.) + ((1. - alpha) * scene);
        most = std::max(most, std::abs(sum - static_cast<double>((over >> (channel * 10)) & 1023u)));
      }
      if (const double right = wanted(at); right >= 0.) alpha_off = std::max(alpha_off, std::abs(alpha - right));
    }
    Check(hud.width == WIDTH && hud.height == HEIGHT && hud.texel == 8 && most <= 1. && alpha_off <= 0.001,
          std::string(what) + ": over the HUD-less image it is " + std::to_string(most) + " steps from the frame (1), its alpha off by " + std::to_string(alpha_off) + " (0.001)");
  };
  // The picture AMD's chain presented last against `wanted`, bit for bit.
  const auto presented_is = [&](const Picture& wanted, const char* what) {
    ComPtr<ID3D12Resource> picture;
    REQUIRE(SUCCEEDED(maker->chain->GetBuffer((maker->chain->GetCurrentBackBufferIndex() + maker->pictures - 1) % maker->pictures, IID_PPV_ARGS(&picture))));
    Check(Read(picture.Get(), maker->queue).bytes == wanted.bytes, what);
  };
  constexpr uint32_t HUD_FLAGS = FFX_FRAMEGENERATION_UI_COMPOSITION_FLAG_USE_PREMUL_ALPHA;

  shared->fg_hud_alpha = hud_alpha;
  REQUIRE(generation->Open(*shared, bridge_api::VERSION));
  Check(present(3), "FSR's chain presents (" + generation->Status() + ")");
  Check(maker->pictures == 2, "G1 the chain has " + std::to_string(maker->pictures) + " pictures (2)");
  Check((maker->generation_flags & FFX_FRAMEGENERATION_ENABLE_DEBUG_CHECKING) != 0 && maker->generation_message, "U3 AMD's checker on for frame generation with Log Details");
  Check(maker->hud != nullptr && maker->hud_flags == HUD_FLAGS && maker->hud_state == FFX_API_RESOURCE_STATE_COMPUTE_READ && !maker->hudless,
        "G2 the HUD's picture registered with flags " + std::to_string(maker->hud_flags) + " in state " + std::to_string(maker->hud_state) + ", the HUD-less image " + (maker->hudless ? "beside it" : "not"));
  compose([&](size_t at) { return opacity.bytes[at] != 0 ? opacity.bytes[at] / 255. : -1.; }, "G2 the HUD's picture");
  presented_is(hudless, "G2 the chain's own picture is the HUD-less image");
  std::array<ID3D12Resource*, 3> in_turn = {maker->hud};
  for (size_t index = 1; index < in_turn.size(); ++index) {
    present(1);
    in_turn[index] = maker->hud;
  }
  Check(in_turn[1] != nullptr && in_turn[1] != in_turn[0] && in_turn[2] == in_turn[0], "G2 two pictures in turn");
  present(1);
  compose([&](size_t at) { return opacity.bytes[at] != 0 ? opacity.bytes[at] / 255. : -1.; }, "G2 the other picture");
  shared->fg_hud_alpha_written = 0;
  present(1);
  compose([&](size_t at) { return opacity.bytes[at] == 255 && at % WIDTH % 7 == 0 ? 1. : -1.; }, "G3 no opacity written");
  shared->fg_hud_alpha_written = 1;
  shared->fg_inputs = 0;
  shared->fg_hudless_valid = 0;
  present(1);
  Check(maker->hud == nullptr && maker->hud_flags == 0, "G4 a menu's frame: an empty picture is registered");
  presented_is(frame, "G4 the chain's own picture is the frame");
  shared->fg_inputs = 1;
  shared->fg_hudless_valid = 1;
  present(1);
  const bool registered = maker->hud != nullptr;
  const uint32_t waits = maker->waits;
  const ComPtr<ID3D12Resource> watched = maker->hud;
  maker->watched = watched.Get();
  shared->fg_hud_alpha = 0;
  REQUIRE(generation->Open(*shared, bridge_api::VERSION));
  Check(registered && maker->hud == nullptr && maker->waits == waits + 1 && maker->references_at_wait == 2,
        "G5 the picture is taken back and AMD's presents are waited for before it goes: " + std::to_string(maker->references_at_wait) + " references at the wait (2)");
  maker->watched = nullptr;
  present(2);
  Check(maker->hud == nullptr && maker->hudless, "G5 without the opacity: the HUD-less image, no picture");
  presented_is(frame, "G5 the chain's own picture is the frame");
  shared->fg_hud_alpha = hud_alpha;
  SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_HUD_PICTURE_REFUSED", L"2");
  REQUIRE(generation->Open(*shared, bridge_api::VERSION));
  SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_HUD_PICTURE_REFUSED", nullptr);
  const bool shown_without = present(31);
  Check(shown_without && maker->hud == nullptr && maker->hud_flags == 0 && maker->hudless, "G7 no memory for the second picture: the HUD-less image, no picture");
  Check(generation->Status().find("its HUD pictures could not be made") != std::string::npos, "G7 the menu's line: " + generation->Status());
  presented_is(frame, "G7 the chain's own picture is the frame");
  REQUIRE(generation->Open(*shared, bridge_api::VERSION));
  present(1);
  Check(maker->hud != nullptr && !maker->hudless, "G7 the next set with memory for both: the HUD's picture again");
  maker->throws = true;
  std::printf("G6 AMD throws from here on: a missing PASS line below = the process ended\n");
  const uint32_t answer = maker->generate();
  const bool shown = present(31);
  Check(answer == 3u && shown && generation->Status().find("(code 3)") != std::string::npos,
        "G6 the call back's dispatch answers " + std::to_string(answer) + " (3); Configure: " + generation->Status());
  const uint32_t chains = maker->chains;
  REQUIRE(generation->Open(*shared, bridge_api::VERSION));
  const bool shown_again = present(1);
  Check(shown_again && maker->chains == chains + 1, "G6 the wait for its presents throws: " + std::to_string(maker->chains - chains) + " new chain (1)");
  generation.reset();
  Check(true, "G6 both ends came back");
  maker->throws = false;
  generation = std::make_unique<helper::ProxyFrameGeneration12>();
  REQUIRE_START(*generation, addon.adapter.Get(), Folder(), bridge_api::FG_BACKEND_FSR, true);
  REQUIRE(generation->Open(*shared, bridge_api::VERSION));
  present(1);
  const ComPtr<ID3D12Resource> held = maker->hud;
  maker->watched = held.Get();
  maker->references_at_end = 0;
  ComPtr<ID3D12Device5> device;
  REQUIRE(SUCCEEDED(maker->queue->GetDevice(IID_PPV_ARGS(&device))));
  device->RemoveDevice();
  generation->Close();
  Check(held != nullptr && maker->references_at_end == 2,
        "G8 the device removed: AMD's chain goes before the picture: " + std::to_string(maker->references_at_end) + " references at its end (2)");
  maker->watched = nullptr;
  generation.reset();
  DestroyWindow(window);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 2 && std::strcmp(argv[1], "child") == 0) {
    if (ComPtr<ID3D12Debug> layer; SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)))) layer->EnableDebugLayer();
    switch (argv[2][0]) {
      case 'u': Upscaler(); break;
      case 'x': Xess(); break;
      default:  Generation(); break;
    }
    return failures == 0 ? 0 : 1;
  }
  wchar_t desktop_name[] = L"renodx_tw_maker_libraries";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr) {
    std::printf("NOT RUN: no desktop (%lu)\n", GetLastError());
    return NOT_RUN;
  }
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  int failed = 0;
  for (size_t index = 0; index < 3; ++index) {
    const char part = "uxg"[index];
    std::wstring command = L"\"" + path + L"\" child " + static_cast<wchar_t>(part);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = GetStdHandle(STD_INPUT_HANDLE),
                            .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child = {};
    if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) == FALSE) {
      std::printf("NOT RUN: the child did not start (%lu)\n", GetLastError());
      failed |= NOT_RUN;
      break;
    }
    DWORD code = 1;
    if (WaitForSingleObject(child.hProcess, 90000) != WAIT_OBJECT_0) {
      std::printf("FAIL: part %c still runs after 90 s: ended\n", part);
      TerminateProcess(child.hProcess, 1);
      WaitForSingleObject(child.hProcess, 5000);
    }
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    std::printf("part %c: exit %lu\n", part, code);
    if (code == NOT_RUN) {
      failed |= NOT_RUN;
    } else if (code != 0) {
      failed |= 1 << index;
    }
  }
  CloseDesktop(desktop);
  std::printf("MAKER LIBRARIES: %s\n", (failed == 0 ? std::string("ALL PASSED") : "parts not passed, as bits: " + std::to_string(failed)).c_str());
  return failed;
}
