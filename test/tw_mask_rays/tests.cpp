/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's alpha test and micromaps on the game's own masks (bridge v67), against the CPU's bilinear read of mip 0: the add-on's
// page writer and the bridge as they ship, the real helper beside this exe. Eight cards of 2 x 32 x 32 triangles stand 1.5 m over
// a flat ground of 3840 x 2160 pixels, the sun straight above, so that each pixel's sun ray reads one place of one mask; each mask
// has a format, a channel, a cut-off, a side and address modes of its own (MASKS). Bars:
//   rays    every ray that is not within the card's sampling error of the cut-off (8 bits of a texel [D3D11.3 7.18.7], one code
//           of the format's) has the CPU's answer; under 2 % are left out. In every frame from the first whole mask on.
//   bakes   once the helper baked its micromaps (cells gpu, cpu) the picture is the same bit for bit as before them, and the
//           cards that can have any have one: all but the one with two address modes.
//   CONTROLS  the clamped mask read as wrapped, the kept-below one as kept-above, each red mask by its next channel: each wrong
//           on more than 2 % of its rays.
// Cells: gpu, cpu (the baker), moving (the cards captured every frame: no micromaps, their cut-offs by the units' way), still (gpu,
// nothing captured after the first request: a view without soldiers).
#include "../no_dialogs.hpp"

#include <d3d11_4.h>
#include <dxgi1_6.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/hit_texture_pages.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW mask rays test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {
namespace bridge_api = twattila::dlaa_bridge;
namespace hit = twattila::hit_textures;
using Microsoft::WRL::ComPtr;

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t COLUMNS = 4;
constexpr uint32_t ROWS = 2;
constexpr uint32_t CELL_WIDTH = WIDTH / COLUMNS;
constexpr uint32_t CELL_HEIGHT = HEIGHT / ROWS;
constexpr uint32_t MARGIN = 40;  // pixels of a cell round its card
constexpr float PIXEL = 1.f / 256.f;  // metres
constexpr uint32_t QUADS = 32;
constexpr uint32_t CARD_VERTICES = QUADS * QUADS * 6;
constexpr uint32_t FRAMES = 240;
constexpr uint32_t BAKES_FROM = 60;  // Opacity Micromaps off until then: the rays' own tests alone make the picture
constexpr DWORD FRAME_MS = 55;  // the helper says how many meshes it baked once in 10 s
constexpr double LEFT_OUT = .02;
constexpr double CONTROL_WRONG = .02;

