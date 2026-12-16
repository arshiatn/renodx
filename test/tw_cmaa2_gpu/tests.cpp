/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * CMAA2 on the GPU (R-859; aaf2_ 11-26 checked only a CPU model, scratch aaf2_\cmaa2_edges_test.py): Attila's own chain
 * (twattila/aa_cmaa2_{prepare,edges,args,candidates,apply,resolve}.cs_5_0.hlsl, compiled by run.ps1 with the build's
 * flags) dispatched as twattila/anti_aliasing.hpp Apply does, on one 3840 x 2160 frame of grey scenes in a 18 x 26 grid
 * (centred: a flat MARGIN on all four sides, 48 / 40 px) of 192 x 64 cells (the CPU model's W x H), each with an 8-px
 * gutter that repeats the scene's border (the model's 'edge'
 * padding; CMAA2's edge test reads 2 px around a pixel): the model's 1-stop sweep (a / 2a, 400 levels 0.0005 - 8), its
 * table (12 levels x ratios 1.5 / 2 / 4) and its 10 % 1-px checker (6 levels). Every quality preset (CMAA2_THRESHOLDS
 * Low - Ultra, Extra Sharpness off) on both feeds: today's (g_aa_frame_gamma 2.2: the working copy t00^2.2) and the fixed
 * one (1: t00 as it is, aa.hlsli AaFrameLinear). The bars are run.ps1's header (set before any data):
 *  B0 the working copy aa_cmaa2_prepare writes is the feed the model assumed (t00^2.2 / t00);
 *  B1 every edge bit the edges pass stores equals the CPU model's (CMAA2.hlsl RGBToLumaForEdges :464, ComputeEdgeLuma
 *     :478, ComputeLocalContrastV / H :486-499, the edge kept when its delta minus local contrast passes the threshold
 *     :767-778) evaluated on the GPU's own working copy, outside a float32 band, nearly all of them judged;
 *  B2 the 1-stop 'found from' level per preset and feed within one sweep step of aaf2_'s printed model numbers;
 *  B3 the checker's false-edge shares = aaf2_'s printed ones (Medium);
 *  B4 the chain acts: it changes texels on every staircase whose edge it found, none on a flat scene, and none farther
 *     than 2 px from a stored edge; what it writes there lies inside the source's 3x3 range (past the frame: clamped);
 *  B5 (R-1807) the frame's outermost row / column: no texel whose 3x3 on the frame is flat changes (CMAA2's loads past
 *     the frame returned 0 before, an edge against black: a flat 0.18 corner became 0.152); the margin (1.0) is bright
 *     enough that such an edge passes every preset's threshold, on all four sides;
 *  CONTROL: B1 against the other feed's working copy must fail on every preset.
 * Argument: the folder with the six csos (run.ps1's). GPU by default; WARP with RENODX_TW_TEST_WARP=1 (tw_device.hpp).
 */

#include <windows.h>
#include <d3d11.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int SCENE_W = 192;  // cmaa2_edges_test.py W, H
constexpr int SCENE_H = 64;
constexpr int GUTTER = 8;
constexpr int CELL_W = SCENE_W + 2 * GUTTER;
constexpr int CELL_H = SCENE_H + 2 * GUTTER;
constexpr int COLUMNS = static_cast<int>(WIDTH) / CELL_W;     // 18
constexpr int ROWS = static_cast<int>(HEIGHT) / CELL_H - 1;   // 26: room for the margin
constexpr int GRID_X = (static_cast<int>(WIDTH) - COLUMNS * CELL_W) / 2;  // 48
constexpr int GRID_Y = (static_cast<int>(HEIGHT) - ROWS * CELL_H) / 2;    // 40
// B5's flat margin around the grid: its edge luma against the old loads' black (1.0, minus 0.1 local contrast) passes
// every preset's threshold on both feeds (0.18's 0.152 - 0.1 x 0.152 stayed under Low's 0.15 on today's feed).
constexpr float MARGIN = 1.f;
constexpr std::array<float, 4> THRESHOLDS = {0.15f, 0.1f, 0.07f, 0.05f};  // a copy of anti_aliasing.hpp:239 CMAA2_THRESHOLDS
constexpr std::array<const char*, 4> PRESETS = {"Low", "Medium", "High", "Ultra"};
constexpr float LOCAL_CONTRAST = 0.1f;     // anti_aliasing.hpp Apply: Extra Sharpness off
constexpr float SIMPLE_SHAPE_BLUR = 0.1f;  // the same
constexpr std::array<float, 2> FEEDS = {2.2f, 1.f};  // g_aa_frame_gamma: today (AaFrameGamma22), fixed (AaFrameLinear)
constexpr std::array<const char*, 2> FEED_NAMES = {"today (t00^2.2)", "fixed (t00)"};
constexpr int SWEEP = 400;  // np.geomspace(0.0005, 8, 400)
constexpr double SWEEP_LOW = 0.0005;
constexpr double SWEEP_HIGH = 8.0;
constexpr std::array<float, 12> LEVELS = {0.001f, 0.003f, 0.01f, 0.03f, 0.05f, 0.1f, 0.18f, 0.3f, 0.5f, 1.f, 2.f, 4.f};
constexpr std::array<float, 3> RATIOS = {1.5f, 2.f, 4.f};
constexpr std::array<float, 6> CHECKER_LEVELS = {0.1f, 0.5f, 1.f, 2.f, 4.f, 8.f};
constexpr int TABLE_FIRST = SWEEP;
constexpr int CHECKER_FIRST = TABLE_FIRST + static_cast<int>(LEVELS.size() * RATIOS.size());
constexpr int SCENE_COUNT = CHECKER_FIRST + static_cast<int>(CHECKER_LEVELS.size());
static_assert(SCENE_COUNT <= COLUMNS * ROWS);
constexpr long long DECISIONS = 2LL * SCENE_W * SCENE_H * COLUMNS * ROWS;  // B1's edge bits: right and bottom of each scene pixel
// aaf2_'s model (cmaa2_edges_out.txt): 1-stop edges found from this t00 up, per preset (Low - Ultra), today / fixed;
// the checker's false-edge share at CHECKER_LEVELS (Medium), today / fixed.
constexpr std::array<std::array<double, 2>, 4> MODEL_FOUND_FROM = {{{0.1774, 0.1649}, {0.1203, 0.0723}, {0.0878, 0.0358}, {0.0640, 0.0181}}};
constexpr std::array<std::array<float, 6>, 2> MODEL_CHECKER = {{{0.f, 0.f, 0.f, 1.f, 1.f, 1.f}, {0.f, 0.f, 0.f, 0.f, 0.f, 1.f}}};

// aa.hlsli's aa_settings: a copy of anti_aliasing.hpp:161-173 ShaderSettings (the static_assert checks only this copy).
struct Settings {
  std::array<float, 4> metrics = {1.f / WIDTH, 1.f / HEIGHT, static_cast<float>(WIDTH), static_cast<float>(HEIGHT)};
  std::array<float, 4> smaa = {};
  float cmaa2_edge_threshold = 0.f;
  float cmaa2_local_contrast = LOCAL_CONTRAST;
  float cmaa2_simple_shape_blur = SIMPLE_SHAPE_BLUR;
  float frame_gamma = 2.f;
  std::array<float, 4> smaa_subsample_indices = {};
  std::array<float, 4> dlaa_debug = {};
};
static_assert(sizeof(Settings) == 80);

enum class Kind { FLAT, STAIRCASE, CHECKER };

// A cell's scene: the staircase low / high, the checker level / level x 1.1, or flat at low.
struct Scene {
  Kind kind = Kind::FLAT;
  float low = 0.18f;
  float high = 0.18f;
};

int failures = 0;

#define CHECK(condition, ...)              \
  do {                                     \
    if (!(condition)) {                    \
      std::printf("FAIL: " __VA_ARGS__);   \
      std::printf("\n");                   \
      ++failures;                          \
    }                                      \
  } while (false)

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: cmaa2_gpu.exe <the folder with the six aa_cmaa2_*.cso>\n");
    return 2;
  }
  try {
    const std::filesystem::path csos = argv[1];
    const auto must = [](HRESULT result, const char* what) {
      if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed: " + std::to_string(result));
    };
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");

    const auto shader = [&](const char* name) {
      std::ifstream file(csos / (std::string(name) + ".cso"), std::ios::binary);
      if (!file) throw std::runtime_error(std::string("no ") + name + ".cso");
      const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      ComPtr<ID3D11ComputeShader> made;
      must(device->CreateComputeShader(code.data(), code.size(), nullptr, made.GetAddressOf()), name);
      return made;
    };
    const auto prepare = shader("aa_cmaa2_prepare");
    const auto edges = shader("aa_cmaa2_edges");
    const auto args = shader("aa_cmaa2_args");
    const auto candidates = shader("aa_cmaa2_candidates");
    const auto apply = shader("aa_cmaa2_apply");
    const auto resolve = shader("aa_cmaa2_resolve");

    // cmaa2_edges_test.py staircase: inside = x < W / 3 + y / 3.
    const auto inside = [](int x, int y) { return x < SCENE_W / 3.0 + y / 3.0; };
    // The scenes, row by row (cells past SCENE_COUNT: flat; around the grid: the flat MARGIN).
    std::vector<Scene> scenes(COLUMNS * ROWS);
    for (int index = 0; index < SWEEP; ++index) {
      const auto level = static_cast<float>(SWEEP_LOW * std::pow(SWEEP_HIGH / SWEEP_LOW, index / (SWEEP - 1.0)));
      scenes[index] = {.kind = Kind::STAIRCASE, .low = level, .high = 2.f * level};
    }
    for (size_t level = 0; level < LEVELS.size(); ++level) {
      for (size_t ratio = 0; ratio < RATIOS.size(); ++ratio) {
        scenes[TABLE_FIRST + level * RATIOS.size() + ratio] = {.kind = Kind::STAIRCASE, .low = LEVELS[level],
                                                               .high = LEVELS[level] * RATIOS[ratio]};
      }
    }
    for (size_t level = 0; level < CHECKER_LEVELS.size(); ++level) {
      scenes[CHECKER_FIRST + level] = {.kind = Kind::CHECKER, .low = CHECKER_LEVELS[level], .high = CHECKER_LEVELS[level] * 1.1f};
    }
    // The frame t00 as the tone mapper writes it (RGBA16F, linear grey), and the halves' values.
    std::vector<uint16_t> frame(static_cast<size_t>(WIDTH) * HEIGHT * 4);
    std::vector<float> frame_values(static_cast<size_t>(WIDTH) * HEIGHT);
    for (int y = 0; y < static_cast<int>(HEIGHT); ++y) {
      for (int x = 0; x < static_cast<int>(WIDTH); ++x) {
        const int grid_x = x - GRID_X;
        const int grid_y = y - GRID_Y;
        const bool on_grid = grid_x >= 0 && grid_y >= 0 && grid_x < COLUMNS * CELL_W && grid_y < ROWS * CELL_H;
        const Scene scene = (on_grid ? scenes[(grid_y / CELL_H) * COLUMNS + grid_x / CELL_W] : Scene{.low = MARGIN, .high = MARGIN});
        const int local_x = std::clamp(grid_x % CELL_W - GUTTER, 0, SCENE_W - 1);
        const int local_y = std::clamp(grid_y % CELL_H - GUTTER, 0, SCENE_H - 1);
        float value = scene.low;
        if (scene.kind == Kind::STAIRCASE && inside(local_x, local_y)) {
          value = scene.high;
        } else if (scene.kind == Kind::CHECKER && (local_x + local_y) % 2 != 0) {
          value = scene.high;
        }
        const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(value);
        const size_t pixel = static_cast<size_t>(y) * WIDTH + x;
        frame[pixel * 4 + 0] = half;
        frame[pixel * 4 + 1] = half;
        frame[pixel * 4 + 2] = half;
        frame[pixel * 4 + 3] = DirectX::PackedVector::XMConvertFloatToHalf(1.f);
        frame_values[pixel] = DirectX::PackedVector::XMConvertHalfToFloat(half);
      }
    }

    // anti_aliasing.hpp CreateObjects' CMAA2 resources (its sizes: the DX11 sample's).
    const auto texture = [&](UINT width, UINT height, DXGI_FORMAT format, const void* initial, ComPtr<ID3D11Texture2D>* made,
                             ComPtr<ID3D11UnorderedAccessView>* uav, ComPtr<ID3D11ShaderResourceView>* srv) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = initial, .SysMemPitch = width * 8};
      must(device->CreateTexture2D(&desc, (initial != nullptr ? &data : nullptr), made->GetAddressOf()), "CreateTexture2D");
      must(device->CreateUnorderedAccessView(made->Get(), nullptr, uav->GetAddressOf()), "CreateUnorderedAccessView");
      if (srv != nullptr) {
        must(device->CreateShaderResourceView(made->Get(), nullptr, srv->GetAddressOf()), "CreateShaderResourceView");
      }
    };
    const auto buffer = [&](UINT count, UINT stride, bool raw, UINT extra_flags, const void* initial,
                            ComPtr<ID3D11UnorderedAccessView>* uav, ComPtr<ID3D11Buffer>* made) {
      const D3D11_BUFFER_DESC desc = {
          .ByteWidth = count * stride,
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
          .MiscFlags = (raw ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) | extra_flags,
          .StructureByteStride = (raw ? 0 : stride),
      };
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = initial};
      must(device->CreateBuffer(&desc, (initial != nullptr ? &data : nullptr), made->GetAddressOf()), "CreateBuffer");
      const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {
          .Format = (raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN),
          .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
          .Buffer = {.FirstElement = 0, .NumElements = (raw ? count * stride / 4 : count),
                     .Flags = static_cast<UINT>(raw ? D3D11_BUFFER_UAV_FLAG_RAW : 0)},
      };
      must(device->CreateUnorderedAccessView(made->Get(), &view, uav->GetAddressOf()), "CreateUnorderedAccessView");
    };
    const UINT half_width = (WIDTH + 1) / 2;
    const UINT pixels = WIDTH * HEIGHT;
    constexpr std::array<UINT, 16> ZEROS = {};
    ComPtr<ID3D11Texture2D> color, work, result, edge_texture, heads;
    ComPtr<ID3D11UnorderedAccessView> color_uav, work_uav, result_uav;
    ComPtr<ID3D11ShaderResourceView> color_srv, work_srv;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 7> storage;
    std::array<ComPtr<ID3D11Buffer>, 5> storage_buffers;
    texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, frame.data(), &color, &color_uav, &color_srv);
    texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, &work, &work_uav, &work_srv);
    texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, &result, &result_uav, nullptr);
    texture(half_width, HEIGHT, DXGI_FORMAT_R8_UINT, nullptr, &edge_texture, &storage[0], nullptr);
    buffer(pixels / 4, 4, false, 0, nullptr, &storage[1], &storage_buffers[0]);
    buffer((pixels + 3) / 6, 4, false, 0, nullptr, &storage[2], &storage_buffers[1]);
    buffer(pixels / 2, 8, false, 0, nullptr, &storage[3], &storage_buffers[2]);
    texture(half_width, (HEIGHT + 1) / 2, DXGI_FORMAT_R32_UINT, nullptr, &heads, &storage[4], nullptr);
    buffer(16, 4, true, 0, ZEROS.data(), &storage[5], &storage_buffers[3]);
    buffer(4, 4, true, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, nullptr, &storage[6], &storage_buffers[4]);
    ID3D11Buffer* const arguments = storage_buffers[4].Get();
    ComPtr<ID3D11Buffer> settings_buffer;
    const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(Settings), .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    must(device->CreateBuffer(&settings_desc, nullptr, settings_buffer.GetAddressOf()), "CreateBuffer (settings)");

    // A texture's texels, rows packed.
    const auto read = [&](ID3D11Texture2D* source, UINT bytes_per_texel) {
      D3D11_TEXTURE2D_DESC desc = {};
      source->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> staging;
      must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "CreateTexture2D (staging)");
      context->CopyResource(staging.Get(), source);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
      const size_t row_bytes = static_cast<size_t>(desc.Width) * bytes_per_texel;
      std::vector<uint8_t> texels(row_bytes * desc.Height);
      for (UINT row = 0; row < desc.Height; ++row) {
        std::memcpy(texels.data() + row * row_bytes, static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(row) * mapped.RowPitch,
                    row_bytes);
      }
      context->Unmap(staging.Get(), 0);
      return texels;
    };

    // anti_aliasing.hpp Apply's bind: SRVs off, the UAVs, the SRVs.
    constexpr UINT SRV_COUNT = 2;
    constexpr UINT UAV_COUNT = 8;
    constexpr std::array<UINT, UAV_COUNT> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
    constexpr std::array<ID3D11ShaderResourceView*, SRV_COUNT> NO_VIEWS = {};
    const auto bind = [&](ID3D11ComputeShader* compute, std::array<ID3D11ShaderResourceView*, SRV_COUNT> views,
                          std::array<ID3D11UnorderedAccessView*, UAV_COUNT> uavs) {
      context->CSSetShader(compute, nullptr, 0);
      context->CSSetShaderResources(0, SRV_COUNT, NO_VIEWS.data());
      context->CSSetUnorderedAccessViews(0, UAV_COUNT, uavs.data(), KEEP_COUNTS.data());
      context->CSSetShaderResources(0, SRV_COUNT, views.data());
    };
    context->CSSetConstantBuffers(0, 1, settings_buffer.GetAddressOf());
    const UINT groups_x = (WIDTH + 7) / 8;
    const UINT groups_y = (HEIGHT + 7) / 8;

    // B1: the model's edge bits (right: bit 1, bottom: bit 2 of CMAA2.hlsl PackEdges) on `luma` against `nibbles` over
    // every cell's scene. The band (ours): 1e-5 x (1 + the pixels' luma), ~80 float ulps for the GPU's sqrt / dot
    // order against ours; a decision that close to the threshold is counted apart, not judged.
    struct Agreement {
      long long judged = 0;
      long long mismatches = 0;
      long long in_band = 0;
    };
    const auto agree = [&](const std::vector<float>& luma, const std::vector<uint8_t>& nibbles, float threshold) {
      const auto at = [&](int x, int y) { return luma[static_cast<size_t>(y) * WIDTH + x]; };
      const auto right = [&](int x, int y) { return std::abs(at(x, y) - at(x + 1, y)); };
      const auto bottom = [&](int x, int y) { return std::abs(at(x, y) - at(x, y + 1)); };
      Agreement agreement;
      for (int cell = 0; cell < COLUMNS * ROWS; ++cell) {
        const int origin_x = GRID_X + (cell % COLUMNS) * CELL_W + GUTTER;
        const int origin_y = GRID_Y + (cell / COLUMNS) * CELL_H + GUTTER;
        for (int y = origin_y; y < origin_y + SCENE_H; ++y) {
          for (int x = origin_x; x < origin_x + SCENE_W; ++x) {
            const float contrast_x = LOCAL_CONTRAST * std::max({bottom(x, y - 1), bottom(x, y), bottom(x + 1, y - 1), bottom(x + 1, y)});
            const float contrast_y = LOCAL_CONTRAST * std::max({right(x - 1, y), right(x, y), right(x - 1, y + 1), right(x, y + 1)});
            const float band = 1e-5f * (1.f + std::max({at(x, y), at(x + 1, y), at(x, y + 1)}));
            const uint8_t stored = nibbles[static_cast<size_t>(y) * WIDTH + x];
            for (const auto& [margin, bit] : {std::pair{right(x, y) - contrast_x - threshold, 1u}, std::pair{bottom(x, y) - contrast_y - threshold, 2u}}) {
              if (std::abs(margin) <= band) {
                ++agreement.in_band;
                continue;
              }
              ++agreement.judged;
              if ((margin > 0.f) != ((stored & bit) != 0)) {
                ++agreement.mismatches;
              }
            }
          }
        }
      }
      return agreement;
    };

    for (size_t preset = 0; preset < THRESHOLDS.size(); ++preset) {
      std::array<std::vector<float>, FEEDS.size()> lumas;
      std::array<std::vector<uint8_t>, FEEDS.size()> stored_edges;
      for (size_t feed = 0; feed < FEEDS.size(); ++feed) {
        const Settings settings = {.cmaa2_edge_threshold = THRESHOLDS[preset], .frame_gamma = FEEDS[feed]};
        context->UpdateSubresource(settings_buffer.Get(), 0, nullptr, &settings, 0, 0);
        // anti_aliasing.hpp Apply's CMAA2 passes: the working copy (read here as the edges pass sees it), the edges and
        // candidates, the arguments, the shapes, the arguments again, the deferred colours into the working copy, back.
        bind(prepare.Get(), {color_srv.Get()}, {work_uav.Get()});
        context->Dispatch(groups_x, groups_y, 1);
        const auto prepared = read(work.Get(), 8);
        std::array<ID3D11UnorderedAccessView*, UAV_COUNT> uavs = {};
        for (size_t index = 0; index < storage.size(); ++index) {
          uavs[index + 1] = storage[index].Get();
        }
        bind(edges.Get(), {work_srv.Get()}, uavs);
        context->Dispatch((WIDTH + 27) / 28, (HEIGHT + 27) / 28, 1);
        context->CSSetShader(args.Get(), nullptr, 0);
        context->Dispatch(2, 1, 1);
        context->CSSetShader(candidates.Get(), nullptr, 0);
        context->DispatchIndirect(arguments, 0);
        context->CSSetShader(args.Get(), nullptr, 0);
        context->Dispatch(1, 2, 1);
        uavs[0] = work_uav.Get();
        bind(apply.Get(), {}, uavs);
        context->DispatchIndirect(arguments, 0);
        bind(resolve.Get(), {work_srv.Get(), color_srv.Get()}, {result_uav.Get()});
        context->Dispatch(groups_x, groups_y, 1);
        bind(nullptr, {}, {});
        const auto packed_edges = read(edge_texture.Get(), 1);
        const auto resolved = read(result.Get(), 8);

        // B0: the working copy against the feed (t00^2.2 / t00, grey through BT.2020 stays grey): within 2^-10 relative
        // + 2^-24, one RGBA16F ULP (D3D11.3 3.2.2: float32 -> float16 rounds toward zero). No headroom for pow / the
        // matrix: 12-07 measured 0.989 of the bar.
        std::vector<float>& luma = lumas[feed];
        luma.resize(pixels);
        double prepare_worst = 0.0;
        for (size_t pixel = 0; pixel < pixels; ++pixel) {
          const double expected = (FEEDS[feed] == 1.f ? frame_values[pixel] : std::pow(static_cast<double>(frame_values[pixel]), 2.2));
          std::array<float, 3> channels = {};
          for (size_t channel = 0; channel < 3; ++channel) {
            uint16_t half = 0;
            std::memcpy(&half, prepared.data() + pixel * 8 + channel * 2, 2);
            channels[channel] = DirectX::PackedVector::XMConvertHalfToFloat(half);
            prepare_worst = std::max(prepare_worst, std::abs(channels[channel] - expected) / (std::ldexp(expected, -10) + std::ldexp(1.0, -24)));
          }
          // CMAA2.hlsl RGBToLumaForEdges :464 on the working copy (as LoadSourceColor reads it).
          luma[pixel] = std::sqrt(channels[0]) * 0.299f + std::sqrt(channels[1]) * 0.587f + std::sqrt(channels[2]) * 0.114f;
        }
        CHECK(prepare_worst <= 1.0, "%s %s: the working copy is %.3g x the bar off the feed", PRESETS[preset], FEED_NAMES[feed],
              prepare_worst);

        // The edge bits per pixel (two pixels per R8_UINT texel: CMAA2.hlsl :844-845).
        std::vector<uint8_t>& nibbles = stored_edges[feed];
        nibbles.resize(pixels);
        for (size_t pixel = 0; pixel < pixels; ++pixel) {
          const size_t x = pixel % WIDTH;
          const uint8_t byte = packed_edges[(pixel / WIDTH) * half_width + x / 2];
          nibbles[pixel] = ((x & 1) != 0 ? (byte >> 4) : (byte & 0xF));
        }
        const Agreement agreement = agree(luma, nibbles, THRESHOLDS[preset]);
        std::printf("%-6s %-16s working copy %.3g of its bar; edge bits %lld judged, %lld off the model, %lld in the band\n",
                    PRESETS[preset], FEED_NAMES[feed], prepare_worst, agreement.judged, agreement.mismatches, agreement.in_band);
        CHECK(agreement.mismatches == 0, "%s %s: %lld edge bits off the CPU model", PRESETS[preset], FEED_NAMES[feed],
              agreement.mismatches);
        CHECK(agreement.judged >= DECISIONS - DECISIONS / 1000, "%s %s: only %lld of %lld edge bits judged", PRESETS[preset],
              FEED_NAMES[feed], agreement.judged, DECISIONS);

        // The share of a staircase's edge found (cmaa2_edges_test.py found: its right / bottom edges' bits).
        const auto found = [&](int cell) {
          const int origin_x = GRID_X + (cell % COLUMNS) * CELL_W + GUTTER;
          const int origin_y = GRID_Y + (cell / COLUMNS) * CELL_H + GUTTER;
          long long truth = 0;
          long long hit = 0;
          for (int y = 0; y < SCENE_H; ++y) {
            for (int x = 0; x < SCENE_W; ++x) {
              const uint8_t stored = nibbles[static_cast<size_t>(origin_y + y) * WIDTH + origin_x + x];
              if (x + 1 < SCENE_W && inside(x, y) != inside(x + 1, y)) {
                ++truth;
                hit += stored & 1u;
              }
              if (y + 1 < SCENE_H && inside(x, y) != inside(x, y + 1)) {
                ++truth;
                hit += (stored >> 1) & 1u;
              }
            }
          }
          return static_cast<double>(hit) / static_cast<double>(truth);
        };
        // B2: the lowest sweep level whose 1-stop edge is found (> 0.99), as the model's min(ok).
        double found_from = INFINITY;
        for (int cell = 0; cell < SWEEP; ++cell) {
          if (found(cell) > 0.99) {
            found_from = std::min(found_from, static_cast<double>(scenes[cell].low));
          }
        }
        const double step = std::pow(SWEEP_HIGH / SWEEP_LOW, 1.0 / (SWEEP - 1));
        const double record = MODEL_FOUND_FROM[preset][feed];
        std::printf("  1-stop edges found from t00 %.4f up (aaf2_'s model %.4f; one sweep step x%.4f)\n", found_from, record, step);
        CHECK(found_from <= record * step * 1.0001 && found_from >= record / step / 1.0001,
              "%s %s: 1-stop edges found from %.4f, the model %.4f", PRESETS[preset], FEED_NAMES[feed], found_from, record);
        std::printf("  share of the staircase edge found (x1.5 / x2 / x4):\n");
        for (size_t level = 0; level < LEVELS.size(); ++level) {
          std::printf("    %-6g", LEVELS[level]);
          for (size_t ratio = 0; ratio < RATIOS.size(); ++ratio) {
            std::printf("  %4.2f", found(static_cast<int>(TABLE_FIRST + level * RATIOS.size() + ratio)));
          }
          std::printf("\n");
        }

        // B3 (Medium, as the model): the checker's interior (2 px in) right / bottom bits.
        if (THRESHOLDS[preset] == 0.1f) {
          for (size_t level = 0; level < CHECKER_LEVELS.size(); ++level) {
            const int cell = CHECKER_FIRST + static_cast<int>(level);
            const int origin_x = GRID_X + (cell % COLUMNS) * CELL_W + GUTTER;
            const int origin_y = GRID_Y + (cell / COLUMNS) * CELL_H + GUTTER;
            long long bits = 0;
            long long counted = 0;
            for (int y = 2; y < SCENE_H - 2; ++y) {
              for (int x = 2; x < SCENE_W - 2; ++x) {
                const uint8_t stored = nibbles[static_cast<size_t>(origin_y + y) * WIDTH + origin_x + x];
                bits += (stored & 1u) + ((stored >> 1) & 1u);
                counted += 2;
              }
            }
            const double share = static_cast<double>(bits) / static_cast<double>(counted);
            std::printf("  checker level %-4g: false edges %.2f (model %.2f)\n", CHECKER_LEVELS[level], share,
                        MODEL_CHECKER[feed][level]);
            CHECK(std::abs(share - MODEL_CHECKER[feed][level]) <= 0.01, "%s checker %g: false edges %.2f, the model %.2f",
                  FEED_NAMES[feed], CHECKER_LEVELS[level], share, MODEL_CHECKER[feed][level]);
          }
        }

        // B4: what the chain changed (the result's bits against t00's), and what it wrote there: finite and inside its
        // 3x3 neighbourhood's [min, max] in t00 (CMAA2's blends are convex in the working copy, prepare / resolve
        // monotone; past the frame the frame's own edge texel, as CMAA2.hlsl LoadSourceColor clamps since R-1807),
        // widened by the deferred colour's R11G11B10 store (CMAA2.hlsl Pack_R11G11B10_FLOAT: f32tof16, then blue
        // rounded to 5 mantissa bits, 2^-6 + 2^-10 relative) and the working copy's and result's RGBA16F stores (2^-10
        // relative each, D3D11.3 3.2.2), 2^-24 under the halves' normals.
        constexpr double BLEND_SLACK = 1.0 / 64.0 + 3.0 / 1024.0;
        long long changed = 0;
        long long distant = 0;
        long long outside = 0;
        std::array<long long, 4> frame_edge = {};
        double outside_worst = 0.0;
        std::vector<int> changed_per_cell(COLUMNS * ROWS, 0);
        for (int y = 0; y < static_cast<int>(HEIGHT); ++y) {
          for (int x = 0; x < static_cast<int>(WIDTH); ++x) {
            const size_t pixel = static_cast<size_t>(y) * WIDTH + x;
            if (std::memcmp(resolved.data() + pixel * 8, frame.data() + pixel * 4, 8) == 0) continue;
            ++changed;
            double low = INFINITY;
            double high = 0.0;
            for (int ny = y - 1; ny <= y + 1; ++ny) {
              for (int nx = x - 1; nx <= x + 1; ++nx) {
                const int clamped_x = std::clamp(nx, 0, static_cast<int>(WIDTH) - 1);
                const int clamped_y = std::clamp(ny, 0, static_cast<int>(HEIGHT) - 1);
                const double neighbour = frame_values[static_cast<size_t>(clamped_y) * WIDTH + clamped_x];
                low = std::min(low, neighbour);
                high = std::max(high, neighbour);
              }
            }
            // B5: a texel of the outermost row / column (left, top, right, bottom; a corner counts twice) whose 3x3 on
            // the frame is flat.
            if (low == high) {
              frame_edge[0] += (x == 0);
              frame_edge[1] += (y == 0);
              frame_edge[2] += (x == static_cast<int>(WIDTH) - 1);
              frame_edge[3] += (y == static_cast<int>(HEIGHT) - 1);
            }
            const double lowest = low * (1.0 - BLEND_SLACK) - std::ldexp(1.0, -24);
            const double highest = high * (1.0 + BLEND_SLACK) + std::ldexp(1.0, -24);
            for (size_t channel = 0; channel < 3; ++channel) {
              uint16_t half = 0;
              std::memcpy(&half, resolved.data() + pixel * 8 + channel * 2, 2);
              const double value = DirectX::PackedVector::XMConvertHalfToFloat(half);
              if (!(value >= lowest && value <= highest)) {
                ++outside;
                outside_worst = std::max(outside_worst, std::isfinite(value) ? std::max(lowest - value, value - highest) / high : INFINITY);
              }
            }
            bool near_edge = false;
            for (int dy = -2; dy <= 2 && !near_edge; ++dy) {
              for (int dx = -2; dx <= 2 && !near_edge; ++dx) {
                const int nx = x + dx;
                const int ny = y + dy;
                near_edge = nx >= 0 && ny >= 0 && nx < static_cast<int>(WIDTH) && ny < static_cast<int>(HEIGHT)
                            && nibbles[static_cast<size_t>(ny) * WIDTH + nx] != 0;
              }
            }
            if (!near_edge) {
              ++distant;
            }
            const int grid_x = x - GRID_X;
            const int grid_y = y - GRID_Y;
            const int local_x = grid_x % CELL_W - GUTTER;
            const int local_y = grid_y % CELL_H - GUTTER;
            if (grid_x >= 0 && grid_y >= 0 && grid_x / CELL_W < COLUMNS && grid_y / CELL_H < ROWS && local_x >= 0
                && local_x < SCENE_W && local_y >= 0 && local_y < SCENE_H) {
              ++changed_per_cell[(grid_y / CELL_H) * COLUMNS + grid_x / CELL_W];
            }
          }
        }
        int idle = 0;
        int flat_changed = 0;
        for (int cell = 0; cell < COLUMNS * ROWS; ++cell) {
          if (scenes[cell].kind == Kind::STAIRCASE && found(cell) >= 0.99 && changed_per_cell[cell] == 0) {
            ++idle;
          }
          if (scenes[cell].kind == Kind::FLAT && changed_per_cell[cell] != 0) {
            ++flat_changed;
          }
        }
        std::printf("  blended: %lld texels, %lld farther than 2 px from an edge bit, %lld channels outside their 3x3 range "
                    "(worst %.3g of its max past it); staircases found but untouched %d, flat scenes touched %d\n",
                    changed, distant, outside, outside_worst, idle, flat_changed);
        CHECK(distant == 0 && outside == 0 && idle == 0 && flat_changed == 0,
              "%s %s: the chain's changes (distant %lld, outside %lld, idle %d, flat %d)", PRESETS[preset], FEED_NAMES[feed],
              distant, outside, idle, flat_changed);
        std::printf("  frame edge: flat texels changed left %lld, top %lld, right %lld, bottom %lld; corners (of t00 %.4f)",
                    frame_edge[0], frame_edge[1], frame_edge[2], frame_edge[3], MARGIN);
        for (const size_t corner : {size_t{0}, size_t{WIDTH - 1}, size_t{pixels - WIDTH}, size_t{pixels - 1}}) {
          uint16_t half = 0;
          std::memcpy(&half, resolved.data() + corner * 8, 2);
          std::printf(" %.4f", DirectX::PackedVector::XMConvertHalfToFloat(half));
        }
        std::printf("\n");
        const long long frame_edge_all = frame_edge[0] + frame_edge[1] + frame_edge[2] + frame_edge[3];
        CHECK(frame_edge_all == 0, "%s %s: %lld flat texels of the frame's outermost row / column changed", PRESETS[preset],
              FEED_NAMES[feed], frame_edge_all);
      }
      // CONTROL: today's stored edges against the model on the fixed feed's working copy must disagree.
      const Agreement control = agree(lumas[1], stored_edges[0], THRESHOLDS[preset]);
      std::printf("%-6s CONTROL (today's edges, the model on the fixed working copy): %lld bits off (%s)\n", PRESETS[preset],
                  control.mismatches, control.mismatches > 0 ? "caught" : "NOT CAUGHT");
      CHECK(control.mismatches > 0, "%s: the control was not caught", PRESETS[preset]);
    }
    if (failures != 0) {
      std::printf("FAIL tw_cmaa2_gpu: %d\n", failures);
      return 1;
    }
    std::printf("PASS tw_cmaa2_gpu\n");
    return 0;
  } catch (const std::exception& error) {
    std::printf("FAIL tw_cmaa2_gpu: %s\n", error.what());
    return 1;
  }
}
