// Rome Remastered's videos (cutscene00 0x9F5860E1): Correct Video Colors on the graphics card. The shader the add-on embeds
// against the one before the row (run.ps1 compiles it from git) and the game's own bytes. Every plane as the game makes it:
// A8_UNORM, the luma as large as the video, U and V (w + 1) / 2 by (h + 1) / 2, random values 0 to 255.
// The bars, set before any number:
// 1. Off: every pixel of every video size the shader's before the row, to the bit, at every setting that reaches this shader.
// 2. On: the sizes that are limited BT.601 (below HD; Barbarian Invasion's intro) to the bit as before the row; the BT.709
//    ones and the seven wonders' (full-range BT.601) within 1 code value (1 / 255) of the sum made here from the standard's
//    own Kr and Kb; at every setting within 1 code value of the shader before the row fed the same colours as limited BT.601
//    numbers.
// 3. The shader before the row is the game's picture within 1 code value (what Off gives back).
// The programs run as written for the bits (refactoringAllowed cleared, as test/tw_romer_auto_exposure: the driver may join the
// operations of one and not of the other); as shipped, 1 and 2 hold within 1e-5.
// Planted faults (run.ps1, each a shader with one text changed) must fail 1 or 2.
// Arguments: before.cso after.cso game.cso [fault.cso ...]
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/dxbc.hpp"
#include "src/games/twromeremastered/shared.h"

using Microsoft::WRL::ComPtr;

#define REQUIRE(x)                                      \
  do {                                                  \
    if (!(x)) {                                         \
      std::printf("SETUP line %d: %s\n", __LINE__, #x); \
      std::exit(2);                                     \
    }                                                   \
  } while (false)

namespace {

// One pixel a texel of the luma from its corner: 16,000 colours a draw.
constexpr UINT WIDTH = 160;
constexpr UINT HEIGHT = 100;
constexpr std::array<float, 4> VERTEX_COLOR = {0.95f, 0.85f, 0.9f, 0.7f};
constexpr float CODE_VALUE = 1.f / 255.f;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

constexpr char VERTEX[] = R"(
cbuffer scale : register(b0) { float2 covered; float2 unused; float4 vertex_color; }
void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 color : COLOR0, out float2 uv : TEXCOORD0) {
  const float2 corner = float2((id << 1) & 2, id & 2);
  position = float4(corner * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);
  color = vertex_color;
  uv = corner * covered;
}
)";

enum class Coding { BT601, BT709, BT601_FULL_RANGE };

struct Video {
  UINT width;
  UINT height;
  Coding coding;
  const char* name;
};

// The game's own sizes, then each side of the rule's two borders and the neighbours of its two exceptions.
constexpr std::array<Video, 16> VIDEOS = {{
    {1920, 1080, Coding::BT709, "main menu, intros"},
    {1600, 780, Coding::BT709, "films"},
    {2560, 1080, Coding::BT709, "films"},
    {718, 320, Coding::BT601_FULL_RANGE, "the seven wonders"},
    {320, 240, Coding::BT601, "small films"},
    {3840, 1620, Coding::BT601, "Barbarian Invasion's intro"},
    {1280, 200, Coding::BT709, "width at the border"},
    {1279, 576, Coding::BT601, "both below the border"},
    {640, 577, Coding::BT709, "height past the border"},
    {640, 576, Coding::BT601, "height at the border"},
    {3840, 2160, Coding::BT709, "4K"},
    {3200, 1350, Coding::BT709, "3200 wide"},
    {3840, 1618, Coding::BT709, "beside the exception's height"},
    {3838, 1620, Coding::BT709, "beside the exception's width"},
    {717, 320, Coding::BT601, "beside the wonders' width"},
    {718, 319, Coding::BT601, "beside the wonders' height"},
}};

struct Settings {
  const char* name;
  float hdr;
  float video_autohdr;
  float video_dithering;
  float graphics_white_nits;
  float swap_chain_encoding;
  float gamma_correction;
};

// The first shows the shader's sum itself: no AutoHDR, UI white = Paper White, the same gamma in and out.
constexpr std::array<Settings, 4> SETTINGS = {{
    {"SDR mode", 0.f, 0.f, 0.f, 203.f, 0.f, 1.f},
    {"Recommended", 4.f, 0.2f, 1.f, 120.f, 0.f, 1.f},
    {"Output SDR", 4.f, 0.2f, 1.f, 120.f, 2.f, 1.f},
    {"AutoHDR 1, gamma 2.0", 4.f, 1.f, 0.f, 203.f, 0.f, 0.f},
}};