[[noreturn]] void End(const char* what, HRESULT result = S_OK) {
  std::printf("FAIL: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::fflush(stdout);
  std::_Exit(3);
}
void Check(HRESULT result, const char* what) {
  if (FAILED(result)) End(what, result);
}

enum Address : uint32_t { WRAP, MIRROR, CLAMP, BORDER };  // D3D's modes - 1

struct Mask {
  const char* name = "";
  DXGI_FORMAT format = DXGI_FORMAT_R8_UNORM;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t channel = 0;
  float cutoff = 0.5f;
  bool kept_below = false;
  Address address_u = WRAP;
  Address address_v = WRAP;
  std::array<float, 4> uv = {0.f, 0.f, 1.f, 1.f};  // the card's first and last corner
};
constexpr std::array<Mask, COLUMNS * ROWS> MASKS = {{
    {.name = "BC3, alpha at 0.376", .format = DXGI_FORMAT_BC3_UNORM, .width = 1024, .height = 4096, .channel = 3, .cutoff = 0.376f},
    {.name = "RGBA8, green at or below 0.3", .format = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 1024, .height = 1024, .channel = 1, .cutoff = 0.3f, .kept_below = true},
    {.name = "R8 at 0.5", .width = 512, .height = 512},
    {.name = "BGRA8, red, clamped", .format = DXGI_FORMAT_B8G8R8A8_UNORM, .width = 256, .height = 256, .channel = 0, .address_u = CLAMP, .address_v = CLAMP, .uv = {-0.25f, -0.25f, 1.25f, 1.25f}},
    {.name = "R8, mirrored, 0.2", .width = 512, .height = 256, .cutoff = 0.2f, .address_u = MIRROR, .address_v = MIRROR, .uv = {-1.f, 0.f, 2.f, 2.f}},
    {.name = "RGBA8, blue, border", .format = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 512, .height = 512, .channel = 2, .cutoff = 0.4f, .address_u = BORDER, .address_v = BORDER, .uv = {-0.25f, -0.25f, 1.25f, 1.25f}},
    {.name = "R8, clamped and wrapped", .width = 256, .height = 512, .address_u = CLAMP, .address_v = WRAP, .uv = {-0.5f, 0.f, 1.5f, 3.f}},
    {.name = "R8, wrapped twice, 0.8", .width = 2048, .height = 2048, .cutoff = 0.8f, .uv = {0.f, 0.f, 2.f, 2.f}},
}};

// A channel's value the texture is made of: blobs of a few sizes with noise on them, another pattern each channel.
float Wanted(const Mask& mask, uint32_t x, uint32_t y, uint32_t channel) {
  const float u = 6.2831853f * static_cast<float>(x) / static_cast<float>(mask.width);
  const float v = 6.2831853f * static_cast<float>(y) / static_cast<float>(mask.height);
  const auto phase = static_cast<float>(channel) * 1.7f;
  const uint32_t noise = ((x * 73856093u) ^ (y * 19349663u) ^ ((channel + 1) * 83492791u)) * 2654435761u >> 24;
  const float blobs = (0.28f * std::sin((5.f * u) + phase) * std::cos(4.f * v)) + (0.2f * std::sin((11.f * v) - (9.f * u) + (2.f * phase)));
  return std::clamp(0.5f + blobs + (((static_cast<float>(noise) / 255.f) - 0.5f) * 0.12f), 0.f, 1.f);
}

// The texture's bytes, and what they hold in each channel (`held`: a float a texel and channel).
struct Made {
  std::vector<uint8_t> bytes;
  uint32_t pitch = 0;
  std::array<std::vector<float>, 4> held;
};
Made Make(const Mask& mask) {
  Made made;
  for (auto& channel : made.held) channel.resize(size_t{mask.width} * mask.height);
  if (mask.format == DXGI_FORMAT_BC3_UNORM) {
    made.pitch = mask.width / 4 * 16;
    made.bytes.resize(size_t{made.pitch} * (mask.height / 4));
    for (uint32_t block_y = 0; block_y < mask.height / 4; ++block_y) {
      for (uint32_t block_x = 0; block_x < mask.width / 4; ++block_x) {
        std::array<float, 16> wanted = {};
        for (uint32_t texel = 0; texel < 16; ++texel) wanted[texel] = Wanted(mask, (block_x * 4) + (texel % 4), (block_y * 4) + (texel / 4), 3) * 255.f;
        const auto high = static_cast<uint8_t>(std::min(std::lround(std::ranges::max(wanted)) + 1, 255l));
        const auto low = static_cast<uint8_t>(std::min<long>(std::lround(std::ranges::min(wanted)), high - 1));
        std::array<float, 8> palette = {static_cast<float>(high), static_cast<float>(low)};
        for (uint32_t step = 1; step < 7; ++step) palette[step + 1] = ((static_cast<float>(7 - step) * high) + (static_cast<float>(step) * low)) / 7.f;
        uint64_t indices = 0;
        for (uint32_t texel = 0; texel < 16; ++texel) {
          const auto nearest = static_cast<uint64_t>(std::ranges::min_element(palette, {}, [&](float value) { return std::abs(value - wanted[texel]); }) - palette.begin());
          indices |= nearest << (texel * 3);
          made.held[3][(((size_t{block_y} * 4) + (texel / 4)) * mask.width) + (block_x * 4) + (texel % 4)] = palette[nearest] / 255.f;
        }
        uint8_t* block = made.bytes.data() + (size_t{block_y} * made.pitch) + (size_t{block_x} * 16);
        block[0] = high;
        block[1] = low;
        std::memcpy(block + 2, &indices, 6);
      }
    }
    return made;
  }
  const uint32_t channels = (mask.format == DXGI_FORMAT_R8_UNORM ? 1 : 4);
  made.pitch = mask.width * channels;
  made.bytes.resize(size_t{made.pitch} * mask.height);
  for (uint32_t y = 0; y < mask.height; ++y) {
    for (uint32_t x = 0; x < mask.width; ++x) {
      for (uint32_t channel = 0; channel < channels; ++channel) {
        const auto code = static_cast<uint8_t>(std::lround(Wanted(mask, x, y, channel) * 255.f));
        const uint32_t place = (mask.format == DXGI_FORMAT_B8G8R8A8_UNORM && channel < 3) ? 2 - channel : channel;
        made.bytes[(size_t{y} * made.pitch) + (size_t{x} * channels) + place] = code;
        made.held[channel][(size_t{y} * mask.width) + x] = static_cast<float>(code) / 255.f;
      }
    }
  }
  return made;
}

// The bilinear read at (u, v) and how far the card's own may be from it.
struct Read {
  float value = 0.f;
  float error = 0.f;
};
Read Sample(const Mask& mask, const std::vector<float>& held, float u, float v) {
  const auto texel = [](int at, uint32_t size, Address address) {
    const int side = static_cast<int>(size);
    if (address == WRAP) return ((at % side) + side) % side;
    if (address == MIRROR) {
      const int turned = ((at % (2 * side)) + (2 * side)) % (2 * side);
      return turned < side ? turned : (2 * side) - 1 - turned;
    }
    if (address == CLAMP) return std::clamp(at, 0, side - 1);
    return (at < 0 || at >= side) ? -1 : at;
  };
  const float x = (u * static_cast<float>(mask.width)) - 0.5f;
  const float y = (v * static_cast<float>(mask.height)) - 0.5f;
  const int left = static_cast<int>(std::floor(x));
  const int top = static_cast<int>(std::floor(y));
  std::array<float, 4> corners = {};
  // One texel further on each side: an 8-bit step over a texel's border reads the next one.
  float low = 1.f;
  float high = 0.f;
  for (int row = -1; row < 3; ++row) {
    for (int column = -1; column < 3; ++column) {
      const int at_x = texel(left + column, mask.width, mask.address_u);
      const int at_y = texel(top + row, mask.height, mask.address_v);
      const float value = (at_x < 0 || at_y < 0) ? 0.f : held[(static_cast<size_t>(at_y) * mask.width) + static_cast<size_t>(at_x)];
      if (row >= 0 && row < 2 && column >= 0 && column < 2) {
        corners[static_cast<size_t>((row * 2) + column)] = value;
        low = std::min(low, value);
        high = std::max(high, value);
      }
    }
  }
  const float along = x - static_cast<float>(left);
  const float down = y - static_cast<float>(top);
  return {.value = std::lerp(std::lerp(corners[0], corners[1], along), std::lerp(corners[2], corners[3], along), down),
          .error = ((high - low) * 3.f / 256.f) + (1.f / 255.f)};
}

bool Kept(const Mask& mask, float value) { return mask.kept_below ? value <= mask.cutoff : value >= mask.cutoff; }

struct Judged {
  uint32_t rays = 0;
  uint32_t wrong = 0;
  uint32_t left_out = 0;
  uint32_t lit = 0;
};
// The card's pixels of `visibility` (1 lit) against `mask` read from `held`.
Judged Judge(const Mask& mask, const std::vector<float>& held, uint32_t card, std::span<const uint8_t> visibility) {
  Judged judged;
  for (uint32_t y = MARGIN; y < CELL_HEIGHT - MARGIN; ++y) {
    for (uint32_t x = MARGIN; x < CELL_WIDTH - MARGIN; ++x) {
      const float across = (static_cast<float>(x - MARGIN) + 0.5f) / static_cast<float>(CELL_WIDTH - (2 * MARGIN));
      const float down = (static_cast<float>(y - MARGIN) + 0.5f) / static_cast<float>(CELL_HEIGHT - (2 * MARGIN));
      const Read read = Sample(mask, held, std::lerp(mask.uv[0], mask.uv[2], across), std::lerp(mask.uv[1], mask.uv[3], down));
      const bool lit = visibility[((size_t{card / COLUMNS} * CELL_HEIGHT + y) * WIDTH) + (size_t{card % COLUMNS} * CELL_WIDTH) + x] >= 128;
      ++judged.rays;
      judged.lit += lit ? 1u : 0u;
      if (std::abs(read.value - mask.cutoff) <= read.error) {
        ++judged.left_out;
        continue;
      }
      judged.wrong += (lit == Kept(mask, read.value)) ? 1u : 0u;
    }
  }
  return judged;
}
}  // namespace

