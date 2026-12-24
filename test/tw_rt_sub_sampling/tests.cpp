// Fewer paths than pixels and the even first direction under Ray Reconstruction (rt_sub_sampling.hlsli, rt_first_ray.hlsli), on
// the card: tests.exe <pixels.dxil>
// K1 every pixel of a picture with cut blocks is written once, traced or not. K2 over a cycle each pixel traces its share of the
// frames. K3 the pattern's pixels in NVIDIA's order, by the hash two codes of their own gave (from SubSampling.h). K5 the first ray's
// numbers and direction at six pixels, from RTXPT's generator worked out by hand. Planted faults, each must be seen.
#define NOMINMAX
#include <d3d12.h>
#include <windows.h>
#include <bcrypt.h>
#include <wrl/client.h>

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
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t NONE = UINT32_MAX;
constexpr uint32_t BYTES = 64 * 1024;
constexpr uint32_t FAULT_ONE_SEED = 1;  // pixels.cs_6_5.hlsl's
constexpr uint32_t FAULT_HOLES_START = 2;
constexpr std::array<std::pair<uint32_t, const char*>, 4> RAY_FAULTS = {{{3, "the pixel packed the other way round"}, {4, "another effect"}, {5, "another vertex"}, {6, "the polar map"}}};

struct Case {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t frame = 0;
  uint32_t sub_sampling = 0;
  uint32_t part = 0;
  uint32_t fault = 0;
  std::array<uint32_t, 2> ray_pixel = {};
};

struct Share {
  const char* name;
  uint32_t x;
  uint32_t y;
  uint32_t traced;
  uint32_t Threads() const { return 64 * traced / (x * y); }
};
constexpr std::array<Share, 3> SHARES = {{{"3 of 4", 2, 2, 3}, {"1 of 2", 2, 1, 1}, {"1 of 4", 2, 2, 1}}};

struct Launch {
  std::vector<uint32_t> traced;                // a thread's pixel
  std::vector<std::array<uint32_t, 3>> holes;  // and the others it answers for
  uint32_t threads_wide = 0;
  bool idle_threads_quiet = false;
};

void Need(HRESULT result, const char* what) {
  if (FAILED(result)) {
    std::printf("FAIL setup: %s 0x%08lX\n", what, static_cast<unsigned long>(result));
    std::exit(2);
  }
}

struct Card {
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12Resource> found;
  ComPtr<ID3D12Resource> empty;
  ComPtr<ID3D12Resource> read;
  uint64_t value = 0;

  explicit Card(const std::vector<char>& code) {
    Need(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "device");
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE};
    Need(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "queue");
    Need(device->CreateCommandAllocator(queue_desc.Type, IID_PPV_ARGS(&allocator)), "allocator");
    Need(device->CreateCommandList(0, queue_desc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
    Need(list->Close(), "close");
    Need(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
    const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = sizeof(Case) / 4}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV},
    }};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> blob;
    Need(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "root blob");
    Need(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)), "root");
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(), .CS = {code.data(), code.size()}};
    Need(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)), "pipeline");
    const auto buffer = [&](D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
      const D3D12_HEAP_PROPERTIES heap = {.Type = type};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = BYTES, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                        .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
      ComPtr<ID3D12Resource> made;
      Need(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made)), "buffer");
      return made;
    };
    found = buffer(D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    empty = buffer(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    read = buffer(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    void* mapped = nullptr;
    Need(empty->Map(0, nullptr, &mapped), "map");
    std::memset(mapped, 0xFF, BYTES);
    empty->Unmap(0, nullptr);
  }

  std::vector<uint32_t> Run(const Case& data, uint32_t groups_x, uint32_t groups_y) {
    Need(allocator->Reset(), "reset");
    Need(list->Reset(allocator.Get(), pipeline.Get()), "reset list");
    const auto barrier = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      const D3D12_RESOURCE_BARRIER transition = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = found.Get(), .StateBefore = before, .StateAfter = after}};
      list->ResourceBarrier(1, &transition);
    };
    list->CopyBufferRegion(found.Get(), 0, empty.Get(), 0, BYTES);
    barrier(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRoot32BitConstants(0, sizeof(Case) / 4, &data, 0);
    list->SetComputeRootUnorderedAccessView(1, found->GetGPUVirtualAddress());
    list->Dispatch(groups_x, groups_y, 1);
    barrier(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(read.Get(), 0, found.Get(), 0, BYTES);
    Need(list->Close(), "close");
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    Need(queue->Signal(fence.Get(), ++value), "signal");
    Need(fence->SetEventOnCompletion(value, nullptr), "wait");
    std::vector<uint32_t> words(BYTES / 4);
    void* mapped = nullptr;
    Need(read->Map(0, nullptr, &mapped), "map");
    std::memcpy(words.data(), mapped, BYTES);
    read->Unmap(0, nullptr);
    return words;
  }

  // The helper's launch (rt_d3d12.hpp paths_groups).
  Launch Trace(const Share& share, uint32_t width, uint32_t height, uint32_t frame, uint32_t fault = 0) {
    Launch launch = {.threads_wide = (width + 7) / 8 * share.Threads()};
    const uint32_t blocks_high = (height + 7) / 8;
    const std::vector<uint32_t> words = Run({.width = width, .height = height, .frame = frame, .sub_sampling = share.x | (share.y << 8) | (share.traced << 16), .fault = fault},
                                            (launch.threads_wide + 63) / 64, blocks_high);
    launch.idle_threads_quiet = words[0] == NONE;
    for (uint32_t thread = 0; thread < launch.threads_wide * blocks_high; ++thread) {
      const uint32_t* const row = words.data() + 4 + (4 * thread);
      launch.traced.push_back(row[0]);
      launch.holes.push_back({row[1], row[2], row[3]});
    }
    return launch;
  }
};