struct Planes {
  std::array<std::vector<uint8_t>, 3> texels;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> exact_views;  // WIDTH x HEIGHT: ExactPicture as limited BT.601 numbers
  UINT chroma_width;
  UINT chroma_height;
};

using Picture = std::vector<float>;

ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, buffer.GetAddressOf())));
  return buffer;
}

struct Shader {
  ComPtr<ID3D11PixelShader> as_written;
  ComPtr<ID3D11PixelShader> as_shipped;
};

Shader Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<uint8_t> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  REQUIRE(!bytes.empty());
  twattila::dxbc::Program program = twattila::dxbc::Read(bytes);
  REQUIRE(program.tokens.size() >= 3 && (program.tokens[2] & 0x7FF) == twattila::dxbc::OP_DCL_GLOBAL_FLAGS);
  program.tokens[2] &= ~(uint32_t{1} << 11);
  const std::vector<uint8_t> written = twattila::dxbc::Write(bytes, program);
  Shader shader;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader.as_shipped.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(written.data(), written.size(), nullptr, shader.as_written.GetAddressOf())));
  return shader;
}

float LargestDifference(const Picture& a, const Picture& b) {
  float largest = 0.f;
  for (size_t index = 0; index < a.size(); ++index) {
    const float difference = std::abs(a[index] - b[index]);
    // Not `max`: a NaN on one side alone is a difference too.
    if (!(difference <= largest)) largest = std::isnan(difference) ? INFINITY : difference;
  }
  return largest;
}