int main(int argc, char** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string_view cell = (argc > 1 ? arguments[1] : "");
  if (cell != "gpu" && cell != "cpu" && cell != "moving" && cell != "still") End("mask_rays.exe gpu | cpu | moving | still");
  const bool moving = cell == "moving";
  ComPtr<IDXGIFactory6> factory;
  ComPtr<IDXGIAdapter1> adapter;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory");
  Check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "adapter");
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");

  static hit::PageWriter writer;
  bridge_api::fill_trace.store([] { writer.Fill(); });
  bridge_api::first_answer_ms = 60000;
  if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, true)) End("the bridge");
  auto& bridge = bridge_api::bridge;
  for (const ULONGLONG until = GetTickCount64() + 60000; std::atomic_ref(bridge.shared->ready).load() != bridge_api::READY_WARMED; Sleep(20)) {
    if (GetTickCount64() > until || WaitForSingleObject(bridge.process, 0) != WAIT_TIMEOUT) End("the helper was not ready in 60 s");
  }

  std::vector<Made> made;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  for (const Mask& mask : MASKS) {
    made.push_back(Make(mask));
    const D3D11_TEXTURE2D_DESC desc = {.Width = mask.width, .Height = mask.height, .MipLevels = 1, .ArraySize = 1, .Format = mask.format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = made.back().bytes.data(), .SysMemPitch = made.back().pitch};
    ComPtr<ID3D11Texture2D> texture;
    Check(device->CreateTexture2D(&desc, &data, &texture), "a mask");
    Check(device->CreateShaderResourceView(texture.Get(), nullptr, views.emplace_back().ReleaseAndGetAddressOf()), "a mask's view");
  }

  // The ground, the sun straight above, the cards.
  std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) positions[(size_t{y} * WIDTH) + x] = {(static_cast<float>(x) + 0.5f) * PIXEL, 0.f, (static_cast<float>(y) + 0.5f) * PIXEL, 5.f};
  }
  constexpr float EYE_HEIGHT = 5.f;
  constexpr float NEAR_PLANE = 0.1f;
  constexpr std::array<float, 2> MIDDLE = {WIDTH * PIXEL / 2.f, HEIGHT * PIXEL / 2.f};
  const std::array<std::array<float, 4>, 2> sun = {{{0.f, 1.f, 0.f, 1.f}, {MIDDLE[0], EYE_HEIGHT, MIDDLE[1], 1.f}}};
  // The camera above the middle, looking down: the ground's pixels fill its picture (the sun rays' start asks it).
  constexpr std::array<float, 16> VIEW_PROJECTION = {EYE_HEIGHT / MIDDLE[0], 0.f, 0.f, -EYE_HEIGHT,
                                                     0.f, 0.f, -EYE_HEIGHT / MIDDLE[1], EYE_HEIGHT,
                                                     0.f, -1.f, 0.f, EYE_HEIGHT - NEAR_PLANE,
                                                     0.f, -1.f, 0.f, EYE_HEIGHT};
  std::vector<std::array<float, 4>> vertices(size_t{(MASKS.size() * CARD_VERTICES) + 3 + bridge_api::RT_TRANSFER_WIDTH - 1} / bridge_api::RT_TRANSFER_WIDTH * bridge_api::RT_TRANSFER_WIDTH);
  std::array<bridge_api::RtCapture, MASKS.size() + 1> captures;
  // A triangle under the ground, captured every frame as a battle's units are (cell still: once).
  captures[MASKS.size()] = {.key = 99, .first_vertex = static_cast<uint32_t>(MASKS.size()) * CARD_VERTICES, .vertex_count = 3, .flags = bridge_api::RT_DYNAMIC};
  for (uint32_t corner = 0; corner < 3; ++corner) vertices[captures[MASKS.size()].first_vertex + corner] = {corner == 1 ? 1.f : 0.f, -10.f, corner == 2 ? 1.f : 0.f, 0.f};
  for (uint32_t card = 0; card < MASKS.size(); ++card) {
    const Mask& mask = MASKS[card];
    captures[card] = {.key = 100 + card, .first_vertex = card * CARD_VERTICES, .vertex_count = CARD_VERTICES,
                      .flags = bridge_api::RT_FOLIAGE | (moving ? bridge_api::RT_DYNAMIC : 0u)};
    uint32_t vertex = card * CARD_VERTICES;
    for (uint32_t quad = 0; quad < QUADS * QUADS; ++quad) {
      for (const auto& [corner_x, corner_y] : {std::pair{0u, 0u}, {1u, 0u}, {1u, 1u}, {0u, 0u}, {1u, 1u}, {0u, 1u}}) {
        const float across = static_cast<float>((quad % QUADS) + corner_x) / QUADS;
        const float down = static_cast<float>((quad / QUADS) + corner_y) / QUADS;
        const uint32_t uv = DirectX::PackedVector::XMConvertFloatToHalf(std::lerp(mask.uv[0], mask.uv[2], across))
                            | (static_cast<uint32_t>(DirectX::PackedVector::XMConvertFloatToHalf(std::lerp(mask.uv[1], mask.uv[3], down))) << 16);
        vertices[vertex++] = {(static_cast<float>(((card % COLUMNS) * CELL_WIDTH) + MARGIN) + (across * static_cast<float>(CELL_WIDTH - (2 * MARGIN)))) * PIXEL, 1.5f,
                              (static_cast<float>(((card / COLUMNS) * CELL_HEIGHT) + MARGIN) + (down * static_cast<float>(CELL_HEIGHT - (2 * MARGIN)))) * PIXEL, std::bit_cast<float>(uv)};
      }
    }
  }
  context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, nullptr, positions.data(), WIDTH * 16, 0);
  const D3D11_BOX sun_box = {0, 0, 0, 2, 1, 1};
  context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &sun_box, sun.data(), 32, 0);
  const D3D11_BOX vertex_box = {0, 0, 0, bridge_api::RT_TRANSFER_WIDTH, static_cast<UINT>(vertices.size() / bridge_api::RT_TRANSFER_WIDTH), 1};
  context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &vertex_box, vertices.data(), bridge_api::RT_TRANSFER_WIDTH * 16, 0);
  const D3D11_TEXTURE2D_DESC staging_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                             .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  Check(device->CreateTexture2D(&staging_desc, nullptr, &staging), "staging");

  int failed = 0;
  const auto bar = [&failed](const char* what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what);
    failed += good ? 0 : 1;
  };
  std::vector<std::vector<uint8_t>> pictures;  // each that is another than the one before
  std::vector<uint32_t> since;
  std::array<uint64_t, MASKS.size()> drawn;
  for (uint32_t card = 0; card < MASKS.size(); ++card) drawn[card] = captures[card].key;
  bool sent = false;
  uint32_t whole_from = 0;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    std::array<uint32_t, MASKS.size() + 1> masks = {};
    std::array<float, MASKS.size() + 1> cutoffs = {};
    for (uint32_t card = 0; card < MASKS.size(); ++card) {
      const Mask& mask = MASKS[card];
      const uint32_t id = writer.Use(views[card].Get(), hit::DEFINE_KEEP_TOP | (mask.channel == 0 ? hit::DEFINE_ONE_CHANNEL : 0u));
      if (id == HIT_TEXTURE_NONE) End("a mask has no id");
      masks[card] = id | (mask.channel << bridge_api::RT_MASK_CHANNEL_SHIFT) | (mask.kept_below ? bridge_api::RT_MASK_KEPT_BELOW : 0u)
                    | (uint32_t{mask.address_u} << bridge_api::RT_MASK_ADDRESS_U_SHIFT) | (uint32_t{mask.address_v} << bridge_api::RT_MASK_ADDRESS_V_SHIFT);
      cutoffs[card] = mask.cutoff;
    }
    writer.Write(context.Get());
    const size_t first_capture = (moving || !sent) ? 0 : (cell == "still" ? captures.size() : MASKS.size());
    const bool traced = bridge_api::TraceScene(context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS | bridge_api::RT_DETAILS | (frame >= BAKES_FROM ? bridge_api::RT_MICROMAPS : 0u) | ((cell == "gpu" || cell == "still") ? bridge_api::RT_GPU_MICROMAPS : 0u), .frame = frame + 1, .width = WIDTH, .height = HEIGHT,
                                                               .captures = std::span<const bridge_api::RtCapture>(captures).subspan(first_capture),
                                                               .slices = std::span<const uint32_t>(masks).subspan(first_capture), .cutoffs = std::span<const float>(cutoffs).subspan(first_capture), .drawn = drawn, .view_projection = VIEW_PROJECTION});
    if (bridge.failed) End(bridge.status.c_str());
    if (!traced) {
      Sleep(20);
      continue;
    }
    sent = true;
    context->CopyResource(staging.Get(), bridge.rt_visibility.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<uint8_t> picture(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) std::memcpy(picture.data() + (size_t{y} * WIDTH), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH);
    context->Unmap(staging.Get(), 0);
    writer.Present();
    Sleep(FRAME_MS);
    if (pictures.empty() || pictures.back() != picture) {
      pictures.push_back(std::move(picture));
      since.push_back(frame);
    }
    if (whole_from == 0) {
      whole_from = std::ranges::all_of(std::span(masks).first(MASKS.size()), [](uint32_t mask) { return writer.Version(mask & bridge_api::RT_MASK_ID) != 0; }) ? frame : 0;
    }
  }
  std::printf("%s: %zu pictures, the last from frame %u; status: %s\n", arguments[1], pictures.size(), since.empty() ? 0u : since.back(), bridge.shared->rt_status);
  if (pictures.empty()) End("nothing traced");
  if (HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, hit::BlockName(GetCurrentProcessId()).c_str()); mapping != nullptr) {
    if (const auto* block = static_cast<const hit::Block*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)); block != nullptr) {
      const hit::ToAddon& answer = block->to_addon;
      std::printf("  lists sent %u, taken %u; the helper holds %u textures, %.1f of %.1f MB, reads of nothing %llu; masks written from frame %u\n", block->to_helper.serial, answer.serial, answer.textures,
                  static_cast<double>(answer.used_bytes) / 1048576., static_cast<double>(answer.budget_bytes) / 1048576., answer.missing_samples, whole_from);
    }
  }
  // The last picture holds from the frame its masks came whole to the end, with the bakes in between.
  bar("the picture the same from frame 30 on, through the bakes from frame 60 on", since.back() <= BAKES_FROM / 2);
  uint32_t baked = 0;
  uint32_t not_baked = 0;
  {
    std::array<wchar_t, MAX_PATH> own = {};
    GetModuleFileNameW(nullptr, own.data(), static_cast<DWORD>(own.size()));
    std::ifstream log(std::filesystem::path(own.data()).parent_path() / "renodx-tw-dlaa64.log");
    for (std::string line; std::getline(log, line);) {
      const size_t at = line.find("Leaf micromaps: ");
      uint32_t meshes = 0;
      uint32_t failures = 0;
      if (at == std::string::npos || std::sscanf(line.c_str() + at, "Leaf micromaps: %u meshes baked (%*u KB), %u failed", &meshes, &failures) != 2) continue;
      std::printf("  %s\n", line.c_str() + at);
      baked += meshes;
      not_baked += failures;
    }
  }
  bar(moving ? "no bakes" : "micromaps for all cards but the one with two address modes", baked == (moving ? 0u : MASKS.size() - 1) && not_baked == 0);
  double left_out = 0.;
  double rays = 0.;
  const auto share = [](uint32_t part, const Judged& judged) { return static_cast<double>(part) / judged.rays; };
  for (uint32_t card = 0; card < MASKS.size(); ++card) {
    const Mask& mask = MASKS[card];
    const Judged judged = Judge(mask, made[card].held[mask.channel], card, pictures.back());
    left_out += judged.left_out;
    rays += judged.rays;
    std::printf("  %-32s %7u rays, %.1f %% lit, %u wrong, %.2f %% within the card's error of the cut-off\n", mask.name, judged.rays, 100. * share(judged.lit, judged), judged.wrong, 100. * share(judged.left_out, judged));
    bar("every ray as the CPU reads the mask", judged.wrong == 0);
  }
  std::printf("  left out: %.2f %%\n", 100. * left_out / rays);
  bar("under 2 % left out", left_out / rays < LEFT_OUT);
  const auto control = [&](const char* what, uint32_t card, const Mask& read_as, const std::vector<float>& held) {
    const Judged judged = Judge(read_as, held, card, pictures.back());
    std::printf("  CONTROL %s: %.1f %% wrong\n", what, 100. * share(judged.wrong, judged));
    bar("the control is seen", share(judged.wrong, judged) > CONTROL_WRONG);
  };
  Mask wrapped = MASKS[3];
  wrapped.address_u = wrapped.address_v = WRAP;
  control("the clamped mask read as wrapped", 3, wrapped, made[3].held[0]);
  Mask above = MASKS[1];
  above.kept_below = false;
  control("the kept-below mask read as kept-above", 1, above, made[1].held[1]);
  control("the red mask's green", 3, MASKS[3], made[3].held[1]);
  control("the BC3 mask at 0.5", 0, [] { Mask mask = MASKS[0]; mask.cutoff = 0.5f; return mask; }(), made[0].held[3]);
  std::printf("%s: %s\n", arguments[1], (failed == 0 ? "PASS" : "FAIL"));
  writer.Reset();
  bridge_api::Shutdown();
  std::fflush(stdout);
  std::_Exit(failed == 0 ? 0 : 1);
}