// The first 16 digits of a SHA-256.
std::string Digest(std::vector<uint8_t> bytes) {
  std::array<uint8_t, 32> hash = {};
  if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes.data(), static_cast<ULONG>(bytes.size()), hash.data(), static_cast<ULONG>(hash.size())) != 0) return "none";
  std::string text;
  for (size_t byte = 0; byte < 8; ++byte) {
    text += std::format("{:02x}", hash[byte]);
  }
  return text;
}

bool K1(Card* card, uint32_t fault) {
  constexpr uint32_t WIDTH = 43;
  constexpr uint32_t HEIGHT = 21;
  bool good = true;
  for (const Share& share : SHARES) {
    for (const uint32_t frame : {0u, 1u, 2u, 3u, 5u, 8190u, 8191u}) {
      const Launch launch = card->Trace(share, WIDTH, HEIGHT, frame, fault);
      std::array<uint32_t, WIDTH * HEIGHT> written = {};
      const auto count = [&](uint32_t pixel) {
        if (pixel != NONE) ++written[((pixel >> 16) * WIDTH) + (pixel & 0xFFFFu)];
      };
      std::ranges::for_each(launch.traced, count);
      for (const std::array<uint32_t, 3>& holes : launch.holes) {
        std::ranges::for_each(holes, count);
      }
      good = good && launch.idle_threads_quiet && std::ranges::all_of(written, [](uint32_t times) { return times == 1; });
    }
  }
  return good;
}

// `frozen`: the frame's number stands still, planted.
bool K2(Card* card, bool frozen) {
  constexpr uint32_t WIDTH = 43;
  constexpr uint32_t HEIGHT = 21;
  bool good = true;
  for (const Share& share : SHARES) {
    const uint32_t cycle = share.x * share.y;
    for (const uint32_t first : {0u, 8192u - cycle}) {
      std::array<uint32_t, WIDTH * HEIGHT> traced = {};
      for (uint32_t frame = 0; frame < cycle; ++frame) {
        for (const uint32_t pixel : card->Trace(share, WIDTH, HEIGHT, first + (frozen ? 0 : frame)).traced) {
          if (pixel != NONE) ++traced[((pixel >> 16) * WIDTH) + (pixel & 0xFFFFu)];
        }
      }
      good = good && std::ranges::all_of(traced, [&](uint32_t times) { return times == share.traced; });
    }
  }
  return good;
}