// The video's picture times the vertex colour, clamped, from its standard's Kr and Kb and its range.
Picture ExactPicture(const Planes& planes, const Video& video) {
  const bool is_bt709 = video.coding == Coding::BT709;
  const bool is_full_range = video.coding == Coding::BT601_FULL_RANGE;
  const double kr = (is_bt709 ? 0.2126 : 0.299);
  const double kb = (is_bt709 ? 0.0722 : 0.114);
  const double kg = 1.0 - kr - kb;
  const double luma_black = (is_full_range ? 0.0 : 16.0);
  const double luma_range = (is_full_range ? 255.0 : 219.0);
  const double chroma_range = (is_full_range ? 255.0 : 224.0);
  Picture picture(static_cast<size_t>(WIDTH) * HEIGHT * 4);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const auto chroma_x = static_cast<size_t>((x + 0.5) * planes.chroma_width / video.width);
      const auto chroma_y = static_cast<size_t>((y + 0.5) * planes.chroma_height / video.height);
      const size_t chroma_index = (chroma_y * planes.chroma_width) + chroma_x;
      const double luma = (planes.texels[0][(static_cast<size_t>(y) * video.width) + x] - luma_black) / luma_range;
      const double cb = (planes.texels[1][chroma_index] - 128.0) / chroma_range;
      const double cr = (planes.texels[2][chroma_index] - 128.0) / chroma_range;
      const double red = luma + (2.0 * (1.0 - kr) * cr);
      const double blue = luma + (2.0 * (1.0 - kb) * cb);
      const std::array<double, 4> color = {red, (luma - (kr * red) - (kb * blue)) / kg, blue, 1.0};
      for (size_t channel = 0; channel < 4; ++channel) {
        picture[(((static_cast<size_t>(y) * WIDTH) + x) * 4) + channel] =
            static_cast<float>(std::clamp(color[channel] * VERTEX_COLOR[channel], 0.0, 1.0));
      }
    }
  }
  return picture;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: romer_video.exe before.cso after.cso game.cso [fault.cso ...]\n");
    return 2;
  }
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                                      device.GetAddressOf(), nullptr, context.GetAddressOf())));
  ComPtr<ID3DBlob> vertex_blob;
  ComPtr<ID3D11VertexShader> vertex;
  REQUIRE(SUCCEEDED(D3DCompile(VERTEX, sizeof(VERTEX) - 1, "video_vertex", nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_blob.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, vertex.GetAddressOf())));
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxAnisotropy = 1,
                                           .ComparisonFunc = D3D11_COMPARISON_NEVER,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
  D3D11_TEXTURE2D_DESC target_desc = {.Width = WIDTH,
                                      .Height = HEIGHT,
                                      .MipLevels = 1,
                                      .ArraySize = 1,
                                      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                      .SampleDesc = {.Count = 1},
                                      .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf())));
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, staging.GetAddressOf())));

  std::mt19937 random(2957);
  std::vector<Planes> all_planes;
  for (const Video& video : VIDEOS) {
    Planes planes = {.chroma_width = (video.width + 1) / 2, .chroma_height = (video.height + 1) / 2};
    for (size_t plane = 0; plane < planes.texels.size(); ++plane) {
      const UINT width = (plane == 0 ? video.width : planes.chroma_width);
      const UINT height = (plane == 0 ? video.height : planes.chroma_height);
      planes.texels[plane].resize(static_cast<size_t>(width) * height);
      for (uint8_t& texel : planes.texels[plane]) texel = static_cast<uint8_t>(random() >> 24);
      const D3D11_TEXTURE2D_DESC desc = {.Width = width,
                                         .Height = height,
                                         .MipLevels = 1,
                                         .ArraySize = 1,
                                         .Format = DXGI_FORMAT_A8_UNORM,
                                         .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = planes.texels[plane].data(), .SysMemPitch = width};
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, planes.views[plane].GetAddressOf())));
    }
    if (video.coding != Coding::BT601) {
      const Picture exact = ExactPicture(planes, video);
      std::array<Picture, 3> numbers;
      for (Picture& plane : numbers) plane.resize(exact.size());
      for (size_t texel = 0; texel < exact.size(); texel += 4) {
        const double red = exact[texel] / VERTEX_COLOR[0];
        const double blue = exact[texel + 2] / VERTEX_COLOR[2];
        const double luma = (0.299 * red) + (0.587 * exact[texel + 1] / VERTEX_COLOR[1]) + (0.114 * blue);
        numbers[0][texel + 3] = static_cast<float>((16.0 + (219.0 * luma)) / 255.0);
        numbers[1][texel + 3] = static_cast<float>((128.0 + (224.0 * (blue - luma) / 1.772)) / 255.0);
        numbers[2][texel + 3] = static_cast<float>((128.0 + (224.0 * (red - luma) / 1.402)) / 255.0);
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH,
                                         .Height = HEIGHT,
                                         .MipLevels = 1,
                                         .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      for (size_t plane = 0; plane < numbers.size(); ++plane) {
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = numbers[plane].data(), .SysMemPitch = WIDTH * 4 * sizeof(float)};
        ComPtr<ID3D11Texture2D> texture;
        REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
        REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, planes.exact_views[plane].GetAddressOf())));
      }
    }
    all_planes.push_back(std::move(planes));
  }

  const auto draw = [&](ID3D11PixelShader* shader, size_t video, const Settings& settings, bool is_on, bool is_exact = false) {
    ShaderInjectData injection = {};
    injection.peak_white_nits = 1000.f;
    injection.diffuse_white_nits = 203.f;
    injection.graphics_white_nits = settings.graphics_white_nits;
    injection.swap_chain_encoding = settings.swap_chain_encoding;
    injection.gamma_correction = settings.gamma_correction;
    injection.hdr = settings.hdr;
    injection.video_autohdr = settings.video_autohdr;
    injection.video_dithering = settings.video_dithering;
    injection.video_bt709 = (is_on ? 1.f : 0.f);
    std::vector<float> injection_floats((sizeof(injection) + 15) / 16 * 4);
    std::memcpy(injection_floats.data(), &injection, sizeof(injection));
    const auto injection_buffer = Constants(injection_floats.data(), static_cast<UINT>(injection_floats.size() * sizeof(float)));
    const std::array<float, 8> vertex_constants = {is_exact ? 1.f : static_cast<float>(WIDTH) / static_cast<float>(VIDEOS[video].width),
                                                   is_exact ? 1.f : static_cast<float>(HEIGHT) / static_cast<float>(VIDEOS[video].height), 0.f, 0.f,
                                                   VERTEX_COLOR[0], VERTEX_COLOR[1], VERTEX_COLOR[2], VERTEX_COLOR[3]};
    const auto vertex_buffer = Constants(vertex_constants.data(), sizeof(vertex_constants));
    context->ClearState();
    const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, vertex_buffer.GetAddressOf());
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetConstantBuffers(13, 1, injection_buffer.GetAddressOf());
    const auto& views = (is_exact ? all_planes[video].exact_views : all_planes[video].views);
    const std::array<ID3D11ShaderResourceView*, 3> inputs = {views[0].Get(), views[1].Get(), views[2].Get()};
    context->PSSetShaderResources(0, 3, inputs.data());
    context->PSSetSamplers(5, 1, sampler.GetAddressOf());
    context->Draw(3, 0);
    context->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    Picture picture(static_cast<size_t>(WIDTH) * HEIGHT * 4);
    for (UINT row = 0; row < HEIGHT; ++row) {
      std::memcpy(&picture[static_cast<size_t>(row) * WIDTH * 4], static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch), WIDTH * 4 * sizeof(float));
    }
    context->Unmap(staging.Get(), 0);
    return picture;
  };

  const Shader before = Load(argv[1]);
  // The rows that `after` fails; every row's number with `is_printed`.
  const auto judge = [&](const Shader& after, bool is_printed) {
    int failed = 0;
    for (size_t video = 0; video < VIDEOS.size(); ++video) {
      const Video& size = VIDEOS[video];
      float off_shipped = 0.f;
      float on_shipped = 0.f;
      int off_unequal = 0;
      int on_unequal = 0;
      for (const Settings& settings : SETTINGS) {
        const Picture today = draw(before.as_written.Get(), video, settings, false);
        const Picture today_shipped = draw(before.as_shipped.Get(), video, settings, false);
        const Picture off = draw(after.as_written.Get(), video, settings, false);
        off_unequal += (std::memcmp(off.data(), today.data(), today.size() * sizeof(float)) != 0) ? 1 : 0;
        off_shipped = std::max(off_shipped, LargestDifference(draw(after.as_shipped.Get(), video, settings, false), today_shipped));
        if (size.coding == Coding::BT601) {
          const Picture on = draw(after.as_written.Get(), video, settings, true);
          on_unequal += (std::memcmp(on.data(), today.data(), today.size() * sizeof(float)) != 0) ? 1 : 0;
          on_shipped = std::max(on_shipped, LargestDifference(draw(after.as_shipped.Get(), video, settings, true), today_shipped));
        }
      }
      const bool is_off_right = off_unequal == 0 && off_shipped <= 1e-5f;
      bool is_on_right = on_unequal == 0 && on_shipped <= 1e-5f;
      float from_exact = 0.f;
      float from_today = 0.f;
      if (size.coding != Coding::BT601) {
        const Picture on = draw(after.as_shipped.Get(), video, SETTINGS[0], true);
        from_exact = LargestDifference(on, ExactPicture(all_planes[video], size));
        from_today = LargestDifference(on, draw(before.as_shipped.Get(), video, SETTINGS[0], false));
        for (const Settings& settings : SETTINGS) {
          from_exact = std::max(from_exact, LargestDifference(draw(after.as_shipped.Get(), video, settings, true),
                                                              draw(before.as_shipped.Get(), video, settings, false, true)));
        }
        is_on_right = from_exact <= CODE_VALUE;
      }
      failed += (is_off_right ? 0 : 1) + (is_on_right ? 0 : 1);
      if (!is_printed) continue;
      std::printf("%4ux%-4u %-31s Off: %d of %zu settings not to the bit, as shipped %.2g apart: %s\n", size.width, size.height, size.name,
                  off_unequal, SETTINGS.size(), off_shipped, is_off_right ? "ok" : "FAIL");
      if (size.coding != Coding::BT601) {
        std::printf("%42s On, all settings: %.4f code values from %s (%.1f from the picture before the row): %s\n", "", from_exact / CODE_VALUE,
                    (size.coding == Coding::BT709 ? "BT.709" : "full-range BT.601"), from_today / CODE_VALUE,
                    is_on_right ? "ok" : "FAIL");
      } else {
        std::printf("%42s On, BT.601: %d of %zu settings not to the bit, as shipped %.2g apart: %s\n", "", on_unequal, SETTINGS.size(), on_shipped,
                    is_on_right ? "ok" : "FAIL");
      }
    }
    return failed;
  };

  int failures = judge(Load(argv[2]), true);

  // The game's shader writes past 0 and 1, its target cut that off.
  Picture game = draw(Load(argv[3]).as_shipped.Get(), 0, SETTINGS[0], false);
  for (float& value : game) value = std::clamp(value, 0.f, 1.f);
  const float from_game = LargestDifference(game, draw(before.as_shipped.Get(), 0, SETTINGS[0], false));
  std::printf("before the row against the game's own bytes: %.4f code values: %s\n", from_game / CODE_VALUE, from_game <= CODE_VALUE ? "ok" : "FAIL");
  if (!(from_game <= CODE_VALUE)) ++failures;

  for (int fault = 4; fault < argc; ++fault) {
    const int seen = judge(Load(argv[fault]), false);
    std::printf("planted fault %s: %d rows fail: %s\n", std::filesystem::path(argv[fault]).stem().string().c_str(), seen, seen != 0 ? "seen" : "NOT SEEN, FAIL");
    if (seen == 0) ++failures;
  }
  REQUIRE(SUCCEEDED(device->GetDeviceRemovedReason()));
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