bool K3(Card* card, uint32_t fault) {
  // A digest a share, over the four blocks (0, 0) (1, 0) (0, 1) (1, 1) of a 16 x 16 picture at frame 5: x and y inside the block, in the
  // threads' order (a line of two blocks, then the next).
  constexpr std::array<std::array<uint32_t, 2>, 4> BLOCKS = {{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};
  constexpr std::array<std::string_view, 3> TRACED = {"e40e1ae98685d41d", "be646baafaab3649", "5786c83be3835b1e"};
  constexpr std::array<std::string_view, 3> HOLES = {"9c62bdd6119c5963", "527e0adc85481ff5", "e87cdf3f7b03ce02"};
  bool good = true;
  for (size_t share = 0; share < SHARES.size(); ++share) {
    const Launch launch = card->Trace(SHARES[share], 16, 16, 5, fault);
    std::vector<uint8_t> traced;
    std::vector<uint8_t> holes;
    const auto add = [](std::vector<uint8_t>* bytes, uint32_t pixel) {
      if (pixel == NONE) return;
      bytes->push_back(static_cast<uint8_t>(pixel & 7u));
      bytes->push_back(static_cast<uint8_t>((pixel >> 16) & 7u));
    };
    for (const auto& block : BLOCKS) {
      for (uint32_t place = 0; place < SHARES[share].Threads(); ++place) {
        const uint32_t thread = (block[1] * launch.threads_wide) + (block[0] * SHARES[share].Threads()) + place;
        add(&traced, launch.traced[thread]);
        for (const uint32_t hole : launch.holes[thread]) {
          add(&holes, hole);
        }
      }
    }
    const std::string traced_digest = Digest(traced);
    const std::string holes_digest = Digest(holes);
    good = good && traced_digest == TRACED[share] && holes_digest == HOLES[share];
    if (fault == 0) std::printf("  %s: traced %s, holes %s\n", SHARES[share].name, traced_digest.c_str(), holes_digest.c_str());
  }
  return good;
}

bool K5(Card* card, uint32_t fault) {
  struct Known {
    std::array<uint32_t, 2> pixel;
    uint32_t frame;
    std::array<float, 5> numbers;  // u, v, the direction around +z
  };
  constexpr std::array<Known, 6> KNOWN = {{
      {{0, 0}, 0, {.06425858f, .32983154f, -.830810f, -.263129f, .490426f}},
      {{0, 0}, 1, {.61099410f, .60575533f, .162679f, .151044f, .975049f}},
      {{1, 0}, 0, {.04393691f, .21763128f, -.806393f, -.426269f, .409910f}},
      {{1919, 1079}, 5, {.56473643f, .62606287f, .098953f, .231896f, .967694f}},
      {{3839, 2159}, 8191, {.70026219f, .90691990f, .306796f, .753798f, .581089f}},
      {{3839, 2159}, 8192, {.71547443f, .02145177f, .331456f, -.897870f, .289770f}},
  }};
  bool good = true;
  for (const Known& known : KNOWN) {
    const std::vector<uint32_t> words = card->Run({.width = 3840, .height = 2160, .frame = known.frame, .part = 1, .fault = fault, .ray_pixel = known.pixel}, 1, 1);
    std::array<float, 5> numbers = {};
    std::memcpy(numbers.data(), words.data(), sizeof(numbers));
    for (size_t number = 0; number < numbers.size(); ++number) {
      // The table's digits: eight for the numbers, six for the direction.
      good = good && std::abs(numbers[number] - known.numbers[number]) <= (number < 2 ? 1e-7f : 2e-6f);
    }
    if (fault == 0) {
      std::printf("  %u, %u, frame %u: %.8f %.8f -> %.6f %.6f %.6f\n", known.pixel[0], known.pixel[1], known.frame, numbers[0], numbers[1], numbers[2], numbers[3], numbers[4]);
    }
  }
  return good;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::ifstream file(argv[1], std::ios::binary);
  Card card(std::vector<char>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
  int failed = 0;
  const auto tell = [&](bool good, const std::string& text) {
    failed += (good ? 0 : 1);
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), text.c_str());
  };
  tell(K1(&card, 0), "K1 every pixel written once");
  tell(K2(&card, false), "K2 each pixel's share of a cycle");
  tell(K3(&card, 0), "K3 the pattern's pixels and holes");
  tell(K5(&card, 0), "K5 the first ray");
  tell(!K1(&card, FAULT_HOLES_START), "planted, K1 sees it: a thread's holes from its own place on");
  tell(!K2(&card, true), "planted, K2 sees it: the frame's number stands still");
  tell(!K3(&card, FAULT_ONE_SEED), "planted, K3 sees it: one pattern for all blocks");
  for (const auto& [fault, name] : RAY_FAULTS) {
    tell(!K5(&card, fault), std::format("planted, K5 sees it: {}", name));
  }
  std::printf("%s\n", (failed == 0) ? "ALL PASS" : "FAILED");
  return (failed == 0) ? 0 : 1;
}
