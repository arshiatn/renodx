// PsychoV35 and Hue Clip on the GPU: Attila's tone mappers (t00 - t10: tone_mapper.hlsli's Hue Clip, hdr_to_screen.hlsli's
// PsychoV35, Rendering Mode 3) and WH3's t00 (Rendering Mode 4), compiled by run.ps1 from this tree and from its -Before with
// the build's flags. tests.exe <before_cso> <after_cso>. PsychoV35: Musa's (twattila/psycho_test35.hlsli), its own v35_*
// sliders. Every draw covers the 3840 x 2160 screen (R-644, Draw): the 64 x 48 chart tiled, every tile bit-equal to the
// first, the parts below judged on that first tile.
// 1. Every other mode gives the same bits as -Before: Attila SDR / PsychoV30 / PsychoV31, WH3 Extended / PsychoV30 /
//    PsychoV31, at HDR10, scRGB and SDR output, sliders at their defaults and moved, Hue Clip at 0.7 and PsychoV35's
//    sliders moved (which must do nothing there). 64 colours (every hue, greys, negative channels, black) x 48 brightness
//    steps. Attila's hdr_to_screen (t01 - t08): V30 / V31 with Gamma Correction off (since 2026-11-16 it acts in every
//    mode; tw_vanilla_exact checks it and Rendering Mode SDR). WH3's t00 the same with Gamma Correction off, its picture
//    (its frame since 2026-11-16 in the frame's gamma, 2.0 there; -Before's 2.2) within 1e-5 of each pixel's brightest
//    channel; its Gamma Correction and Rendering Mode SDR in part 7. Attila's V31 Gamut Compression moved to its two ends
//    alone: between them it blends since R-2336 S3 (tw_hdr_shared's); WH3's at 1, its 0.5 in 1c. 1b: a pixel with
//    Y <= 0 comes out black (X43).
// 2. Hue Clip alone (twattila/psycho35.hlsli's HueClip, every game's): fire orange and sky blue move their middle
//    channel toward the clip's place, the smallest and largest channel keep their ratio, BT.709 luminance is kept; grey
//    and strength 0 unchanged; a negative channel keeps its sign; a dark colour (far below the clip) about unchanged.
// 3. PsychoV35 through the real chain (Attila t00 -> t01, WH3 t00; WH1 D275C403 -> 10759AE3 and WH2 2333E142 -> 187C9C6D
//    at burn 0.3, this tree alone), an exposure ramp of 64 colours, 2^-8 to 2^12 of the
//    game's white, at 203 / 1000 and 203 / 400 nits and SDR output, every V35 slider at its ends: finite; BT.2020 within Peak
//    (SDR: BT.709 within 1) with Gamut Compression 1, luminance within Peak always (Gamut Compression 0: within 1%);
//    grey's ramp never darker as it rises. 3b: Warhammer II's bars at every burn (TestWh2Toe).
// 4. Report: PsychoV35's hue (OkLab) against the game's own SDR picture (the same chain in its SDR mode) where SDR
//    reaches its clip, for fire, sky blue and 48 hues, Hue Clip 0 to 1 (sky to 2): what the default comes from. Rome II's
//    own chain too (t00 EE1DA45C -> t01 850AEE44, Rendering Mode 3: its SDR curve is on xyY luminance, then each channel
//    clipped, not Attila's curve per channel; an identity curve as Attila's, black 10^-4, white 1), and Thrones of
//    Britannia's (its t00 8BF6B657 -> t01 D0FAF089, Thrones' builds), and WH1's / WH2's real chains (as part 3).
//    4b: the games whose Hue Clip reference is their own SDR colour move the sky once (TW_HUE_SKY_SCALE 1): R.U.S.E.'s real post at the
//    median map's grade, Ryse, Pharaoh and Troy through part 5's curves with the scale their own shaders set, each at its Hue Clip
//    default (tw_shogun2_romer_toe has Shogun 2's). Bar, set before the card's run: the mean hue difference of sky blue, where
//    SDR's brightest channel is 0.8 or more, at most 5 degrees; CONTROL: moved twice it must miss that (TestSkyHue).
// 5. The same for the other games' kinds of stock curve (hue_curves.hlsl: a luminance curve then each channel clipped,
//    or a curve on each channel), PsychoV35 right after Hue Clip as their shaders call it. Its WH3 form agrees with part
//    4's WH3 (1.00); WH2's own t00 (curve 6: its anchored handoff, at burns 0.1, 0.3 and 0.5) too (1.00); WH1's tone
//    mappers (curve 7: Attila's engine Hue Clip without the highlight limit, the stock whiteout off and 0 to 10); Pharaoh's
//    t00 (curve 8: its lift, black and mid-gray handoff at burn 0.2 and 0), Troy's t00 the same form (0C12E608, Pharaoh's
//    976C1C74 twin without post_processing_strength) at the same burn.
// R.U.S.E.'s final post (ruse/shaders/postprocess00_0x232EB5DF, D3D9 ps_3_0 in the game, compiled here as ps_5_0 /Gec from
// the same source) runs in parts 3 and 4 too (SDR output: its whites at 203 nits, as addon.cpp latches them), at the
// median map's grade, and:
// 6. Grey and slope: an input ramp around the grey the game's SDR response puts at 0.18 (its display light is
//    Brightness^2.2 X^Gamma, X the decoded graded scene), at the menu's, the median map's and the steepest map's Gamma /
//    Brightness and HDRParam 1, 2, 4: every mode lands grey at 0.18 of Paper White; the slope at grey is Gamma in SDR and
//    Extended, within 2% in V31 Native Tone and V35 (both after the response; Full Replacement's printed). V35 against
//    SDR from 8 stops under grey to 1 over it, the three grades: grey within 5 % and OkLab chroma at equal lightness
//    within 5 % where SDR is unclipped (its toe and colour fit the game's chain); control that must fail both: V35's
//    Contrast and Saturation 1.2. Extended's
//    ramp within Peak, grey never darker. Markers (the 15 scene draws that undo the post's grade in advance, census C2):
//    SDR gives their authored colour, Extended the same; the other modes' shift printed.
// 7. Gamma Correction in every mode (Rome II, Warhammer I / II / III, Troy, Pharaoh: twattila/frame_gamma.hlsli) on each
//    one's hdr_to_screen t01 (WH3: t00) against 242d6101's: off and Rendering Mode SDR the same picture, on the 2.2
//    display's decode within Peak (TestGammaCorrection). WH3 at the game's gamma 2.0. 7c: WH1's colour table (TestWh1ColourTable).
// 8. Report: PsychoV35's toe against Vanilla below white (Attila, Thrones of Britannia, Rome II, Warhammer I / II / III):
//    Recommended against Rendering Mode SDR, grey in shadows and mid tones and colour at equal lightness (ReportToe).
//    8b: Warhammer III's bars at every burn (TestWh3Toe). Both run with --report too, and 1c (TestWh3GamutBlend): Warhammer
//    III's V31 Gamut Compression at 0.5.
#include <windows.h>
#include <d3d11.h>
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
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_hdr_colour.hpp"
#include "../tw_tiles.hpp"

namespace attila {
#include "src/games/twattila/shared.h"
}  // namespace attila
#undef SRC_TEMPLATE_SHARED_H_
namespace wh3 {
#include "src/games/twwarhammer3/shared.h"
}  // namespace wh3
#undef SRC_TEMPLATE_SHARED_H_
namespace rome2 {
#include "src/games/twrome2/shared.h"
}  // namespace rome2
#undef SRC_TEMPLATE_SHARED_H_
namespace wh1 {
#include "src/games/twwarhammer/shared.h"
}  // namespace wh1
#undef SRC_TEMPLATE_SHARED_H_
namespace wh2 {
#include "src/games/twwarhammer2/shared.h"
}  // namespace wh2
#undef SRC_TEMPLATE_SHARED_H_
namespace troy {
#include "src/games/twtroy/shared.h"
}  // namespace troy
#undef SRC_TEMPLATE_SHARED_H_
namespace pharaoh {
#include "src/games/twpharaohdynasties/shared.h"
}  // namespace pharaoh
#undef SRC_TEMPLATE_SHARED_H_
namespace thrones {
#include "src/games/twthronesofbritannia/shared.h"
}  // namespace thrones
namespace ruse {
#include "src/games/ruse/shared.h"
}  // namespace ruse

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;

static int failures = 0;
// Draws whose tile has no varying row (Draw's control then expects no shifted difference): logged once, at the end.
static int row_constant_draws = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

// The chart's size: one tile of the 4K screen every draw covers (Draw).
constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 48;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11VertexShader> full_screen;
// R.U.S.E.'s post reads TEXCOORD0 (vignette), TEXCOORD1 (scene) and TEXCOORD2 (camera motion, 0 here).
static ComPtr<ID3D11VertexShader> ruse_full_screen;
static ComPtr<ID3D11SamplerState> linear_clamp;

// The 3840 x 2160 screen every draw covers, shared by every draw (~1.3 GB): its output, the screen-sized copies of a
// draw's chart views (one per distinct view, made as draws first need them; five at most), the chart's row of tiles they
// are copied from (3840 x 48) and the MSAA tone mappers' depth (0.5 in 4 samples).
struct Screen {
  tw_test::ScreenTarget output;
  std::vector<tw_test::ScreenTarget> inputs;
  ComPtr<ID3D11Texture2D> strip;
  ComPtr<ID3D11ShaderResourceView> grey_multisampled;
};
static Screen screen;

// The GPU device (tw_test::Adapter), the full-screen triangle, the linear clamp sampler and the screen.
static void CreateDevice() {
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device,
                                      nullptr, &context)));
  const char* vertex_source =
      "struct O { float4 position : SV_Position; float2 uv : TEXCOORD0; };"
      "O main(uint id : SV_VertexID) { O o; o.uv = float2((id << 1) & 2, id & 2);"
      "o.position = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }";
  ComPtr<ID3DBlob> vertex_code;
  REQUIRE(SUCCEEDED(D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vertex_code, nullptr)));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &full_screen)));
  const D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                           D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_NEVER, {}, 0, D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, &linear_clamp)));
  screen.output = tw_test::MakeScreenTarget(device.Get());
  // Draw clears it to NaN after its read (and a mismatch's look at every pixel).
  screen.output.read_by_next_draw = true;
  const D3D11_TEXTURE2D_DESC strip_desc = {tw_test::SCREEN_WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_SHADER_RESOURCE, 0, 0};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&strip_desc, nullptr, &screen.strip)));
  const D3D11_TEXTURE2D_DESC multisampled_desc = {tw_test::SCREEN_WIDTH, tw_test::SCREEN_HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {4, 0},
                                                  D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  ComPtr<ID3D11Texture2D> multisampled;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&multisampled_desc, nullptr, &multisampled)));
  ComPtr<ID3D11RenderTargetView> multisampled_target;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(multisampled.Get(), nullptr, &multisampled_target)));
  constexpr Float4 GREY = {0.5f, 0.5f, 0.5f, 1.f};
  context->ClearRenderTargetView(multisampled_target.Get(), GREY.data());
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(multisampled.Get(), nullptr, &screen.grey_multisampled)));
}

struct Shader {
  std::vector<char> code;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11ComputeShader> compute;
  ComPtr<ID3D11ShaderReflection> reflection;
};

static std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static Shader LoadPixelShader(const std::filesystem::path& path) {
  Shader shader{.code = ReadFile(path)};
  REQUIRE(!shader.code.empty());
  REQUIRE(SUCCEEDED(device->CreatePixelShader(shader.code.data(), shader.code.size(), nullptr, &shader.pixel)));
  REQUIRE(SUCCEEDED(D3DReflect(shader.code.data(), shader.code.size(), IID_PPV_ARGS(&shader.reflection))));
  return shader;
}

static ComPtr<ID3D11ShaderResourceView> Texture2D(UINT width, UINT height, const std::vector<Float4>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels.data(), width * 16, 0};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &init, &texture)));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

// The LUTs' identity for the game's addressing (a coordinate of 0 - 1 straight into SampleLevel): texel i holds
// (i + 0.5) / size, so a sample at c returns c (clamped within half a texel of the ends); `power`: a grade c^power.
static ComPtr<ID3D11ShaderResourceView> IdentityLut3D(UINT size, float power = 1.f) {
  std::vector<Float4> texels;
  for (UINT z = 0; z < size; ++z) {
    for (UINT y = 0; y < size; ++y) {
      for (UINT x = 0; x < size; ++x) {
        texels.push_back({std::pow((x + 0.5f) / size, power), std::pow((y + 0.5f) / size, power), std::pow((z + 0.5f) / size, power), 1.f});
      }
    }
  }
  const D3D11_TEXTURE3D_DESC desc = {size, size, size, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels.data(), size * 16, size * size * 16};
  ComPtr<ID3D11Texture3D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture3D(&desc, &init, &texture)));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

template <typename T>
static ComPtr<ID3D11ShaderResourceView> Structured(const std::vector<T>& elements) {
  const D3D11_BUFFER_DESC desc = {static_cast<UINT>(elements.size() * sizeof(T)), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                                  D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(T)};
  const D3D11_SUBRESOURCE_DATA init = {elements.data(), 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, &buffer)));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, &view)));
  return view;
}

using Words = std::vector<uint32_t>;
static Words F(std::initializer_list<float> values) {
  Words words;
  for (const float value : values) words.push_back(std::bit_cast<uint32_t>(value));
  return words;
}

// What a draw binds, by the names in the shader's reflection: views, cbuffer variables (32-bit words from the
// variable's start, arrays with a register per element), and the injection's bytes for `shader_injection`.
struct Bindings {
  std::map<std::string, ComPtr<ID3D11ShaderResourceView>> views;
  std::map<std::string, Words> words;
  std::vector<uint8_t> injection;
};

template <typename T>
static std::vector<uint8_t> Bytes(const T& value) {
  std::vector<uint8_t> bytes(sizeof(T));
  std::memcpy(bytes.data(), &value, sizeof(T));
  return bytes;
}

// Over the 3840 x 2160 screen (R-644): each WIDTH x HEIGHT view the shader reads tiled over one of the screen's inputs on
// the GPU, every other view as given (the games' 1 x 1, 256 x 1 and LUT ones). Returns the first tile of the screen's
// output, every tile checked bit-equal to it; the check's control (a period one texel wider differs) fires exactly when a
// row of the tile varies.
static std::vector<Float4> Draw(const Shader& shader, const Bindings& bindings, ID3D11VertexShader* vertex_shader = nullptr) {
  context->ClearState();
  std::map<ID3D11ShaderResourceView*, size_t> tiled_inputs;  // a chart view -> its screen input
  D3D11_SHADER_DESC desc = {};
  shader.reflection->GetDesc(&desc);
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  for (UINT i = 0; i < desc.BoundResources; ++i) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    shader.reflection->GetResourceBindingDesc(i, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      auto* constants = shader.reflection->GetConstantBufferByName(bind.Name);
      D3D11_SHADER_BUFFER_DESC constants_desc = {};
      constants->GetDesc(&constants_desc);
      std::vector<uint8_t> data((constants_desc.Size + 15u) & ~15u, 0);
      if (name == "shader_injection") {
        std::memcpy(data.data(), bindings.injection.data(), std::min(data.size(), bindings.injection.size()));
      } else {
        for (UINT v = 0; v < constants_desc.Variables; ++v) {
          D3D11_SHADER_VARIABLE_DESC variable = {};
          constants->GetVariableByIndex(v)->GetDesc(&variable);
          if (const auto found = bindings.words.find(variable.Name); found != bindings.words.end()) {
            std::memcpy(data.data() + variable.StartOffset, found->second.data(),
                        std::min<size_t>(variable.Size, found->second.size() * 4));
          }
        }
      }
      const D3D11_BUFFER_DESC buffer_desc = {static_cast<UINT>(data.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {data.data(), 0, 0};
      ComPtr<ID3D11Buffer> buffer;
      REQUIRE(SUCCEEDED(device->CreateBuffer(&buffer_desc, &init, &buffer)));
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffer.GetAddressOf());
      context->CSSetConstantBuffers(bind.BindPoint, 1, buffer.GetAddressOf());
      buffers.push_back(buffer);
    } else if (bind.Type == D3D_SIT_TEXTURE || bind.Type == D3D_SIT_STRUCTURED) {
      const auto found = bindings.views.find(name);
      if (found == bindings.views.end()) {
        std::printf("no view for %s\n", name.c_str());
        std::exit(1);
      }
      ID3D11ShaderResourceView* view = found->second.Get();
      ComPtr<ID3D11Resource> resource;
      view->GetResource(&resource);
      ComPtr<ID3D11Texture2D> chart;
      D3D11_TEXTURE2D_DESC chart_desc = {};
      if (SUCCEEDED(resource.As(&chart))) {
        chart->GetDesc(&chart_desc);
      }
      if (chart_desc.Width == WIDTH && chart_desc.Height == HEIGHT) {
        // Another format would drop the copies below and tile the previous chart, uniformly: no tile check sees that.
        REQUIRE(chart_desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT);
        const auto [tiled, first_use] = tiled_inputs.try_emplace(view, tiled_inputs.size());
        if (tiled->second == screen.inputs.size()) {
          screen.inputs.push_back(tw_test::MakeScreenTarget(device.Get()));
        }
        const tw_test::ScreenTarget& input = screen.inputs[tiled->second];
        if (first_use) {
          // Bit-exact copies, each between two resources: D3D11's CopySubresourceRegion needs source and destination
          // to be different subresources, so the old doubling within one texture was invalid usage (undefined), not a
          // race. Keep the strip (z5r_: 146k strip tilings back to back, every input tile-equal). The chart along the
          // strip, then the strip down the input; whole tiles only (a partial last copy would fall off the screen and
          // be dropped).
          static_assert(tw_test::SCREEN_WIDTH % WIDTH == 0 && tw_test::SCREEN_HEIGHT % HEIGHT == 0);
          for (UINT x = 0; x < tw_test::SCREEN_WIDTH; x += WIDTH) {
            context->CopySubresourceRegion(screen.strip.Get(), 0, x, 0, 0, chart.Get(), 0, nullptr);
          }
          for (UINT y = 0; y < tw_test::SCREEN_HEIGHT; y += HEIGHT) {
            context->CopySubresourceRegion(input.texture.Get(), 0, 0, y, 0, screen.strip.Get(), 0, nullptr);
          }
        }
        view = input.view.Get();
      }
      context->PSSetShaderResources(bind.BindPoint, 1, &view);
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      context->PSSetSamplers(bind.BindPoint, 1, linear_clamp.GetAddressOf());
    }
  }
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader((vertex_shader != nullptr ? vertex_shader : full_screen.Get()), nullptr, 0);
  context->PSSetShader(shader.pixel.Get(), nullptr, 0);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(tw_test::SCREEN_WIDTH), static_cast<float>(tw_test::SCREEN_HEIGHT), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, screen.output.target.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  tw_test::FirstTile tile = tw_test::ReadFirstTile(device.Get(), context.Get(), screen.output, WIDTH, HEIGHT);
  static int described_mismatches = 0;
  if (tile.check.mismatches != 0 && described_mismatches++ < 3) {
    // The rare draw with a few hundred pixels off its first tile (z5r_ 12-02: once in tw_rome2_thrones_v35 after the
    // strip, never in 4M+ draws of the same chain since): what the first three show, the check's failure unchanged.
    // Each input's tiles checked again (a copy that did not land) and the bad pixels' places and values (clustered by
    // tile / warp; NaN = not written, a few ulps = another compile of the shader, other = a read of something else).
    for (const auto& [chart_view, index] : tiled_inputs) {
      const tw_test::TileCheck input_check = tw_test::CheckTiles(device.Get(), context.Get(), screen.inputs[index].view.Get(), WIDTH, HEIGHT);
      std::printf("  input %zu: %u pixels off its first tile\n", index, input_check.mismatches);
    }
    D3D11_TEXTURE2D_DESC staging_desc = {};
    screen.output.texture->GetDesc(&staging_desc);
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, &staging)));
    context->CopyResource(staging.Get(), screen.output.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const auto texel = [&mapped](UINT x, UINT y) {
      Float4 value;
      std::memcpy(&value, static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch) + (size_t{x} * 16), 16);
      return value;
    };
    std::map<std::pair<UINT, UINT>, int> bad_per_tile;
    int listed = 0;
    for (UINT y = 0; y < tw_test::SCREEN_HEIGHT; ++y) {
      for (UINT x = 0; x < tw_test::SCREEN_WIDTH; ++x) {
        const Float4 drawn = texel(x, y);
        const Float4 first = texel(x % WIDTH, y % HEIGHT);
        if (std::memcmp(&drawn, &first, sizeof(Float4)) == 0) continue;
        ++bad_per_tile[{x / WIDTH, y / HEIGHT}];
        if (listed++ < 32) {
          std::printf("  (%u, %u): %.9g %.9g %.9g %.9g, first tile %.9g %.9g %.9g %.9g\n", x, y, drawn[0], drawn[1], drawn[2], drawn[3],
                      first[0], first[1], first[2], first[3]);
        }
      }
    }
    context->Unmap(staging.Get(), 0);
    for (const auto& [tile_place, count] : bad_per_tile) {
      std::printf("  tile (%u, %u): %d pixels off\n", tile_place.first, tile_place.second, count);
    }
  }
  tw_test::ClearToNaN(context.Get(), screen.output);
  bool rows_vary = false;
  for (UINT i = 0; i < WIDTH * HEIGHT && !rows_vary; ++i) {
    rows_vary = std::memcmp(&tile.texels[i], &tile.texels[i - (i % WIDTH)], sizeof(Float4)) != 0;
  }
  CHECK(tile.check.mismatches == 0 && (tile.check.shifted > 0) == rows_vary);
  if (!rows_vary) {
    ++row_constant_draws;
  }
  return std::move(tile.texels);
}

// Colours ////////////////////////////////////////////////////////////////////////////////////////////////////////////

// RenoDX's BT.709 Y (renodx::color::y::from::BT709).
static float Luminance(const Float3& c) { return 0.2126390059f * c[0] + 0.7151686788f * c[1] + 0.0721923154f * c[2]; }

static Float3 Hue(float degrees, float saturation) {
  Float3 rgb;
  for (int i = 0; i < 3; ++i) {
    const float k = std::fmod(degrees / 60.f + (i == 0 ? 5.f : (i == 1 ? 3.f : 1.f)), 6.f);
    rgb[i] = 1.f - std::max(0.f, std::min({k, 4.f - k, 1.f}));
  }
  for (float& channel : rgb) channel = 1.f - saturation * (1.f - channel);
  return rgb;
}

// The 64 columns of the bit comparison: 12 hues x 4 saturations, greys, negative channels, fire, sky, black.
static std::vector<Float3> PatternColumns() {
  std::vector<Float3> columns;
  for (int h = 0; h < 12; ++h) {
    for (const float s : {0.3f, 0.7f, 0.95f, 1.f}) columns.push_back(Hue(h * 30.f, s));
  }
  for (const float g : {1.f, 0.5f, 0.25f, 2.f}) columns.push_back({g, g, g});
  for (const Float3 c : {Float3{1.f, 0.5f, -0.05f}, Float3{-0.02f, 0.6f, 1.f}, Float3{0.8f, -0.1f, 0.2f}, Float3{1.2f, 0.9f, -0.2f}}) columns.push_back(c);
  for (const Float3 c : {Float3{1.f, 0.35f, 0.08f}, Float3{1.f, 0.5f, 0.1f}, Float3{1.f, 0.25f, 0.03f}, Float3{1.f, 0.6f, 0.2f}}) columns.push_back(c);
  for (const Float3 c : {Float3{0.3f, 0.55f, 1.f}, Float3{0.45f, 0.7f, 1.f}, Float3{0.f, 0.f, 0.f}, Float3{1e-7f, 2e-7f, 0.f}}) columns.push_back(c);
  return columns;
}

// Scene: column colour x 2^(row step), luminance-normalised so a row is one brightness for every column.
static std::vector<Float4> Scene(const std::vector<Float3>& columns, float first_stop, float stops_per_row, float white) {
  std::vector<Float4> texels(WIDTH * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float brightness = white * std::exp2(first_stop + stops_per_row * y);
    for (UINT x = 0; x < WIDTH; ++x) {
      const Float3& c = columns[x % columns.size()];
      const float y_of_c = Luminance(c);
      const float scale = (y_of_c > 1e-6f ? brightness / y_of_c : brightness);
      texels[y * WIDTH + x] = {c[0] * scale, c[1] * scale, c[2] * scale, 1.f};
    }
  }
  return texels;
}

// The game's tone mappers' inputs ///////////////////////////////////////////////////////////////////////////////////

static Words ScreenSize() {
  return F({tw_test::SCREEN_WIDTH, tw_test::SCREEN_HEIGHT, 1.f / tw_test::SCREEN_WIDTH, 1.f / tw_test::SCREEN_HEIGHT});
}
static Words Identity4x4() { return F({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}); }
// A mild grade for the bit comparison (the colour matrix: rows of output weights, the last row an offset).
static Words GradeMatrix() { return F({1.05f, 0.02f, -0.03f, 0, -0.04f, 0.97f, 0.05f, 0, 0.02f, -0.01f, 0.92f, 0, 0.01f, 0.f, 0.015f, 1}); }

// Attila: identity or an S-shaped S-curve per channel (256 x 1, the game's addressing, as the LUTs above).
static ComPtr<ID3D11ShaderResourceView> AttilaSCurve(bool identity) {
  std::vector<Float4> texels(256);
  for (int i = 0; i < 256; ++i) {
    const float x = (i + 0.5f) / 256.f;
    const float s = x * x * (3.f - 2.f * x);
    texels[i] = identity ? Float4{x, x, x, 1.f} : Float4{0.6f * x + 0.4f * s, 0.5f * x + 0.5f * s, 0.7f * x + 0.3f * s, 1.f};
  }
  return Texture2D(256, 1, texels);
}

static attila::ShaderInjectData AttilaInjection(float mode, float encoding) {
  attila::ShaderInjectData si = {};
  si.peak_white_nits = 1000.f;
  si.diffuse_white_nits = 203.f;
  si.graphics_white_nits = 203.f;
  si.gamma_correction = 1.f;
  si.swap_chain_encoding = encoding;
  si.hdr = mode;
  si.bloom = 1.f;
  si.highlights = 1.f;
  si.shadows = 1.f;
  si.cone_response_exponent = 1.f;
  si.contrast = 1.f;
  si.purity_scale = 1.f;
  si.hue_shift = 1.f;
  si.lensflare = 1.f;
  si.uvdistort = 1.f;
  si.dof = 1.f;
  si.vignette = 1.f;
  si.v31_exposure = 1.f;
  si.v31_highlights = 1.f;
  si.v31_shadows = 1.f;
  si.v31_contrast = 1.f;
  si.v31_highlight_contrast = 1.f;
  si.v31_shadow_contrast = 1.f;
  si.v31_saturation = 1.f;
  si.v31_highlight_saturation = 0.7f;
  si.v31_roll_off = 1.f;
  si.v31_gamut_compression = 1.f;
  si.v31_gamut_compression_mode = 1.f;
  si.v31_highlight_hue_shift = 0.04f;
  si.v35_exposure = 1.f;
  si.v35_highlights = 1.f;
  si.v35_shadows = 1.f;
  si.v35_contrast = 1.f;
  si.v35_highlight_contrast = 1.f;
  si.v35_shadow_contrast = 1.f;
  si.v35_saturation = 1.f;
  si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = 1.f;
  si.v35_gamut_compression = 1.f;
  si.effects_share = 1.f;
  si.sky_smooth_strength = 1.f;
  si.fog_strength = 1.f;
  si.hue_clip = 0.7f;
  return si;
}

// Thrones of Britannia: Attila's chain's rows (its own Rendering Modes 0 - 3), film grain off and god rays black (part 4's
// colours read alone).
static thrones::ShaderInjectData ThronesInjection(float mode, float encoding) {
  thrones::ShaderInjectData si = {};
  si.peak_white_nits = 1000.f;
  si.diffuse_white_nits = 203.f;
  si.graphics_white_nits = 203.f;
  si.gamma_correction = 1.f;
  si.swap_chain_encoding = encoding;
  si.uvdistort = 1.f;
  si.hdr = mode;
  si.bloom = 1.f;
  si.vignette = 1.f;
  si.godrays = 1.f;
  si.lensflare = 1.f;
  si.exposure = 1.f;
  si.highlights = 1.f;
  si.shadows = 1.f;
  si.contrast = 1.f;
  si.saturation = 1.f;
  si.cone_response_exponent = 1.f;
  si.hue_shift = 1.f;
  si.v31_exposure = 1.f;
  si.v31_highlights = 1.f;
  si.v31_shadows = 1.f;
  si.v31_contrast = 1.f;
  si.v31_highlight_contrast = 1.f;
  si.v31_shadow_contrast = 1.f;
  si.v31_saturation = 1.f;
  si.v31_highlight_saturation = 0.7f;
  si.v31_roll_off = 1.f;
  si.v31_gamut_compression = 1.f;
  si.v31_gamut_compression_mode = 1.f;
  si.v31_highlight_hue_shift = 0.04f;
  si.effects_share = 1.f;
  si.sky_smooth_strength = 1.f;
  si.fog_strength = 1.f;
  si.hue_clip = 0.4f;
  si.v35_exposure = 1.f;
  si.v35_highlights = 1.f;
  si.v35_shadows = 1.f;
  si.v35_contrast = 1.f;
  si.v35_highlight_contrast = 1.f;
  si.v35_shadow_contrast = 1.f;
  si.v35_saturation = 1.f;
  si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = 1.f;
  si.v35_gamut_compression = 1.f;
  si.dof = 1.f;
  si.someindicators = 1.f;
  si.vfxbasebrightness = 1.f;
  return si;
}

static wh3::ShaderInjectData Wh3Injection(float mode, float encoding) {
  wh3::ShaderInjectData si = {};
  si.peak_white_nits = 1000.f;
  si.diffuse_white_nits = 203.f;
  si.graphics_white_nits = 203.f;
  si.gamma_correction = 1.f;
  si.swap_chain_encoding = encoding;
  si.uvdistort = 1.f;
  si.hdr = mode;
  si.bloom = 1.f;
  si.vignette = 1.f;
  si.exposure_tpm = 1.f;
  si.highlights_tpm = 1.f;
  si.shadows_tpm = 1.f;
  si.contrast_tpm = 1.f;
  si.saturation_tpm = 1.f;
  si.exposure = 1.f;
  si.highlights = 0.7f;
  si.shadows = 1.f;
  si.contrast = 1.f;
  si.saturation = 1.f;
  si.cone_response_exponent = 1.f;
  si.lensflare = 1.f;
  si.sharpening = 1.f;
  si.render_scale_x = 1.f;
  si.render_scale_y = 1.f;
  si.dof = 1.f;
  si.hue_shift = 1.f;
  si.v31_exposure = 1.f;
  si.v31_highlights = 1.f;
  si.v31_shadows = 1.f;
  si.v31_contrast = 1.f;
  si.v31_highlight_contrast = 1.f;
  si.v31_shadow_contrast = 1.f;
  si.v31_saturation = 1.f;
  si.v31_highlight_saturation = 1.f;
  si.v31_roll_off = 1.f;
  si.v31_gamut_compression = 1.f;
  si.v31_gamut_compression_mode = 1.f;
  si.v31_highlight_hue_shift = 0.15f;
  si.v35_exposure = 1.f;
  si.v35_highlights = 1.f;
  si.v35_shadows = 1.f;
  si.v35_contrast = 1.f;
  si.v35_highlight_contrast = 1.f;
  si.v35_shadow_contrast = 1.f;
  si.v35_saturation = 1.f;
  si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = 1.f;
  si.v35_gamut_compression = 1.f;
  si.fog_strength = 1.f;
  si.shadow_map_scale = 1.f;
  si.hue_clip = 0.7f;
  return si;
}

// Attila's t00 / t09 / t10 (black and white points 0 / 1 unless given) and t01 - t08.
static Bindings AttilaToneMapper(const std::vector<Float4>& scene, bool identity_curve, float black = 0.f, float white = 1.f) {
  Bindings b;
  b.views["g_hdr_rgb_texture_sampler"] = Texture2D(WIDTH, HEIGHT, scene);
  b.views["g_hdr_rgb_bloom_texture_sampler"] = Texture2D(1, 1, {Float4{}});
  b.views["g_black_and_white_points_sampler"] = Texture2D(1, 1, {Float4{black, white, 0.f, 0.f}});
  b.views["g_scurve_texture_sampler"] = AttilaSCurve(identity_curve);
  b.words["g_screen_size"] = ScreenSize();
  b.words["g_viewport_dimensions"] = ScreenSize();
  b.words["g_render_target_dimensions"] = ScreenSize();
  b.words["g_luma_black_point"] = F({black});
  b.words["g_luma_white_point"] = F({white});
  b.words["g_luma_high_pass_threshold"] = F({0.8f});
  return b;
}

static Bindings AttilaHdrToScreen(const std::vector<Float4>& frame, bool identity_grade) {
  Bindings b;
  b.views["frame_sampler"] = Texture2D(WIDTH, HEIGHT, frame);
  b.views["gbuffer_channel_4_sampler"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{0.5f, 0.5f, 0.5f, 1.f}));
  b.views["gbuffer_channel_4_texture_ms"] = screen.grey_multisampled;
  b.views["s_fog_of_war_mask"] = Texture2D(1, 1, {Float4{1.f, 1.f, 1.f, 1.f}});
  // The Distortion-on variants' (t02, t04, t06, t08) zero offset: 127 / 255 is their -0.498039216 to the bit (0 moved the
  // frame read by 1 % of the screen: at 4K a shift across the tiles). So part 1 no longer tests a non-zero distortion
  // offset: t02 draws as t01 and t06 as t05, bit for bit.
  b.views["distortion_sampler"] =
      Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{127.f / 255.f, 127.f / 255.f, 0.f, 0.f}));
  b.words["g_screen_size"] = ScreenSize();
  b.words["g_viewport_dimensions"] = ScreenSize();
  b.words["g_render_target_dimensions"] = ScreenSize();
  b.words["inv_view_projection"] = Identity4x4();
  // The Depth of Field variants' (t03, t04, t07, t08) blur on the pixel itself: 25 taps at no offset (a 4K tile check
  // takes no spatial read), the depth finite (unbound, inv_projection made 0 / 0: every pixel black).
  b.words["inv_projection"] = Identity4x4();
  Words taps;
  for (int tap = 0; tap < 25; ++tap) {
    taps.insert(taps.end(), {0u, 0u, std::bit_cast<uint32_t>(1.f), 0u});
  }
  b.words["sample_data_5x5"] = taps;
  b.words["blur_kernel_scale"] = F({1.f});
  b.words["colour_matrix"] = identity_grade ? Identity4x4() : GradeMatrix();
  b.words["g_brightness"] = F({1.f});
  b.words["g_gamma_output"] = F({2.f});
  b.words["g_inv_gamma_output"] = F({0.5f});
  return b;
}

static Bindings Wh3ToneMapper(const std::vector<Float4>& scene, bool identity_grade, float brightness, float burn) {
  Bindings b;
  b.views["g_hdr_rgb_texture"] = Texture2D(WIDTH, HEIGHT, scene);
  b.views["g_hdr_rgb_bloom_texture"] = Texture2D(1, 1, {Float4{}});
  b.views["distortion_texture"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
  b.views["gbuffer_channel_3_texture"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
  b.views["gbuffer_channel_4_texture"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
  const auto lut = IdentityLut3D(32);
  for (const char* name : {"lut_texture_1", "lut_texture_2", "lut_texture_3", "lut_secondary_texture_1", "lut_secondary_texture_2",
                           "lut_secondary_texture_3"}) {
    b.views[name] = lut;
  }
  b.views["g_auto_exposure_input_buffer"] = Structured(std::vector<float>{brightness});
  b.words["g_screen_size"] = ScreenSize();
  b.words["g_brightness"] = F({1.f});
  b.words["g_gamma_output"] = F({2.2f});
  b.words["g_inv_gamma_output"] = F({1.f / 2.2f});
  b.words["g_tone_mapping_brightness"] = F({brightness});
  b.words["g_tone_mapping_burn"] = F({burn});
  b.words["g_use_auto_exposure"] = {1u};
  b.words["colour_matrix"] = identity_grade ? Identity4x4() : GradeMatrix();
  b.words["lut_weights"] = identity_grade ? F({1, 0, 0, 0, 0, 0, 0, 0, 0}) : F({0.5f, 0, 0, 0, 0.3f, 0, 0, 0, 0.2f});
  b.words["overscan"] = F({1.f});
  return b;
}

// Warhammer's t00 (D275C403: Attila's tone mapper plus the stock whiteout), black and white points 0 / 1, the identity
// or AttilaSCurve's S-curve; whiteout from 0 to 10 (its bloom_buffer in ATN's 2026-11-14 battle traces; his campaign's
// 0.144 / 10).
static Bindings Wh1ToneMapper(const std::vector<Float4>& scene, bool identity_curve, float whiteout_start = 0.f) {
  Bindings b;
  b.views["g_hdr_rgb_texture"] = Texture2D(WIDTH, HEIGHT, scene);
  b.views["g_hdr_rgb_bloom_texture"] = Texture2D(1, 1, {Float4{}});
  b.views["g_black_and_white_points"] = Texture2D(1, 1, {Float4{0.f, 1.f, 0.f, 0.f}});
  b.views["g_scurve_texture"] = AttilaSCurve(identity_curve);
  b.words["g_screen_size"] = ScreenSize();
  b.words["g_viewport_dimensions"] = ScreenSize();
  b.words["g_whiteout_start"] = F({whiteout_start});
  b.words["g_whiteout_end"] = F({10.f});
  return b;
}

// Warhammer II's t00 (2333E142: Extended Reinhard on the luminance, white 1 / burn - 0.999), brightness 1 and a map's
// burn (0.1 - 0.5, part 5).
static Bindings Wh2ToneMapper(const std::vector<Float4>& scene, float burn) {
  Bindings b;
  b.views["g_hdr_rgb_texture"] = Texture2D(WIDTH, HEIGHT, scene);
  b.views["g_hdr_rgb_bloom_texture"] = Texture2D(1, 1, {Float4{}});
  b.words["g_screen_size"] = ScreenSize();
  b.words["g_viewport_dimensions"] = ScreenSize();
  b.words["g_tone_mapping_brightness"] = F({1.f});
  b.words["g_tone_mapping_burn"] = F({burn});
  return b;
}

// t01's inputs: the scene at its frame, an identity grade (colour matrix, LUTs), no fog of war, god rays or glow, in-game
// gamma 2.0 (the games' default 20); Troy's and Pharaoh's post-processing bypassed (their tone mapper on the raw handoff).
static Bindings GammaBindings(const std::vector<Float4>& scene) {
  Bindings b = AttilaHdrToScreen(scene, true);
  const auto zero = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
  b.views["god_rays_sampler"] = zero;
  b.views["frame_texture"] = b.views["frame_sampler"];
  b.views["gbuffer_channel_4_texture"] = b.views["gbuffer_channel_4_sampler"];
  b.views["t_fog_of_war_mask"] = b.views["s_fog_of_war_mask"];
  // The game's neutral distortion (128 / 255: no offset; 0 moves the game's own bytes' frame read by 0.01 of the screen,
  // the add-on's ignores it at Distortion 0).
  b.views["distortion_texture"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{128.f / 255.f, 128.f / 255.f, 0.f, 0.f}));
  for (const char* name : {"god_rays_texture", "glow_texture1", "grain_texture", "rain_texture", "t_shroud_clouds"}) b.views[name] = zero;
  const auto lut = IdentityLut3D(32);
  for (const char* name : {"lut_texture", "lut_texture_1", "lut_texture_2", "lut_texture_3"}) b.views[name] = lut;
  b.words["lut_weights"] = F({1, 0, 0, 0, 0, 0, 0, 0, 0});
  b.words["lut_strength"] = F({1.f});
  b.words["overscan"] = F({1.f});
  b.words["disable_post_processing"] = F({1.f});
  b.words["post_processing_strength"] = F({1.f});
  return b;
}

// The TW add-ons' defaults where a game has the slider (Hue Clip 0.7); Extended's grading at identity.
template <typename T>
static T TwInjection(float mode, float encoding, float correction, float peak) {
  T si = {};
  si.peak_white_nits = peak;
  si.diffuse_white_nits = 203.f;
  si.graphics_white_nits = 203.f;
  si.gamma_correction = correction;
  si.swap_chain_encoding = encoding;
  si.hdr = mode;
  si.bloom = 1.f;
  si.vignette = 1.f;
  si.exposure = si.highlights = si.shadows = si.contrast = si.saturation = si.cone_response_exponent = 1.f;
  si.hue_shift = 1.f;
  si.v31_exposure = si.v31_highlights = si.v31_shadows = si.v31_contrast = 1.f;
  si.v31_highlight_contrast = si.v31_shadow_contrast = si.v31_saturation = 1.f;
  si.v31_highlight_saturation = 0.7f;
  si.v31_roll_off = si.v31_gamut_compression = si.v31_gamut_compression_mode = 1.f;
  si.v31_highlight_hue_shift = 0.04f;
  si.v35_exposure = si.v35_highlights = si.v35_shadows = si.v35_contrast = 1.f;
  si.v35_highlight_contrast = si.v35_shadow_contrast = si.v35_saturation = si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = si.v35_gamut_compression = 1.f;
  si.hue_clip = 0.7f;
  if constexpr (requires(T t) { t.godrays; }) {
    si.godrays = 1.f;
  }
  if constexpr (requires(T t) { t.exposure_tpm; }) {
    si.exposure_tpm = si.highlights_tpm = si.shadows_tpm = si.contrast_tpm = si.saturation_tpm = 1.f;
  }
  return si;
}

// The tone mappers' outputs as linear BT.709 relative to the UI's white, decoded in their frame's gamma (FrameGamma).
static Float3 Decode(const Float4& o, float gamma) {
  Float3 c;
  for (int i = 0; i < 3; ++i) c[i] = std::copysign(std::pow(std::abs(o[i]), gamma), o[i]);
  return c;
}

// The frame's gamma, as the swap chain proxy decodes it (twattila/frame_gamma.hlsli TW_FRAME_GAMMA): 2.2 with Gamma
// Correction, 2.0 without, in every mode on every display (fa8_ B1 'fix A', 2026-11-26: no SDR-display swap).
static float FrameGamma(float correction) {
  return (correction != 0.f) ? 2.2f : 2.f;
}

static Float3 Bt709ToBt2020(const Float3& c) {
  return {0.6274040f * c[0] + 0.3292820f * c[1] + 0.0433136f * c[2], 0.0690970f * c[0] + 0.9195400f * c[1] + 0.0113612f * c[2],
          0.0163916f * c[0] + 0.0880132f * c[1] + 0.8955950f * c[2]};
}

// OkLab (Ottosson) from linear BT.709: {L, a, b}.
static Float3 OkLab(const Float3& c) {
  const float l = 0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2];
  const float m = 0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2];
  const float s = 0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2];
  const float l3 = std::cbrt(l), m3 = std::cbrt(m), s3 = std::cbrt(s);
  return {0.2104542553f * l3 + 0.7936177850f * m3 - 0.0040720468f * s3, 1.9779984951f * l3 - 2.4285922050f * m3 + 0.4505937099f * s3,
          0.0259040371f * l3 + 0.7827717662f * m3 - 0.8086757660f * s3};
}

// PsychoV35's cones of a linear BT.709 colour over white's (test35.hlsl: BT.709 -> XYZ -> its LMS). Their mean is the
// target fit's, under 0 where the pixel is below black; a cone under 0 is beyond the spectral locus.
static std::array<double, 3> Cones(const Float3& c) {
  constexpr double TO_XYZ[3][3] = {{.4123907993, .3575843394, .1804807884}, {.2126390059, .7151686788, .0721923154},
                                   {.0193308187, .1191947798, .9505321522}};
  constexpr double TO_LMS[3][3] = {{.2670502842655792, .8471990148492798, -.03470416612462053},
                                   {-.38706882411220156, 1.165429935890458, .10302286696614202},
                                   {.026727793989083093, -.02729131667566509, .5333267257603284}};
  std::array<double, 3> cones = {};
  for (int cone = 0; cone < 3; ++cone) {
    double lms = 0.0;
    double white = 0.0;
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        lms += TO_LMS[cone][i] * TO_XYZ[i][j] * c[j];
        white += TO_LMS[cone][i] * TO_XYZ[i][j];
      }
    }
    cones[cone] = lms / white;
  }
  return cones;
}

static double ConeMean(const Float3& c) {
  const auto cones = Cones(c);
  return (cones[0] + cones[1] + cones[2]) / 3.0;
}

// A cone under 0: beyond the spectral locus (part 3's (1.2, 0.9, -0.2): its S cone).
static bool BeyondLocus(const Float3& c) {
  const auto cones = Cones(c);
  return std::min({cones[0], cones[1], cones[2]}) < 0.0;
}

// 1. Bits //////////////////////////////////////////////////////////////////////////////////////////////////////////

struct Pair {
  Shader before;
  Shader after;
};

static int CompareBits(const char* name, const Pair& pair, const Bindings& bindings) {
  const auto a = Draw(pair.before, bindings);
  const auto b = Draw(pair.after, bindings);
  // Part 1's chart varies along every row: one value everywhere compares nothing (Draw's control accepts it).
  const bool varies =
      std::ranges::any_of(a, [&a](const Float4& texel) { return std::memcmp(&texel, &a[0], sizeof(Float4)) != 0; });
  if (!varies) {
    std::printf("  %s: one value everywhere (%.9g %.9g %.9g %.9g)\n", name, a[0][0], a[0][1], a[0][2], a[0][3]);
  }
  CHECK(varies);
  int different = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::memcmp(&a[i], &b[i], sizeof(Float4)) != 0) {
      if (different == 0) {
        std::printf("  %s pixel %zu: %.9g %.9g %.9g vs %.9g %.9g %.9g\n", name, i, a[i][0], a[i][1], a[i][2], b[i][0], b[i][1], b[i][2]);
      }
      ++different;
    }
  }
  return different;
}

// Slider sets for the bit comparison: defaults, then everything moved (V30 and V31 alike).
static void MoveAttilaSliders(attila::ShaderInjectData* si, int set) {
  if (set == 0) return;
  si->highlights = 1.3f;
  si->shadows = 0.8f;
  si->contrast = 1.15f;
  si->purity_scale = 1.25f;
  si->cone_response_exponent = 0.9f;
  si->hue_shift = 1.6f;
  si->v31_exposure = 1.4f;
  si->v31_highlights = 1.2f;
  si->v31_shadows = 0.85f;
  si->v31_contrast = 1.1f;
  si->v31_highlight_contrast = 1.2f;
  si->v31_shadow_contrast = 0.9f;
  si->v31_flare = 0.002f;
  si->v31_saturation = 1.2f;
  si->v31_dechroma = 0.3f;
  si->v31_highlight_saturation = 1.3f;
  si->v31_roll_off = 0.5f;
  si->v31_gamut_compression = (set == 1 ? 0.f : 1.f);
  si->v31_gamut_compression_mode = (set == 1 ? 0.f : 3.f);
  si->v31_highlight_hue_shift = 0.5f;
  si->v31_highlight_saturation_shift = 0.4f;
  si->v35_exposure = 1.3f;
  si->v35_highlights = 1.15f;
  si->v35_shadows = 0.9f;
  si->v35_contrast = 1.2f;
  si->v35_highlight_contrast = 0.8f;
  si->v35_shadow_contrast = 1.1f;
  si->v35_flare = 0.05f;
  si->v35_saturation = 0.8f;
  si->v35_dechroma = 0.5f;
  si->v35_highlight_saturation = 1.4f;
  si->v35_roll_off = 1.6f;
  si->v35_gamut_compression = 0.4f;
  si->gamma_correction = (set == 1 ? 0.f : 1.f);
  si->bloom = 0.6f;
}

static void MoveWh3Sliders(wh3::ShaderInjectData* si, int set) {
  if (set == 0) return;
  si->exposure_tpm = 1.3f;
  si->highlights_tpm = 1.2f;
  si->shadows_tpm = 0.8f;
  si->contrast_tpm = 1.1f;
  si->saturation_tpm = 1.2f;
  si->exposure = 1.2f;
  si->highlights = 1.1f;
  si->shadows = 0.9f;
  si->contrast = 1.05f;
  si->saturation = 1.2f;
  si->cone_response_exponent = 0.9f;
  si->hue_shift = 1.5f;
  si->v31_exposure = 1.4f;
  si->v31_highlights = 1.2f;
  si->v31_shadows = 0.85f;
  si->v31_contrast = 1.1f;
  si->v31_highlight_contrast = 1.2f;
  si->v31_shadow_contrast = 0.9f;
  si->v31_flare = 0.002f;
  si->v31_saturation = 1.2f;
  si->v31_dechroma = 0.3f;
  si->v31_highlight_saturation = 1.3f;
  si->v31_roll_off = 0.5f;
  si->v31_gamut_compression = 1.f;  // between 0 and 1 the row scales the fit now, it switched it on before (R-2336 S3)
  si->v31_gamut_compression_mode = (set == 1 ? 0.f : 3.f);
  si->v31_highlight_hue_shift = 0.5f;
  si->v31_highlight_saturation_shift = 0.4f;
  si->v35_exposure = 1.3f;
  si->v35_highlights = 1.15f;
  si->v35_shadows = 0.9f;
  si->v35_contrast = 1.2f;
  si->v35_highlight_contrast = 0.8f;
  si->v35_shadow_contrast = 1.1f;
  si->v35_flare = 0.05f;
  si->v35_saturation = 0.8f;
  si->v35_dechroma = 0.5f;
  si->v35_highlight_saturation = 1.4f;
  si->v35_roll_off = 1.6f;
  si->v35_gamut_compression = 0.4f;
  si->gamma_correction = (set == 1 ? 0.f : 1.f);
  si->bloom = 0.6f;
}

static void TestBits(const std::map<std::string, Pair>& shaders) {
  const auto columns = PatternColumns();
  const auto scene = Scene(columns, -6.f, 0.4f, 1.f);
  // WH3's t00 since 2026-11-16: its frame in the frame's gamma (2.0 without Gamma Correction, d3d6425b's 2.2): the picture
  // compared, within 1e-5 of each pixel's brightest channel.
  const auto different_pictures = [](const char* name, const Pair& pair, const Bindings& bindings, float before_gamma, float after_gamma) {
    const auto a = Draw(pair.before, bindings);
    const auto b = Draw(pair.after, bindings);
    int different = 0;
    for (size_t i = 0; i < a.size(); ++i) {
      const Float3 before = Decode(a[i], before_gamma);
      const Float3 after = Decode(b[i], after_gamma);
      const float brightest = std::max({1e-6f, std::abs(before[0]), std::abs(before[1]), std::abs(before[2])});
      bool moved = false;
      for (int c = 0; c < 3; ++c) moved = moved || !(std::abs(after[c] - before[c]) <= 1e-5f * brightest);
      if (moved && different == 0) {
        std::printf("  %s pixel %zu: %.9g %.9g %.9g vs %.9g %.9g %.9g\n", name, i, before[0], before[1], before[2], after[0], after[1], after[2]);
      }
      if (moved) ++different;
    }
    return different;
  };
  int draws = 0;
  int total_different = 0;
  for (const auto& [name, pair] : shaders) {
    // Rome II's t00 / t01: part 4's chain alone (run.ps1: no bit comparison); Attila's bindings here leave its black and white
    // points unbound. The five games' t01 (g_): part 7 alone. Thrones' t00 / t01 (th_): parts 4 and 8 alone.
    if (name.starts_with("r_") || name.starts_with("g_") || name.starts_with("th_")) continue;
    const bool wh3_shader = name.starts_with("w_");
    const bool tone_mapper = (name == "a_t00" || name == "a_t09" || name == "a_t10");
    // Attila's hdr_to_screen since 2026-11-16: Gamma Correction acts in every Rendering Mode and Rendering Mode SDR's
    // Paper White is scaled in the frame's gamma (tw_vanilla_exact checks both); the HDR modes without it keep their bits.
    const bool attila_output = !wh3_shader && !tone_mapper;
    // WH3's Rendering Mode SDR and Gamma Correction: tw_vanilla_exact and part 7.
    const std::vector<float> modes = (wh3_shader ? std::vector<float>{1.f, 2.f, 3.f}
                                                 : (attila_output ? std::vector<float>{1.f, 2.f} : std::vector<float>{0.f, 1.f, 2.f}));
    int different = 0;
    for (const float mode : modes) {
      for (const float encoding : {0.f, 1.f, 2.f}) {
        for (int set = 0; set < 3; ++set) {
          if (mode == 0.f && set == 2) continue;
          Bindings bindings;
          if (wh3_shader) {
            bindings = Wh3ToneMapper(scene, set != 1, 0.9f, set == 0 ? 0.1f : 0.5f);
            auto si = Wh3Injection(mode, encoding);
            MoveWh3Sliders(&si, set);
            si.gamma_correction = 0.f;
            bindings.injection = Bytes(si);
          } else {
            bindings = (tone_mapper ? AttilaToneMapper(scene, set == 0, 0.002f, 1.6f) : AttilaHdrToScreen(scene, set == 0));
            auto si = AttilaInjection(mode, encoding);
            MoveAttilaSliders(&si, set);
            if (attila_output) si.gamma_correction = 0.f;
            bindings.injection = Bytes(si);
          }
          const std::string label = name + " mode " + std::to_string(static_cast<int>(mode)) + " output " +
                                    std::to_string(static_cast<int>(encoding)) + " sliders " + std::to_string(set);
          different += wh3_shader ? different_pictures(label.c_str(), pair, bindings, 2.2f, 2.f) : CompareBits(label.c_str(), pair, bindings);
          ++draws;
        }
      }
    }
    std::printf("1. %s: modes %s, %d pixels different\n", name.c_str(),
                wh3_shader ? "Extended / V30 / V31 (Gamma Correction off, the picture)"
                           : (attila_output ? "V30 / V31 (Gamma Correction off)" : "SDR / V30 / V31"),
                different);
    total_different += different;
  }
  std::printf("1. %d draws of %u x %u pixels (%u x %u tiles) on each side, %d chart pixels different\n", draws, tw_test::SCREEN_WIDTH,
              tw_test::SCREEN_HEIGHT, WIDTH, HEIGHT, total_different);
  CHECK(total_different == 0);
}

// 1b. X43: a pixel with BT.709 Y <= 0 ((-0.3, 0, 0.6): Y = -0.020, positive cone mean) through Attila's t00 / t09 / t10 ->
// t01 gives a black input's values, as the stock t00 does (its scale n is 0 there), in every Rendering Mode, output and
// black / white point pair. Thrones' and WH1's tone mappers clamp each channel to >= 0 first (this pixel is their blue
// (0, 0, 0.6), Y > 0), so only an all-black pixel has Y <= 0 there and their scale's 0 changes nothing. Control:
// -Before's Attila chain (scale 1 for Y <= 0) passes the pixel unexposed: not black.
static void TestNegativeLuminance(const std::map<std::string, Pair>& shaders) {
  std::vector<Float4> pixel(WIDTH * HEIGHT);
  for (UINT i = 0; i < WIDTH * HEIGHT; ++i) {
    const float brightness = std::exp2(-4.f + 8.f * static_cast<float>(i / WIDTH) / HEIGHT);
    pixel[i] = {-0.3f * brightness, 0.f, 0.6f * brightness, 1.f};
  }
  const std::vector<Float4> black(WIDTH * HEIGHT, Float4{0.f, 0.f, 0.f, 1.f});
  const auto chain = [](const Shader& tone_mapper, const Shader& hdr_to_screen, const std::vector<Float4>& scene,
                        const std::vector<uint8_t>& injection, float black_point, float white_point) {
    Bindings first = AttilaToneMapper(scene, true, black_point, white_point);
    first.injection = injection;
    Bindings second = AttilaHdrToScreen(Draw(tone_mapper, first), true);
    second.views["god_rays_sampler"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
    second.injection = injection;
    return Draw(hdr_to_screen, second);
  };
  int after_lit = 0;
  int before_lit = 0;
  for (const float mode : {0.f, 1.f, 2.f, 3.f}) {
    for (const float encoding : {0.f, 1.f, 2.f}) {
      for (const auto& [black_point, white_point] : {std::pair{0.f, 1.f}, std::pair{0.002f, 1.6f}}) {
        const auto attila_injection = Bytes(AttilaInjection(mode, encoding));
        const auto lit = [&](const char* name, const Shader& tone_mapper, const Shader& hdr_to_screen,
                             const std::vector<uint8_t>& injection, bool print) {
          const auto a = chain(tone_mapper, hdr_to_screen, pixel, injection, black_point, white_point);
          const auto b = chain(tone_mapper, hdr_to_screen, black, injection, black_point, white_point);
          int count = 0;
          for (size_t i = 0; i < a.size(); ++i) {
            // By value: -0 (the negative channel x 0) is black.
            if (a[i][0] == b[i][0] && a[i][1] == b[i][1] && a[i][2] == b[i][2]) continue;
            if (print && count == 0) {
              std::printf("  %s mode %g output %g points %g / %g pixel %zu: %.9g %.9g %.9g vs black's %.9g %.9g %.9g\n", name, mode,
                          encoding, black_point, white_point, i, a[i][0], a[i][1], a[i][2], b[i][0], b[i][1], b[i][2]);
            }
            ++count;
          }
          return count;
        };
        for (const char* name : {"a_t00", "a_t09", "a_t10"}) {
          after_lit += lit(name, shaders.at(name).after, shaders.at("a_t01").after, attila_injection, true);
          before_lit += lit(name, shaders.at(name).before, shaders.at("a_t01").before, attila_injection, false);
        }
      }
    }
  }
  std::printf("1b. Y <= 0 pixel (-0.3, 0, 0.6): %d pixels not black (control, -Before's Attila chain: %d)\n", after_lit, before_lit);
  CHECK(after_lit == 0);
  CHECK(before_lit > 0);
}

// 2. Hue Clip alone ////////////////////////////////////////////////////////////////////////////////////////////////

struct HueClipCase {
  Float4 color_and_strength;
  Float4 clip_scale;
};

// A compute harness (hue_clip.hlsl, v35_edges.hlsl): one case per thread, a float4 out each; `injection`: the
// shader_injection cbuffer's bytes (b13) for a harness that reads SI.
template <typename Case>
static std::vector<Float4> RunCompute(const std::filesystem::path& path, const std::vector<Case>& cases,
                                      const std::vector<uint8_t>& injection = {}) {
  const auto code = ReadFile(path);
  REQUIRE(!code.empty());
  ComPtr<ID3D11ComputeShader> shader;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)));
  std::vector<Case> padded = cases;
  padded.resize((cases.size() + 63) / 64 * 64, Case{});
  const auto input = Structured(padded);
  const D3D11_BUFFER_DESC desc = {static_cast<UINT>(padded.size() * 16), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                                  D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
  ComPtr<ID3D11Buffer> output;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &output)));
  ComPtr<ID3D11UnorderedAccessView> output_view;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), nullptr, &output_view)));
  context->ClearState();
  if (!injection.empty()) {
    std::vector<uint8_t> data((injection.size() + 15u) & ~size_t{15}, 0);
    std::memcpy(data.data(), injection.data(), injection.size());
    const D3D11_BUFFER_DESC constants_desc = {static_cast<UINT>(data.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA constants_init = {data.data(), 0, 0};
    ComPtr<ID3D11Buffer> constants;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&constants_desc, &constants_init, &constants)));
    context->CSSetConstantBuffers(13, 1, constants.GetAddressOf());
  }
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, input.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->Dispatch(static_cast<UINT>(padded.size() / 64), 1, 1);
  D3D11_BUFFER_DESC staging_desc = desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  staging_desc.MiscFlags = 0;
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Float4> results(cases.size());
  std::memcpy(results.data(), mapped.pData, cases.size() * 16);
  context->Unmap(staging.Get(), 0);
  return results;
}

// Where the middle channel sits between the smallest and the largest, by magnitude.
static float MiddlePlace(const Float3& c) {
  const Float3 m = {std::abs(c[0]), std::abs(c[1]), std::abs(c[2])};
  const float low = std::min({m[0], m[1], m[2]});
  const float high = std::max({m[0], m[1], m[2]});
  const float middle = m[0] + m[1] + m[2] - low - high;
  return high > low ? (middle - low) / (high - low) : 0.f;
}

static void TestHueClip(const std::filesystem::path& folder) {
  struct Expect {
    const char* name;
    Float3 color;
    float strength;
    float clip_scale;
  };
  const std::vector<Expect> expects = {
      {"fire orange, 4x the clip", {4.f, 1.2f, 0.2f}, 1.f, 1.f},
      {"fire orange, half", {4.f, 1.2f, 0.2f}, 0.5f, 1.f},
      {"fire orange at the clip", {1.f, 0.35f, 0.08f}, 1.f, 1.f},
      {"sky blue, 2x the clip", {0.7f, 1.1f, 2.f}, 1.f, 1.f},
      {"sky blue at the clip", {0.35f, 0.55f, 1.f}, 1.f, 1.f},
      {"grey", {0.5f, 0.5f, 0.5f}, 1.f, 1.f},
      {"bright grey", {30.f, 30.f, 30.f}, 1.f, 1.f},
      {"negative blue", {2.f, 0.5f, -0.1f}, 1.f, 1.f},
      {"negative red", {-0.05f, 0.9f, 1.6f}, 1.f, 1.f},
      {"strength 0", {4.f, 1.2f, 0.2f}, 0.f, 1.f},
      {"dark fire (1/64 of the clip)", {1.f / 64.f, 0.35f / 64.f, 0.08f / 64.f}, 1.f, 1.f},
      {"fire, clip at 0.25 (WH3's scale)", {1.f, 0.3f, 0.05f}, 1.f, 4.f},
      {"black", {0.f, 0.f, 0.f}, 1.f, 1.f},
  };
  std::vector<HueClipCase> cases;
  for (const auto& e : expects) cases.push_back({{e.color[0], e.color[1], e.color[2], e.strength}, {e.clip_scale, 0, 0, 0}});
  const auto attila_results = RunCompute(folder / "hue_clip_twattila.cso", cases);
  for (size_t i = 0; i < expects.size(); ++i) {
    const auto& e = expects[i];
    const Float3 out = {attila_results[i][0], attila_results[i][1], attila_results[i][2]};
    const float y_in = Luminance(e.color);
    const float y_out = Luminance(out);
    const float place_in = MiddlePlace(e.color);
    const float place_out = MiddlePlace(out);
    std::printf("2. %-34s (%.4g %.4g %.4g) -> (%.4g %.4g %.4g): middle place %.3f -> %.3f, Y %.6g -> %.6g\n", e.name, e.color[0],
                e.color[1], e.color[2], out[0], out[1], out[2], place_in, place_out, y_in, y_out);
    for (int c = 0; c < 3; ++c) {
      CHECK(std::isfinite(out[c]));
      CHECK(std::signbit(out[c]) == std::signbit(e.color[c]) || out[c] == 0.f);
    }
    if (y_in > 0.f) CHECK(std::abs(y_out - y_in) <= 1e-5f * y_in);
    // The smallest and the largest magnitude keep their ratio (only the middle channel moves before the luminance).
    const auto ratio = [](const Float3& c) {
      const float low = std::min({std::abs(c[0]), std::abs(c[1]), std::abs(c[2])});
      const float high = std::max({std::abs(c[0]), std::abs(c[1]), std::abs(c[2])});
      return high > 0.f ? low / high : 0.f;
    };
    CHECK(std::abs(ratio(out) - ratio(e.color)) <= 1e-5f);
    const bool unchanged = (e.strength == 0.f || place_in == 0.f && e.color[0] == e.color[1] && e.color[1] == e.color[2]);
    if (unchanged) {
      CHECK(std::memcmp(out.data(), e.color.data(), 12) == 0);
    } else if (std::string(e.name).starts_with("dark")) {
      CHECK(std::abs(place_out - place_in) < 0.005f);
    } else if (std::string(e.name) != "black") {
      CHECK(place_out > place_in + 0.01f);  // the middle channel toward the largest: fire yellower, sky bluer-cyan
    }
  }
}

// 3. PsychoV35 through the chain ///////////////////////////////////////////////////////////////////////////////////

struct Chain {
  const Pair* attila_tone_mapper;
  const Pair* attila_hdr_to_screen;
  const Pair* wh3;
  const Shader* curves;  // hue_curves.hlsl (part 5)
  const Pair* rome2_tone_mapper;  // part 4
  const Pair* rome2_hdr_to_screen;
  const Shader* ruse_post;  // parts 3, 4 and 6
  const Pair* thrones_tone_mapper;  // parts 4 and 8
  const Pair* thrones_hdr_to_screen;
  const Shader* wh1_tone_mapper;  // parts 3, 4 and 8 (this tree alone)
  const Shader* wh1_hdr_to_screen;
  const Shader* wh2_tone_mapper;
  const Shader* wh2_hdr_to_screen;
};

// Linear BT.709 in units of the UI's white (x graphics nits = nits) of PsychoV35's (or the SDR mode's) output; the
// identity S-curve unless `identity_curve` is false (AttilaSCurve's S).
static std::vector<Float3> RunAttila(const Chain& chain, const std::vector<Float4>& scene, const attila::ShaderInjectData& si,
                                     bool identity_curve = true) {
  Bindings first = AttilaToneMapper(scene, identity_curve);
  first.injection = Bytes(si);
  const auto handoff = Draw(chain.attila_tone_mapper->after, first);
  Bindings second = AttilaHdrToScreen(handoff, true);
  second.injection = Bytes(si);
  const auto output = Draw(chain.attila_hdr_to_screen->after, second);
  const float frame_gamma = FrameGamma(si.gamma_correction);
  std::vector<Float3> linear;
  for (const auto& o : output) linear.push_back(Decode(o, frame_gamma));
  return linear;
}

// Thrones of Britannia's t00 (Attila's game bytes, Thrones' build) -> t01 (D0FAF089: Attila's t01 with god rays and film
// grain), the identity S-curve, decoded as RunAttila's.
static std::vector<Float3> RunThrones(const Chain& chain, const std::vector<Float4>& scene, const thrones::ShaderInjectData& si) {
  Bindings first = AttilaToneMapper(scene, true);
  first.injection = Bytes(si);
  const auto handoff = Draw(chain.thrones_tone_mapper->after, first);
  Bindings second = AttilaHdrToScreen(handoff, true);
  second.views["god_rays_sampler"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
  second.injection = Bytes(si);
  const auto output = Draw(chain.thrones_hdr_to_screen->after, second);
  const bool sdr_mode_on_sdr = (si.swap_chain_encoding == 2.f && si.hdr < 0.5f);
  const float frame_gamma = ((si.gamma_correction != 0.f) != sdr_mode_on_sdr) ? 2.2f : 2.f;
  std::vector<Float3> linear;
  for (const auto& o : output) linear.push_back(Decode(o, frame_gamma));
  return linear;
}

static std::vector<Float3> RunWh3(const Chain& chain, const std::vector<Float4>& scene, const wh3::ShaderInjectData& si, float burn) {
  Bindings bindings = Wh3ToneMapper(scene, true, 1.f, burn);
  bindings.injection = Bytes(si);
  const auto output = Draw(chain.wh3->after, bindings);
  const float frame_gamma = FrameGamma(si.gamma_correction);
  std::vector<Float3> linear;
  for (const auto& o : output) linear.push_back(Decode(o, frame_gamma));
  return linear;
}

// Warhammer's or Warhammer II's t00 (`first`: Wh1ToneMapper / Wh2ToneMapper) -> its t01 (part 7's bindings), t01's raw output.
template <typename T>
static std::vector<Float4> DrawWarhammer(const Shader& tone_mapper, const Shader& hdr_to_screen, Bindings first,
                                         const T& si) {
  first.injection = Bytes(si);
  Bindings second = GammaBindings(Draw(tone_mapper, first));
  second.injection = Bytes(si);
  return Draw(hdr_to_screen, second);
}

// DrawWarhammer decoded as RunAttila's.
template <typename T>
static std::vector<Float3> RunWarhammer(const Shader& tone_mapper, const Shader& hdr_to_screen, const Bindings& first,
                                        const T& si) {
  const float frame_gamma = FrameGamma(si.gamma_correction);
  std::vector<Float3> linear;
  for (const auto& o : DrawWarhammer(tone_mapper, hdr_to_screen, first, si)) {
    linear.push_back(Decode(o, frame_gamma));
  }
  return linear;
}

// Rome II's settings for RunRome2: 1000 / 203 / 203 nits scRGB with Gamma Correction, every row and PsychoV35 slider at 1.
static rome2::ShaderInjectData Rome2Injection(float mode, float hue_clip) {
  rome2::ShaderInjectData si = {};
  si.peak_white_nits = 1000.f;
  si.diffuse_white_nits = 203.f;
  si.graphics_white_nits = 203.f;
  si.gamma_correction = 1.f;
  si.swap_chain_encoding = 1.f;
  si.hdr = mode;
  si.bloom = 1.f;
  si.vignette = 1.f;
  si.godrays = 1.f;
  si.v35_exposure = 1.f;
  si.v35_highlights = 1.f;
  si.v35_shadows = 1.f;
  si.v35_contrast = 1.f;
  si.v35_highlight_contrast = 1.f;
  si.v35_shadow_contrast = 1.f;
  si.v35_saturation = 1.f;
  si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = 1.f;
  si.v35_gamut_compression = 1.f;
  si.hue_clip = hue_clip;
  return si;
}

// Rome II's t00 -> t01 (part 4), Attila's settings: its black and white points as log10 and linear (x, y black 10^-4; z, w
// white 1), the identity curve unless `identity_curve` is false (AttilaSCurve's S); both modes 2.2-encoded.
static std::vector<Float3> RunRome2(const Chain& chain, const std::vector<Float4>& scene, const rome2::ShaderInjectData& si,
                                    bool identity_curve = true) {
  Bindings first = AttilaToneMapper(scene, identity_curve);
  first.views["g_black_and_white_points_sampler"] = Texture2D(1, 1, {Float4{-4.f, 1e-4f, 0.f, 1.f}});
  first.injection = Bytes(si);
  const auto handoff = Draw(chain.rome2_tone_mapper->after, first);
  Bindings second = AttilaHdrToScreen(handoff, true);
  second.views["god_rays_sampler"] = Texture2D(WIDTH, HEIGHT, std::vector<Float4>(WIDTH * HEIGHT, Float4{}));
  second.words["g_gamma_output"] = F({2.2f});
  second.words["g_inv_gamma_output"] = F({1.f / 2.2f});
  second.injection = Bytes(si);
  std::vector<Float3> linear;
  for (const auto& o : Draw(chain.rome2_hdr_to_screen->after, second)) linear.push_back(Decode(o, 2.2f));
  return linear;
}

// R.U.S.E.'s per-map grade (TPostProcess, tools/nontw/ruse/map_postprocess.tsv): its response is
// Brightness * rgb * luma^(Gamma - 1) on the gamma-encoded scene.
struct RuseGrade {
  const char* name;
  float gamma;
  float brightness;
};
constexpr RuseGrade RUSE_MENU_GRADE = {"R.U.S.E. menu (Gamma 1, Brightness 1)", 1.f, 1.f};
constexpr RuseGrade RUSE_MEDIAN_GRADE = {"R.U.S.E. median map (Gamma 1.25, Brightness 1.33)", 1.25f, 1.33f};
constexpr RuseGrade RUSE_STEEPEST_GRADE = {"R.U.S.E. m03_italie HQ (Gamma 1.6, Brightness 2)", 1.6f, 2.f};

static ruse::ShaderInjectData RuseInjection(float mode) {
  ruse::ShaderInjectData si = {};
  si.peak_white_nits = 1000.f;
  si.diffuse_white_nits = 203.f;
  si.graphics_white_nits = 203.f;
  si.swap_chain_encoding = 1.f;
  si.hdr = mode;
  si.bloom = 1.f;
  si.vignette = 1.f;
  si.motion_blur = 1.f;
  si.depth_of_field = 1.f;
  si.exposure = 1.f;
  si.highlights = 1.f;
  si.shadows = 1.f;
  si.contrast = 1.f;
  si.saturation = 1.f;
  si.cone_response_exponent = 1.f;
  si.hue_shift = 2.f;
  si.hue_clip = 1.f;
  si.v35_exposure = 1.f;
  si.v35_highlights = 1.f;
  si.v35_shadows = 1.f;
  si.v35_contrast = 1.f;
  si.v35_highlight_contrast = 1.f;
  si.v35_shadow_contrast = 1.f;
  si.v35_saturation = 1.f;
  si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = 1.f;
  si.v35_gamut_compression = 1.f;
  return si;
}

// R.U.S.E.'s post, `scene`: the light the game's SDR picture shows with Gamma = Brightness = 1 (linear BT.709, the decoded
// graded scene). The game keeps it gamma-encoded in a 10-bit target divided by HDRParam.x: at least `hdr_param` here, more
// where the scene needs it. No motion, bloom, vignette or tint. Linear BT.709 out in units of 203 nits (the proxy's white).
static std::vector<Float3> RunRuse(const Shader& post, const std::vector<Float4>& scene, const RuseGrade& grade, float hdr_param,
                                   const ruse::ShaderInjectData& si) {
  std::vector<Float4> graded;
  float highest = hdr_param;
  for (const auto& s : scene) {
    Float4 g = {0.f, 0.f, 0.f, 1.f};
    for (int c = 0; c < 3; ++c) {
      g[c] = std::copysign(std::pow(std::abs(s[c]), 1.f / 2.2f), s[c]);
      highest = std::max(highest, g[c]);
    }
    graded.push_back(g);
  }
  for (auto& g : graded) {
    for (int c = 0; c < 3; ++c) g[c] /= highest;
  }
  Bindings bindings;
  bindings.views["PrincipalMap"] = Texture2D(WIDTH, HEIGHT, graded);
  bindings.views["DownSizeMap"] = Texture2D(1, 1, {Float4{0.f, 0.f, 0.f, 1.f}});
  // The ShadowMap target's .yz: camera + object motion, 128 / 255 none.
  bindings.views["ShadowMap"] = Texture2D(1, 1, {Float4{1.f, 128.f / 255.f, 128.f / 255.f, 1.f}});
  // PostProcess[11] registers: NoiseLevel, OverlayColor, MinVignettage, VignettageExtent, BloomFactor, Gamma, Brightness,
  // SkyBrightness, Desaturation, DominantColor, DominantColorProp.
  bindings.words["PostProcess"] = F({0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, grade.gamma, 0, 0, 0,
                                     grade.brightness, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  bindings.words["PrincipalMap_HDRParam"] = F({highest, 1.f / highest});
  bindings.injection = Bytes(si);
  std::vector<Float3> linear;
  for (const auto& o : Draw(post, bindings, ruse_full_screen.Get())) linear.push_back(Decode(o, 2.2f));
  return linear;
}

// WH3's (and WH2's t00's) white in the scene: where its Extended Reinhard reaches 1 (exposure 1): x = sqrt(W),
// W = 1 / burn - 0.999.
static float Wh3White(float burn) { return std::sqrt(1.f / burn - 0.999f); }

static void CheckRamp(const char* label, const std::vector<Float3>& linear, float peak_nits, float ui_nits, bool sdr, bool gamut_fit,
                      bool monotonic, int* failures_in_ramp, const char* part = "3.") {
  int bad = 0;
  float highest_y = 0.f;
  float highest_channel = 0.f;
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const Float3& c = linear[y * WIDTH + x];
      const bool finite = std::isfinite(c[0]) && std::isfinite(c[1]) && std::isfinite(c[2]);
      const float scale = (sdr ? 1.f : ui_nits);
      const float limit = (sdr ? 1.f : peak_nits);
      const Float3 target = (sdr ? c : Bt709ToBt2020(c));
      const float lum = Luminance(c) * scale;
      const float high = std::max({target[0], target[1], target[2]}) * scale;
      const float low = std::min({target[0], target[1], target[2]}) * scale;
      highest_y = std::max(highest_y, lum);
      highest_channel = std::max(highest_channel, high);
      // Without the fit (Gamut Compression 0) Musa's V35 lands up to 0.5% over Peak near white: its mean is the cones'
      // mean, not BT.709's Y (the display clips it there).
      bool ok = finite && lum <= limit * (gamut_fit ? 1.002f : 1.01f) + 1e-3f;
      if (gamut_fit) ok = ok && high <= limit * 1.002f + 1e-3f && low >= -limit * 2e-3f;
      if (!ok) {
        if (bad == 0) std::printf("   %s: pixel %u,%u (%.6g %.6g %.6g) limit %.1f\n", label, x, y, c[0], c[1], c[2], limit);
        ++bad;
      }
    }
  }
  // Grey (column 48) never darker as the scene gets brighter.
  int darker = 0;
  for (UINT y = 1; y < HEIGHT; ++y) {
    if (Luminance(linear[y * WIDTH + 48]) + 1e-6f < Luminance(linear[(y - 1) * WIDTH + 48])) ++darker;
  }
  std::printf("%s %-58s highest Y %8.2f, channel %8.2f (limit %.0f), %d outside, grey darker %d\n", part, label, highest_y,
              highest_channel, sdr ? 1.f : peak_nits, bad, darker);
  *failures_in_ramp += bad + (monotonic ? darker : 0);
}

static void TestPsychoV35(const Chain& chain) {
  const auto columns = PatternColumns();
  // exposure, highlights, shadows, contrast, saturation, roll-off, gamut compression, hue clip
  const std::vector<std::array<float, 8>> slider_sets = {
      {1, 1, 1, 1, 1, 1, 1, 0.5f}, {1, 1, 1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 1, 1, 1},  {2, 1, 1, 1, 1, 1, 1, 0.5f},
      {1, 0.25f, 1, 1, 1, 1, 1, 0.5f}, {1, 0.5f, 1, 1, 1, 1, 1, 0.5f}, {1, 1, 0.25f, 1, 1, 1, 1, 0.5f},
      {1, 1, 0.5f, 1, 1, 1, 1, 0.5f},  {1, 1, 0.75f, 1, 1, 1, 1, 0.5f},
      {0, 1, 1, 1, 1, 1, 1, 0.5f}, {1, 0, 1, 1, 1, 1, 1, 0.5f}, {1, 2, 1, 1, 1, 1, 1, 0.5f}, {1, 1, 0, 1, 1, 1, 1, 0.5f},
      {1, 1, 2, 1, 1, 1, 1, 0.5f}, {1, 1, 1, 0, 1, 1, 1, 0.5f}, {1, 1, 1, 2, 1, 1, 1, 0.5f}, {1, 1, 1, 1, 0, 1, 1, 0.5f},
      {1, 1, 1, 1, 2, 1, 1, 0.5f}, {1, 1, 1, 1, 1, 0, 1, 0.5f}, {1, 1, 1, 1, 1, 2, 1, 0.5f}, {1, 1, 1, 1, 1, 1, 0, 0.5f},
      {2, 2, 2, 2, 2, 2, 1, 1},    {0.5f, 0, 0, 0.5f, 2, 0, 1, 1},
  };
  // Musa's own rows, at their defaults above, then at their ends with the others at theirs: highlight contrast, shadow
  // contrast, flare (as parsed: 0.1 at the slider's 1), dechroma, highlight saturation.
  constexpr std::array<float, 8> DEFAULTS = {1, 1, 1, 1, 1, 1, 1, 0.5f};
  std::vector<std::pair<std::array<float, 8>, std::array<float, 5>>> sets;
  for (const auto& s : slider_sets) sets.push_back({s, {1, 1, 0, 0, 1}});
  for (const std::array<float, 5>& e : {std::array<float, 5>{0, 1, 0, 0, 1}, {2, 1, 0, 0, 1}, {1, 0, 0, 0, 1}, {1, 2, 0, 0, 1},
                                        {1, 1, 0.1f, 0, 1}, {1, 1, 0, 1, 1}, {1, 1, 0, 0, 0}, {1, 1, 0, 0, 2}, {2, 0, 0.1f, 1, 2},
                                        {0, 2, 0.1f, 1, 0}}) {
    sets.push_back({DEFAULTS, e});
  }
  int failures_in_ramp = 0;
  for (const auto& [peak, encoding] : {std::pair{1000.f, 1.f}, std::pair{400.f, 0.f}, std::pair{1000.f, 2.f}}) {
    for (const auto& [s, e] : sets) {
      char settings[160];
      std::snprintf(settings, sizeof(settings), "%.0f nits %s, sliders %.2f %.2f %.2f %.2f %.2f %.2f %.2f hue %.1f own %.2f %.2f %.2f %.2f %.2f",
                    peak, encoding == 2.f ? "SDR" : (encoding == 0.f ? "HDR10" : "scRGB"), s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7],
                    e[0], e[1], e[2], e[3], e[4]);
      const auto move_sliders = [&s, &e](auto* si) {
        si->v35_exposure = s[0];
        si->v35_highlights = s[1];
        si->v35_shadows = s[2];
        si->v35_contrast = s[3];
        si->v35_saturation = s[4];
        si->v35_roll_off = s[5];
        si->v35_gamut_compression = s[6];
        si->hue_clip = s[7];
        si->v35_highlight_contrast = e[0];
        si->v35_shadow_contrast = e[1];
        si->v35_flare = e[2];
        si->v35_dechroma = e[3];
        si->v35_highlight_saturation = e[4];
      };
      auto a = AttilaInjection(3.f, encoding);
      auto w = Wh3Injection(4.f, encoding);
      auto w1 = TwInjection<wh1::ShaderInjectData>(3.f, encoding, 1.f, peak);
      auto w2 = TwInjection<wh2::ShaderInjectData>(4.f, encoding, 1.f, peak);
      a.peak_white_nits = w.peak_white_nits = peak;
      move_sliders(&a);
      move_sliders(&w);
      move_sliders(&w1);
      move_sliders(&w2);
      const bool sdr = (encoding == 2.f);
      const bool fit = (s[6] == 1.f);
      // V35's own Highlights under 0.5 bends white back toward mid gray (0: white at mid gray): not monotonic there.
      const bool monotonic = (s[1] >= 0.5f);
      CheckRamp((std::string("Attila ") + settings).c_str(), RunAttila(chain, Scene(columns, -8.f, 20.f / 47.f, 1.f), a), peak, 203.f, sdr,
                fit, monotonic, &failures_in_ramp);
      // WH3's Output SDR: Peak, Paper White and UI all the display's white (shared.h's OutputShaderInjection).
      CheckRamp((std::string("WH3 ") + settings).c_str(), RunWh3(chain, Scene(columns, -8.f, 20.f / 47.f, Wh3White(0.3f)), w, 0.3f),
                peak, 203.f, sdr, fit, monotonic, &failures_in_ramp);
      // Warhammer's and Warhammer II's t00 -> t01 (WH2 at burn 0.3).
      CheckRamp((std::string("WH1 ") + settings).c_str(),
                RunWarhammer(*chain.wh1_tone_mapper, *chain.wh1_hdr_to_screen, Wh1ToneMapper(Scene(columns, -8.f, 20.f / 47.f, 1.f), true), w1),
                peak, 203.f, sdr, fit, monotonic, &failures_in_ramp);
      CheckRamp((std::string("WH2 ") + settings).c_str(),
                RunWarhammer(*chain.wh2_tone_mapper, *chain.wh2_hdr_to_screen,
                             Wh2ToneMapper(Scene(columns, -8.f, 20.f / 47.f, Wh3White(0.3f)), 0.3f), w2),
                peak, 203.f, sdr, fit, monotonic, &failures_in_ramp);
      // R.U.S.E.'s Output SDR: Peak, Paper White and UI all the back buffer's 203-nit white (addon.cpp's LatchFrameInjection).
      auto r = RuseInjection(3.f);
      r.peak_white_nits = (sdr ? 203.f : peak);
      r.diffuse_white_nits = r.graphics_white_nits = 203.f;
      r.swap_chain_encoding = encoding;
      move_sliders(&r);
      CheckRamp((std::string("RUSE ") + settings).c_str(),
                RunRuse(*chain.ruse_post, Scene(columns, -8.f, 20.f / 47.f, 1.f), RUSE_MEDIAN_GRADE, 1.f, r), peak, 203.f, sdr, fit,
                monotonic, &failures_in_ramp);
    }
  }
  CHECK(failures_in_ramp == 0);
}

// 3b. Warhammer II's PsychoV35 (its Recommended: Hue Clip 100) against its Rendering Mode SDR through t00 -> t01 on grey, at every
// burn its maps have (0 - 0.83): 0.05 nits to mid grey (36.5 of 203) within 1 %; above mid grey never under PsychoV35's own picture of
// the game's curve (`stock`: that curve alone in t00), nor under the straight power's (`power`: without that curve), 0.999 x; and never
// under SDR by more than PsychoV35's own roll-off by its formula (0.999 x), which the two curves' pictures share and so don't guard.
// [This bar was 0.99 of SDR to white, Warhammer III's; the roll-off alone is x0.985 there at 1000 nits with Gamma Correction. The
// change waits for ATN's word (2026-12-22).] CONTROLS: the straight power alone misses the first; it and
// the game's curve alone are each under the other somewhere.
static void TestWh2Toe(const Chain& chain, const Shader& power, const Shader& stock) {
  // PsychoV35's own roll-off on grey `shown` (of white): peak 1000 / 203 under Gamma Correction, from 0.18, clip 100, strength 1.5.
  const auto rolled = [](float shown) {
    const float peak = std::pow(1000.f / 203.f, 2.f / 2.2f);
    const float y = std::pow(shown, 1.f / 1.1f);
    const float over = y - 0.18f;
    if (over <= 0.f) return 1.f;
    const float inverse = (peak - 0.18f) * (99.82f - over) / ((100.f - peak) * over);
    const float weight = std::exp2(-inverse / 1.5f);
    return std::pow((y - ((100.f - peak) * (over / 99.82f) * weight / (weight + inverse))) / y, 1.1f);
  };
  float control = 0.f;
  float stock_control = 1e9f;
  float power_control = 1e9f;
  for (const float burn : {0.02f, 0.05f, 0.1f, 0.2f, 0.3f, 0.5f, 0.83f}) {
    const auto run = [&](const Shader& tone_mapper, float mode) {
      auto si = TwInjection<wh2::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
      si.hue_clip = 1.f;
      return RunWarhammer(tone_mapper, *chain.wh2_hdr_to_screen, Wh2ToneMapper(Scene({{1.f, 1.f, 1.f}}, -15.f, 1.f / 3.f, Wh3White(burn)), burn), si);
    };
    const auto sdr = run(*chain.wh2_tone_mapper, 0.f);
    const auto v35 = run(*chain.wh2_tone_mapper, 4.f);
    const auto straight = run(power, 4.f);
    const auto own_curve = run(stock, 4.f);
    float under = 1e9f;
    float shadows = 0.f;
    float bright = 1e9f;
    float whole = 1e9f;
    for (UINT y = 0; y < HEIGHT; ++y) {
      const float nits = Luminance(sdr[y * WIDTH]) * 203.f;
      if (nits < 0.05f) continue;
      if (nits > 36.5f) {
        const float straight_luminance = Luminance(straight[y * WIDTH]);
        const float own_luminance = Luminance(own_curve[y * WIDTH]);
        under = std::min(under, Luminance(v35[y * WIDTH]) / std::max(straight_luminance, own_luminance));
        stock_control = std::min(stock_control, own_luminance / straight_luminance);
        power_control = std::min(power_control, straight_luminance / own_luminance);
      }
      const float ratio = Luminance(v35[y * WIDTH]) / Luminance(sdr[y * WIDTH]);
      if (nits > 36.5f) {
        bright = std::min(bright, ratio);
        whole = std::min(whole, ratio / rolled(nits / 203.f));
        continue;
      }
      shadows = std::max(shadows, std::abs(ratio - 1.f));
      control = std::max(control, std::abs((Luminance(straight[y * WIDTH]) / Luminance(sdr[y * WIDTH])) - 1.f));
    }
    std::printf("3b. WH2 burn %.2f: PsychoV35's grey off SDR's by %.4f to mid grey, x%.4f at least to white; above mid grey x%.5f at least of the "
                "brighter of the two curves' pictures, x%.5f of SDR's under PsychoV35's own roll-off\n", burn, shadows, bright, under, whole);
    CHECK(shadows <= 0.01f);
    CHECK(under >= 0.999f && under < 1e8f);
    CHECK(whole >= 0.999f && whole < 1e8f);
  }
  std::printf("3b. CONTROLS: the straight power alone off by %.3f; above mid grey the game's curve alone x%.3f of it, it x%.3f of that\n", control,
              stock_control, power_control);
  CHECK(control > 0.1f);
  CHECK(stock_control < 0.99f && power_control < 0.99f);
}

// 4. Hue against the game's SDR ////////////////////////////////////////////////////////////////////////////////////

static float HueDegrees(const Float3& lab) { return std::atan2(lab[2], lab[1]) * 180.f / std::numbers::pi_v<float>; }

// 64 columns: fire 0-7, sky blue 8-15 (b >= g >= r), 24 hues x 2 saturations 16-63.
static std::vector<Float3> HueReportColumns() {
  std::vector<Float3> columns;
  for (const float g : {0.2f, 0.3f, 0.4f, 0.5f}) {
    for (const float b : {0.03f, 0.1f}) columns.push_back({1.f, g, b});
  }
  columns.insert(columns.end(), tw_test::SKY_COLOURS.begin(), tw_test::SKY_COLOURS.end());
  for (int h = 0; h < 24; ++h) {
    for (const float s : {0.8f, 0.95f}) columns.push_back(Hue(h * 15.f, s));
  }
  return columns;
}

// hue_curves.hlsl's curve `curve` (its `white`) on `scene`: the game's SDR picture (mode 0) or PsychoV35 behind Hue Clip.
static std::vector<Float3> RunHueCurve(const Shader& curves, const std::vector<Float4>& scene, int curve, float white, float mode, float hue_clip) {
  Bindings bindings;
  bindings.views["scene"] = Texture2D(WIDTH, HEIGHT, scene);
  bindings.words["curve"] = F({static_cast<float>(curve)});
  bindings.words["strength"] = F({hue_clip});
  bindings.words["sdr"] = F({mode == 0.f ? 1.f : 0.f});
  bindings.words["white"] = F({white});
  // Curve 7: `white` is the whiteout's end (0: none, its start and end far above white).
  bindings.words["whiteout_start"] = F({(curve == 7 && white == 0.f) ? 1e6f : 0.f});
  bindings.words["whiteout_end"] = F({(curve == 7 && white == 0.f) ? 2e6f : white});
  bindings.injection = Bytes(AttilaInjection(3.f, 0.f));
  std::vector<Float3> linear;
  for (const auto& o : Draw(curves, bindings)) linear.push_back({o[0], o[1], o[2]});
  return linear;
}

// 4b (the header): each game's shaders and the same with the sky moved twice.
static void TestSkyHue(const Chain& chain, const Shader& curves_sky_twice, const Shader& ruse_post_sky_twice) {
  const auto scene = Scene(HueReportColumns(), -2.f, 0.2f, 1.f);
  const auto check = [](const char* name, const std::vector<Float3>& sdr, const std::vector<Float3>& once, const std::vector<Float3>& twice) {
    const float error = tw_test::SkyHueError(sdr, once, WIDTH, 8, OkLab);
    const float control = tw_test::SkyHueError(sdr, twice, WIDTH, 8, OkLab);
    std::printf("4b. %s: the sky's hue %.2f degrees off the game's SDR picture; CONTROL, moved twice: %.2f\n", name, error, control);
    CHECK(error <= 5.f);
    CHECK(control > 5.f);
  };
  check("R.U.S.E.", RunRuse(*chain.ruse_post, scene, RUSE_MEDIAN_GRADE, 1.f, RuseInjection(0.f)),
        RunRuse(*chain.ruse_post, scene, RUSE_MEDIAN_GRADE, 1.f, RuseInjection(3.f)),
        RunRuse(ruse_post_sky_twice, scene, RUSE_MEDIAN_GRADE, 1.f, RuseInjection(3.f)));
  for (const auto& [name, curve, white, hue_clip] :
       {std::tuple{"Ryse", 3, 0.f, 0.8f}, std::tuple{"Pharaoh", 8, 0.2f, 0.8f}, std::tuple{"Troy", 9, 0.2f, 0.7f}}) {
    check(name, RunHueCurve(*chain.curves, scene, curve, white, 0.f, 0.f), RunHueCurve(*chain.curves, scene, curve, white, 3.f, hue_clip),
          RunHueCurve(curves_sky_twice, scene, curve, white, 3.f, hue_clip));
  }
}

static void ReportHue(const Chain& chain) {
  // Rows 2^-2 .. 2^7.4 of white.
  const auto columns = HueReportColumns();
  const float first_stop = -2.f;
  const float stops_per_row = 0.2f;
  const std::vector<float> strengths = {0.f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.f, 1.25f, 1.5f, 2.f};
  struct Game {
    const char* name;
    std::function<std::vector<Float3>(float mode, float hue_clip)> run;
    float v35_mode = 3.f;  // PsychoV35's Rendering Mode
  };
  std::vector<Game> games = {
      {"Attila", [&](float mode, float hue_clip) {
         auto si = AttilaInjection(mode, 1.f);
         si.hue_clip = hue_clip;
         return RunAttila(chain, Scene(columns, first_stop, stops_per_row, 1.f), si);
       }},
      {"Rome II", [&](float mode, float hue_clip) { return RunRome2(chain, Scene(columns, first_stop, stops_per_row, 1.f), Rome2Injection(mode, hue_clip)); }},
      {"Thrones of Britannia", [&](float mode, float hue_clip) {
         auto si = ThronesInjection(mode, 1.f);
         si.hue_clip = hue_clip;
         return RunThrones(chain, Scene(columns, first_stop, stops_per_row, 1.f), si);
       }},
  };
  for (const RuseGrade& grade : {RUSE_MENU_GRADE, RUSE_MEDIAN_GRADE}) {
    games.push_back({grade.name, [&, grade](float mode, float hue_clip) {
                       auto si = RuseInjection(mode);
                       si.hue_clip = hue_clip;
                       return RunRuse(*chain.ruse_post, Scene(columns, first_stop, stops_per_row, 1.f), grade, 1.f, si);
                     }});
  }
  for (const float burn : {0.1f, 0.5f}) {
    games.push_back({burn == 0.1f ? "WH3 burn 0.1" : "WH3 burn 0.5", [&, burn](float mode, float hue_clip) {
                       auto si = Wh3Injection(mode, 1.f);
                       si.hue_clip = hue_clip;
                       return RunWh3(chain, Scene(columns, first_stop, stops_per_row, Wh3White(burn)), si, burn);
                     },
                     4.f});
  }
  // Warhammer's and Warhammer II's real t00 -> t01 (part 5 has their curves' stand-ins): WH1 at the battle traces'
  // whiteout, the identity S-curve; WH2 at two of its maps' burns.
  games.push_back({"WH1 (D275C403 -> 10759AE3), whiteout 0 to 10", [&](float mode, float hue_clip) {
                     auto si = TwInjection<wh1::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
                     si.hue_clip = hue_clip;
                     return RunWarhammer(*chain.wh1_tone_mapper, *chain.wh1_hdr_to_screen,
                                         Wh1ToneMapper(Scene(columns, first_stop, stops_per_row, 1.f), true), si);
                   }});
  for (const float burn : {0.1f, 0.5f}) {
    games.push_back({burn == 0.1f ? "WH2 (2333E142 -> 187C9C6D), burn 0.1" : "WH2 (2333E142 -> 187C9C6D), burn 0.5",
                     [&, burn](float mode, float hue_clip) {
                       auto si = TwInjection<wh2::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
                       si.hue_clip = hue_clip;
                       return RunWarhammer(*chain.wh2_tone_mapper, *chain.wh2_hdr_to_screen,
                                           Wh2ToneMapper(Scene(columns, first_stop, stops_per_row, Wh3White(burn)), burn), si);
                     },
                     4.f});
  }
  // 5. The other games: their kind of stock curve (hue_curves.hlsl), PsychoV35 at its defaults, white at 1.
  const char* const curve_names[] = {"5. Luminance Reinhard + clip (WH2)", "5. Luminance Hable + clip (Rome Remastered)",
                                     "5. Clip alone (RUSE)", "5. Hable per channel (Ryse)",
                                     "5. UE film per AP1 channel (Tales, Expeditions, Shogun 2)", "5. ACES fit per channel (Troy, Pharaoh)"};
  // Then Warhammer II's own t00 (curve 6) at three of its maps' burns, white where its stock curve reaches 1.
  std::vector<std::tuple<std::string, int, float>> curves;
  for (int curve = 0; curve < 6; ++curve) curves.emplace_back(curve_names[curve], curve, 0.f);
  for (const float burn : {0.1f, 0.3f, 0.5f}) {
    char name[64];
    std::snprintf(name, sizeof(name), "5. WH2's t00 (2333E142), burn %.1f", burn);
    curves.emplace_back(name, 6, 1.f / burn - 0.999f);
  }
  // Then Warhammer's tone mappers (curve 7), white 1: without the stock whiteout, and with whiteout_start 0 / end 10 (t00
  // D275C403's bloom_buffer in ATN's 2026-11-14 battle traces; his campaign's 0.144 / 10).
  curves.emplace_back("5. WH1's tone mappers (D275C403), no whiteout", 7, 0.f);
  curves.emplace_back("5. WH1's tone mappers (D275C403), whiteout 0 to 10", 7, 10.f);
  // Then Pharaoh's t00 (curve 8) at its traced burn 0.2 (battle and siege, tools/tw/pharaoh/phase2.md) and without one;
  // Troy's t00 0C12E608 is the same form (its lift, black and handoff; no post_processing_strength), its burn 0.2 in all
  // 26 traces that draw it (tools/tw/troy/runs, ps b1 c0.y; brightness 1 or 2.2): one row for both.
  curves.emplace_back("5. Pharaoh's and Troy's t00 (976C1C74, 0C12E608), burn 0.2", 8, 0.2f);
  curves.emplace_back("5. Pharaoh's and Troy's t00 (976C1C74, 0C12E608), burn 0", 8, 0.f);
  for (const auto& [curve_name, curve, white] : curves) {
    games.push_back({curve_name.c_str(), [&, curve, white](float mode, float hue_clip) {
                       return RunHueCurve(*chain.curves, Scene(columns, first_stop, stops_per_row, (curve == 6) ? std::sqrt(white) : 1.f), curve, white,
                                          mode, hue_clip);
                     }});
  }
  for (const auto& game : games) {
    const auto sdr = game.run(0.f, 0.f);
    std::printf("4. %s: |hue difference| (OkLab degrees) of PsychoV35 against the game's SDR where SDR reaches its clip (the\n"
                "   brightest channel at 0.95 or more, both chroma 0.04 or more); signed mean in brackets (+ = toward yellow\n"
                "   for fire, toward cyan for sky); last column: below the clip (SDR's brightest channel under 0.8)\n",
                game.name);
    std::printf("   hue clip   fire               sky blue           all hues           below the clip\n");
    for (const float strength : strengths) {
      const auto hdr = game.run(game.v35_mode, strength);
      double sums[3] = {}, signed_sums[3] = {}, counts[3] = {}, below_sum = 0, below_count = 0;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const Float3& v = sdr[y * WIDTH + x];
          const Float3& h = hdr[y * WIDTH + x];
          const Float3 lab_v = OkLab(v);
          const Float3 lab_h = OkLab(h);
          const float chroma_v = std::hypot(lab_v[1], lab_v[2]);
          const float chroma_h = std::hypot(lab_h[1], lab_h[2]);
          if (chroma_v < 0.04f || chroma_h < 0.04f) continue;
          float difference = HueDegrees(lab_h) - HueDegrees(lab_v);
          difference = std::remainder(difference, 360.f);
          const float sdr_high = std::max({v[0], v[1], v[2]});
          if (sdr_high < 0.8f) {
            below_sum += std::abs(difference);
            ++below_count;
            continue;
          }
          if (sdr_high < 0.95f) continue;
          const int family = (x < 8 ? 0 : (x < 16 ? 1 : 2));
          // Fire's hue rises toward yellow, sky's falls toward cyan (OkLab hue of sky blue ~ 250, cyan ~ 195).
          const float toward = (family == 1 ? -difference : difference);
          sums[family] += std::abs(difference);
          signed_sums[family] += toward;
          ++counts[family];
          sums[2] += (family == 2 ? 0.f : std::abs(difference));
          counts[2] += (family == 2 ? 0 : 1);
        }
      }
      std::printf("   %8.2f", strength);
      for (int f = 0; f < 3; ++f) {
        std::printf("   %6.2f (%+6.2f) n%-4.0f", counts[f] ? sums[f] / counts[f] : 0.0, counts[f] ? signed_sums[f] / counts[f] : 0.0, counts[f]);
      }
      std::printf("   %6.2f\n", below_count ? below_sum / below_count : 0.0);
    }
  }
}

// 8. PsychoV35's toe against Vanilla below white ///////////////////////////////////////////////////////////////////

struct Range {
  float low = 1e9f, high = 0.f;
};

// PsychoV35's picture over the game's SDR one (Rendering Mode SDR), linear, the UI's white 1 = 203 nits; column 0 grey, the others colours.
struct Toe {
  std::array<Range, 3> grey;  // where SDR is 0.05 - 1, 1 - 15, 15 - 100 nits
  Range shadows;              // 0.05 nits to mid grey (36.5)
  Range bright;               // mid grey to white (203, a rounding over it too)
  std::array<Range, 2> per_colour;  // chroma, SDR 1 - 30 and 30 - 150 nits
  std::array<double, 2> colour;     // their mean
};

static Toe MeasureToe(const std::vector<Float3>& sdr, const std::vector<Float3>& v35, size_t column_count) {
  constexpr float NITS = 203.f;
  Toe toe;
  const auto widen = [](Range* range, float ratio) {
    range->low = std::min(range->low, ratio);
    range->high = std::max(range->high, ratio);
  };
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float sdr_nits = Luminance(sdr[y * WIDTH]) * NITS;
    const float ratio = Luminance(v35[y * WIDTH]) / std::max(Luminance(sdr[y * WIDTH]), 1e-9f);
    if (sdr_nits >= 0.05f && sdr_nits <= 100.f) {
      widen(&toe.grey[(sdr_nits <= 1.f) ? 0 : ((sdr_nits <= 15.f) ? 1 : 2)], ratio);
    }
    if (sdr_nits >= 0.05f && sdr_nits <= 203.5f) {
      widen((sdr_nits <= 36.5f) ? &toe.shadows : &toe.bright, ratio);
    }
  }
  // Chroma at equal lightness: PsychoV35's lightness rises with the rows as SDR's does; its chroma interpolated where its
  // lightness is SDR's.
  std::array<double, 2> log_sums = {};
  std::array<int, 2> counts = {};
  for (UINT column = 1; column < column_count; ++column) {
    std::array<double, 2> column_sums = {};
    std::array<int, 2> column_counts = {};
    for (UINT y = 0; y < HEIGHT; ++y) {
      const Float3& game_colour = sdr[y * WIDTH + column];
      const float sdr_nits = Luminance(game_colour) * NITS;
      const int band = (sdr_nits >= 1.f && sdr_nits <= 30.f) ? 0 : ((sdr_nits > 30.f && sdr_nits <= 150.f) ? 1 : -1);
      if (band < 0) continue;
      const Float3 game_lab = OkLab(game_colour);
      const float game_chroma = std::hypot(game_lab[1], game_lab[2]);
      if (game_chroma < 0.01f) continue;
      for (UINT j = 0; j + 1 < HEIGHT; ++j) {
        const Float3 below = OkLab(v35[j * WIDTH + column]);
        const Float3 above = OkLab(v35[(j + 1) * WIDTH + column]);
        if (game_lab[0] < below[0] || game_lab[0] > above[0]) continue;
        const float t = (above[0] > below[0]) ? (game_lab[0] - below[0]) / (above[0] - below[0]) : 0.f;
        const float chroma = std::lerp(std::hypot(below[1], below[2]), std::hypot(above[1], above[2]), t);
        column_sums[band] += std::log(chroma / game_chroma);
        ++column_counts[band];
        break;
      }
    }
    for (int band = 0; band < 2; ++band) {
      if (column_counts[band] == 0) continue;
      const float column_ratio = static_cast<float>(std::exp(column_sums[band] / column_counts[band]));
      widen(&toe.per_colour[band], column_ratio);
      log_sums[band] += column_sums[band];
      counts[band] += column_counts[band];
    }
  }
  for (int band = 0; band < 2; ++band) toe.colour[band] = std::exp(log_sums[band] / std::max(counts[band], 1));
  return toe;
}

// Grey, then 21 hues x 3 saturations.
static std::vector<Float3> ToeColumns() {
  std::vector<Float3> columns = {{1.f, 1.f, 1.f}};
  for (int h = 0; h < 21; ++h) {
    for (const float s : {0.4f, 0.8f, 0.95f}) columns.push_back(Hue(h * 360.f / 21.f, s));
  }
  return columns;
}

// Attila's and Thrones' Recommended (PsychoV35 at its defaults, Hue Clip 40; Warhammer III's: Hue Clip 100, its t00 at
// burn 0.3, the scene's white at its SDR white) against Rendering Mode SDR through the
// same chain, both as a display shows them (Gamma Correction on: decoded at 2.2), at 1000 / 203 nits, below the game's
// white: grey where SDR is 0.05 - 1 nits (shadows), 1 - 15 (mid tones), 15 - 100 (upper mid tones); colour (OkLab chroma
// at equal lightness, as part 6 of Divinity 2's) where SDR is 1 - 30 and 30 - 150 nits. The identity S-curve, and
// AttilaSCurve's S for Attila (the game's own S-curve texture is data no dump holds). Numbers for ATN; Warhammer III's bars:
// TestWh3Toe.
static void ReportToe(const Chain& chain) {
  const auto columns = ToeColumns();
  // 2^-10 .. 2^1.75 of the game's white, a quarter stop a row.
  const auto scene = Scene(columns, -10.f, 0.25f, 1.f);
  struct Game {
    const char* name;
    std::function<std::vector<Float3>(float mode)> run;
    float v35_mode = 3.f;  // PsychoV35's Rendering Mode
    float burn = 0.f;      // printed with the name; 0: named already
  };
  std::vector<Game> games = {
      {"Attila, identity S-curve", [&](float mode) {
         auto si = AttilaInjection(mode, 1.f);
         si.hue_clip = 0.4f;
         return RunAttila(chain, scene, si);
       }},
      {"Attila, S-shaped S-curve", [&](float mode) {
         auto si = AttilaInjection(mode, 1.f);
         si.hue_clip = 0.4f;
         return RunAttila(chain, scene, si, false);
       }},
      {"Thrones of Britannia, identity S-curve", [&](float mode) { return RunThrones(chain, scene, ThronesInjection(mode, 1.f)); }},
      // Rome II's Recommended: Hue Clip 0.8 (its HUE_CLIP_DEFAULT 80), the identity curve (RunRome2).
      {"Rome II, identity curve", [&](float mode) { return RunRome2(chain, scene, Rome2Injection(mode, (mode == 0.f) ? 0.f : 0.8f)); }},
      // Warhammer's Recommended: Hue Clip 0.4 (HUE_CLIP_DEFAULT 40); the battle traces' whiteout (0 to 10) and the
      // campaign's (0.144 to 10).
      {"Warhammer, identity S-curve, battle whiteout", [&](float mode) {
         auto si = TwInjection<wh1::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
         si.hue_clip = 0.4f;
         return RunWarhammer(*chain.wh1_tone_mapper, *chain.wh1_hdr_to_screen, Wh1ToneMapper(scene, true), si);
       }},
      {"Warhammer, identity S-curve, campaign whiteout", [&](float mode) {
         auto si = TwInjection<wh1::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
         si.hue_clip = 0.4f;
         return RunWarhammer(*chain.wh1_tone_mapper, *chain.wh1_hdr_to_screen, Wh1ToneMapper(scene, true, 0.144f), si);
       }},
      {"Warhammer, S-shaped S-curve, battle whiteout", [&](float mode) {
         auto si = TwInjection<wh1::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
         si.hue_clip = 0.4f;
         return RunWarhammer(*chain.wh1_tone_mapper, *chain.wh1_hdr_to_screen, Wh1ToneMapper(scene, false), si);
       }},
      // Warhammer II's Recommended: Hue Clip 1 (HUE_CLIP_DEFAULT 100), Rendering Mode 4.
      {"Warhammer II, burn 0.3", [&](float mode) {
         auto si = TwInjection<wh2::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
         si.hue_clip = 1.f;
         return RunWarhammer(*chain.wh2_tone_mapper, *chain.wh2_hdr_to_screen,
                             Wh2ToneMapper(Scene(columns, -10.f, 0.25f, Wh3White(0.3f)), 0.3f), si);
       },
       4.f},
  };
  // Warhammer III's t00 at the burns its maps can have (Warhammer II's files: 0 - 0.83, most at 0.05 and 0.1).
  for (const float burn : {0.02f, 0.05f, 0.1f, 0.2f, 0.3f, 0.5f, 0.83f}) {
    games.push_back({.name = "Warhammer III",
                     .run = [&, burn](float mode) {
                       auto si = Wh3Injection(mode, 1.f);
                       si.hue_clip = 1.f;
                       return RunWh3(chain, Scene(columns, -15.f, 1.f / 3.f, Wh3White(burn)), si, burn);
                     },
                     .v35_mode = 4.f,
                     .burn = burn});
  }
  for (const auto& game : games) {
    const Toe toe = MeasureToe(game.run(0.f), game.run(game.v35_mode), columns.size());
    if (game.burn > 0.f) {
      std::printf("8. burn %.2f:\n", game.burn);
    }
    std::printf("8. %s: PsychoV35 (Recommended) over Rendering Mode SDR below white, 1000 / 203 nits\n"
                "   grey where SDR is 0.05 - 1 nits x%.3f..x%.3f, 1 - 15 nits x%.3f..x%.3f, 15 - 100 nits x%.3f..x%.3f\n"
                "   colour at equal lightness, SDR 1 - 30 nits x%.3f (per colour x%.2f..x%.2f), 30 - 150 nits x%.3f (x%.2f..x%.2f)\n",
                game.name, toe.grey[0].low, toe.grey[0].high, toe.grey[1].low, toe.grey[1].high, toe.grey[2].low, toe.grey[2].high,
                toe.colour[0], toe.per_colour[0].low, toe.per_colour[0].high, toe.colour[1], toe.per_colour[1].low, toe.per_colour[1].high);
  }
}

// Part 8's bars, Warhammer III's t00 (its Recommended: PsychoV35 at its defaults, Hue Clip 100) at every burn from 0 to 1 (its
// maps': 0 - 0.83), on HDR10, scRGB and SDR output. Below mid grey (36.5 nits of 203) the game's own curve, above it never darker:
// a. grey where SDR shows 0.05 - 36.5 nits: within 1 % of SDR's, every output.
// b. grey where SDR shows 36.5 - 203 nits: not under 0.99 x SDR's (V35's own roll-off leaves 0.992 at white). HDR outputs.
// c. colour where SDR shows 1 - 30 nits: each colour's OkLab chroma at equal lightness within 3 % of SDR's. HDR outputs.
// d. above mid grey, up to 2^8.75 of the game's white, against 242d6101's (the straight power alone, `pair`.before): grey not
//    under 0.999 x, any colour's luminance not under 0.99 x; every output, Gamma Correction off (it had none).
// e. a colour with Y <= 0 gives a black input's values (as 1b, in V35).
// CONTROLS: 242d6101's own shader misses a; `dimmed` (t00 without the larger of the two: the game's curve alone) misses d.
static void TestWh3Toe(const Pair& pair, const Shader& dimmed) {
  const auto columns = ToeColumns();
  const auto run = [](const Shader& shader, const std::vector<Float4>& scene, float burn, float mode, float encoding, float correction, float gamma) {
    auto si = Wh3Injection(mode, encoding);
    si.hue_clip = 1.f;
    si.gamma_correction = correction;
    Bindings bindings = Wh3ToneMapper(scene, true, 1.f, burn);
    bindings.injection = Bytes(si);
    std::vector<Float3> linear;
    for (const auto& o : Draw(shader, bindings)) linear.push_back(Decode(o, gamma));
    return linear;
  };
  // The lowest luminance over 242d6101's above mid grey: {grey, colours}.
  const auto lowest_highlight = [&](const Shader& shader, const std::vector<Float4>& scene, float burn, float encoding) {
    const auto now = run(shader, scene, burn, 4.f, encoding, 0.f, 2.f);
    const auto old = run(pair.before, scene, burn, 4.f, encoding, 0.f, 2.2f);
    std::array<float, 2> lowest = {1e9f, 1e9f};
    for (UINT i = 0; i < WIDTH * HEIGHT; ++i) {
      const float old_luminance = Luminance(old[i]);
      if (old_luminance < 0.18f) continue;
      float& low = lowest[(i % WIDTH) % columns.size() == 0 ? 0 : 1];
      low = std::min(low, Luminance(now[i]) / old_luminance);
    }
    return lowest;
  };
  const auto miss = [](const Range& range) { return std::max(std::abs(range.low - 1.f), std::abs(range.high - 1.f)); };
  float control_shadows = 0.f;
  float control_highlights = 1e9f;
  for (const float burn : {0.f, 0.02f, 0.05f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.5f, 0.6f, 0.7f, 0.83f, 1.f}) {
    // Burn 0 has no white (x / (1 + x)): burn 0.02's scene.
    const float white = Wh3White(std::max(burn, 0.02f));
    const auto shadows = Scene(columns, -15.f, 1.f / 3.f, white);
    const auto highlights = Scene(columns, -3.f, 0.25f, white);
    for (const float encoding : {0.f, 1.f, 2.f}) {
      const auto sdr = run(pair.after, shadows, burn, 0.f, encoding, 1.f, 2.2f);
      const Toe toe = MeasureToe(sdr, run(pair.after, shadows, burn, 4.f, encoding, 1.f, 2.2f), columns.size());
      const auto [grey_low, colour_low] = lowest_highlight(pair.after, highlights, burn, encoding);
      std::printf("8b. burn %.2f output %.0f: grey to mid grey x%.4f..x%.4f, to white x%.4f..x%.4f; colour x%.3f..x%.3f; highlights over 242d6101's: grey x%.4f, colours x%.4f\n",
                  burn, encoding, toe.shadows.low, toe.shadows.high, toe.bright.low, toe.bright.high, toe.per_colour[0].low,
                  toe.per_colour[0].high, grey_low, colour_low);
      CHECK(miss(toe.shadows) <= 0.01f);
      if (encoding != 2.f) {
        CHECK(toe.bright.low >= 0.99f);
        CHECK(miss(toe.per_colour[0]) <= 0.03f);
      }
      CHECK(grey_low >= 0.999f && grey_low < 1e8f);
      CHECK(colour_low >= 0.99f);
    }
    control_shadows = std::max(control_shadows, miss(MeasureToe(run(pair.after, shadows, burn, 0.f, 1.f, 0.f, 2.f),
                                                                run(pair.before, shadows, burn, 4.f, 1.f, 0.f, 2.2f), columns.size()).shadows));
    control_highlights = std::min(control_highlights, lowest_highlight(dimmed, highlights, burn, 1.f)[0]);
  }
  const auto below = run(pair.after, std::vector<Float4>(WIDTH * HEIGHT, Float4{-0.3f, 0.f, 0.6f, 1.f}), 0.3f, 4.f, 1.f, 1.f, 2.2f);
  const auto black = run(pair.after, std::vector<Float4>(WIDTH * HEIGHT, Float4{0.f, 0.f, 0.f, 1.f}), 0.3f, 4.f, 1.f, 1.f, 2.2f);
  int lit = 0;
  for (size_t i = 0; i < below.size(); ++i) {
    lit += (below[i][0] != black[i][0] || below[i][1] != black[i][1] || below[i][2] != black[i][2]) ? 1 : 0;
  }
  std::printf("8b. CONTROLS: 242d6101's grey to mid grey misses SDR's by %.3f; without the larger of the two highlights x%.3f; Y <= 0: %d pixels not a black input's (%.3g)\n",
              control_shadows, control_highlights, lit, black[0][1]);
  CHECK(control_shadows > 0.1f);
  CHECK(control_highlights < 0.9f);
  CHECK(lit == 0);
}

// 1c. Warhammer III's V31 Gamut Compression at 0.5: half the fit (it switched the whole fit on before). `without_fit`: t00 without
// V31's last fit. The picture is the mean of that one's and 242d6101's (the whole fit at any value over 0), within 1e-4 of each
// pixel's brightest channel. CONTROL: 242d6101's own is far from it.
static void TestWh3GamutBlend(const Pair& pair, const Shader& without_fit) {
  const auto scene = Scene(PatternColumns(), -8.f, 20.f / 47.f, Wh3White(0.3f));
  double worst = 0.0;
  double control = 0.0;
  for (const float gamut : {0.f, 1.f}) {
    auto si = Wh3Injection(3.f, 1.f);
    si.gamma_correction = 0.f;
    si.v31_gamut_compression = 0.5f;
    si.v31_gamut_compression_mode = gamut;
    const auto run = [&](const Shader& shader, float gamma) {
      Bindings bindings = Wh3ToneMapper(scene, true, 1.f, 0.3f);
      bindings.injection = Bytes(si);
      std::vector<Float3> linear;
      for (const auto& o : Draw(shader, bindings)) linear.push_back(Decode(o, gamma));
      return linear;
    };
    const auto half = run(pair.after, 2.f);
    const auto none = run(without_fit, 2.f);
    const auto whole = run(pair.before, 2.2f);
    for (size_t i = 0; i < half.size(); ++i) {
      const double brightest = std::max({1e-6f, std::abs(none[i][0]), std::abs(none[i][1]), std::abs(none[i][2])});
      for (int c = 0; c < 3; ++c) {
        const double expected = 0.5 * (static_cast<double>(none[i][c]) + whole[i][c]);
        worst = std::max(worst, std::abs(half[i][c] - expected) / brightest);
        control = std::max(control, std::abs(whole[i][c] - expected) / brightest);
      }
    }
  }
  std::printf("1c. WH3 PsychoV31, Gamut Compression 0.5 against half the fit: worst %.3g; CONTROL 242d6101's: %.3g\n", worst, control);
  CHECK(worst <= 1e-4);
  CHECK(control > 1e-2);
}

// 6. R.U.S.E.'s grey, slope and markers ///////////////////////////////////////////////////////////////////////////

struct RuseMode {
  const char* name;
  float hdr;
};
const std::vector<RuseMode> RUSE_MODES = {
    {"SDR", 0.f}, {"V31 Native Tone", 1.f}, {"V31 Full Replacement", 2.f}, {"V35", 3.f}, {"Extended", 4.f}};

static void TestRuse(const Shader& post) {
  // Every column grey; row 24 the decoded scene X where the game's SDR light Brightness^2.2 X^Gamma is 0.18, the rows
  // 1/12 stop apart (+-2 stops).
  constexpr UINT GREY_ROW = 24;
  constexpr float STOPS_PER_ROW = 1.f / 12.f;
  for (const RuseGrade& grade : {RUSE_MENU_GRADE, RUSE_MEDIAN_GRADE, RUSE_STEEPEST_GRADE}) {
    const float grey_input = std::pow(0.18f / std::pow(grade.brightness, 2.2f), 1.f / grade.gamma);
    std::vector<Float4> scene(WIDTH * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      const float x = grey_input * std::exp2(STOPS_PER_ROW * (static_cast<float>(y) - GREY_ROW));
      for (UINT column = 0; column < WIDTH; ++column) scene[y * WIDTH + column] = {x, x, x, 1.f};
    }
    for (const float hdr_param : {1.f, 2.f, 4.f}) {
      std::printf("6. %s, HDRParam %.0f: grey (x Paper White) and slope at grey (stops out per stop in)\n", grade.name, hdr_param);
      for (const RuseMode& mode : RUSE_MODES) {
        const auto out = RunRuse(post, scene, grade, hdr_param, RuseInjection(mode.hdr));
        const float grey = Luminance(out[GREY_ROW * WIDTH]);
        const float slope = std::log2(Luminance(out[(GREY_ROW + 1) * WIDTH]) / Luminance(out[(GREY_ROW - 1) * WIDTH])) / (2.f * STOPS_PER_ROW);
        std::printf("   %-22s grey %.4f slope %.3f (the game's %.3f)\n", mode.name, grey, slope, grade.gamma);
        CHECK(std::abs(grey - 0.18f) <= 0.18f * 0.02f);
        // Every mode but Full Replacement keeps the map's contrast (V31 / V35 near grey: within 2%).
        if (mode.hdr == 0.f || mode.hdr == 4.f) CHECK(std::abs(slope - grade.gamma) <= 0.01f);
        if (mode.hdr == 1.f || mode.hdr == 3.f) CHECK(std::abs(slope - grade.gamma) <= 0.02f * grade.gamma);
      }
    }
  }

  // PsychoV35 under the anchor and its colour against SDR (hdr-review-rules: its toe darkens shadows under mid grey,
  // measured below white before the defaults stay). Rows from 8 stops under the grade's grey to 1 over it (SDR's grey
  // 0.18 x 2^-8 .. 2^1); the pattern's 48 hue columns and its white. Grey V35 over SDR at -8 .. -2 stops and -2 .. +1;
  // OkLab chroma at equal lightness over SDR's where SDR is unclipped (channels under 0.95). Within 5 %: the defaults fit.
  constexpr UINT WHITE_COLUMN = 48;  // PatternColumns: 12 hues x 4 saturations, then white
  constexpr float FIRST_STOP = -8.f;
  constexpr float RAMP_STOPS_PER_ROW = 9.f / (HEIGHT - 1);
  for (const RuseGrade& grade : {RUSE_MENU_GRADE, RUSE_MEDIAN_GRADE, RUSE_STEEPEST_GRADE}) {
    const float grey_input = std::pow(0.18f / std::pow(grade.brightness, 2.2f), 1.f / grade.gamma);
    const auto scene = Scene(PatternColumns(), FIRST_STOP / grade.gamma, RAMP_STOPS_PER_ROW / grade.gamma, grey_input);
    const auto sdr = RunRuse(post, scene, grade, 1.f, RuseInjection(0.f));
    // Whether `si`'s V35 fits SDR here: {grey, chroma}, its numbers printed.
    const auto fits = [&](const char* label, const ruse::ShaderInjectData& si) {
      const auto v35 = RunRuse(post, scene, grade, 1.f, si);
      std::array<float, 2> grey_low = {1e9f, 1e9f};
      std::array<float, 2> grey_high = {0.f, 0.f};
      for (UINT y = 0; y < HEIGHT; ++y) {
        const float ratio = Luminance(v35[y * WIDTH + WHITE_COLUMN]) / Luminance(sdr[y * WIDTH + WHITE_COLUMN]);
        const int band = (FIRST_STOP + RAMP_STOPS_PER_ROW * static_cast<float>(y) <= -2.f) ? 0 : 1;
        grey_low[band] = std::min(grey_low[band], ratio);
        grey_high[band] = std::max(grey_high[band], ratio);
      }
      double log_sum = 0.;
      int count = 0;
      float chroma_low = 1e9f;
      float chroma_high = 0.f;
      for (UINT column = 0; column < WHITE_COLUMN; ++column) {
        double column_sum = 0.;
        int column_count = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          const Float3& reference = sdr[y * WIDTH + column];
          if (std::max({reference[0], reference[1], reference[2]}) >= 0.95f) continue;
          const Float3 sdr_lab = OkLab(reference);
          // V35's chroma where its lightness is SDR's (both rise down the rows).
          for (UINT j = 0; j + 1 < HEIGHT; ++j) {
            const Float3 below = OkLab(v35[j * WIDTH + column]);
            const Float3 above = OkLab(v35[(j + 1) * WIDTH + column]);
            if (sdr_lab[0] < below[0] || sdr_lab[0] > above[0]) continue;
            const float t = (above[0] > below[0]) ? (sdr_lab[0] - below[0]) / (above[0] - below[0]) : 0.f;
            column_sum += std::log(std::lerp(std::hypot(below[1], below[2]), std::hypot(above[1], above[2]), t)
                                   / std::hypot(sdr_lab[1], sdr_lab[2]));
            ++column_count;
            break;
          }
        }
        if (column_count == 0) continue;
        const float column_ratio = static_cast<float>(std::exp(column_sum / column_count));
        chroma_low = std::min(chroma_low, column_ratio);
        chroma_high = std::max(chroma_high, column_ratio);
        log_sum += column_sum;
        count += column_count;
      }
      const float chroma = static_cast<float>(std::exp(log_sum / std::max(count, 1)));
      std::printf("6. %s, PsychoV35 (%s) against SDR: grey at -8 .. -2 stops x%.3f..x%.3f, -2 .. +1 x%.3f..x%.3f;\n"
                  "   chroma at equal lightness where SDR is unclipped x%.3f (per colour x%.2f..x%.2f, %d points)\n",
                  grade.name, label, grey_low[0], grey_high[0], grey_low[1], grey_high[1], chroma, chroma_low, chroma_high, count);
      return std::pair{grey_low[0] >= 0.95f && grey_high[0] <= 1.05f && grey_low[1] >= 0.95f && grey_high[1] <= 1.05f,
                       std::abs(chroma - 1.f) <= 0.05f};
    };
    CHECK(fits("its defaults", RuseInjection(3.f)) == std::pair(true, true));
    // Control that must fail both: Contrast and Saturation 1.2.
    auto control = RuseInjection(3.f);
    control.v35_contrast = control.v35_saturation = 1.2f;
    CHECK(fits("control: Contrast and Saturation 1.2", control) == std::pair(false, false));
  }

  // Extended's highlights: the 64 colours 2^-8 to 2^12 of white; each channel within Peak, grey never darker.
  int failures_in_ramp = 0;
  for (const float peak : {1000.f, 400.f}) {
    for (const RuseGrade& grade : {RUSE_MEDIAN_GRADE, RUSE_STEEPEST_GRADE}) {
      auto si = RuseInjection(4.f);
      si.peak_white_nits = peak;
      CheckRamp((std::string("RUSE Extended, ") + grade.name + ", " + std::to_string(static_cast<int>(peak)) + " nits").c_str(),
                RunRuse(post, Scene(PatternColumns(), -8.f, 20.f / 47.f, 1.f), grade, 1.f, si), peak, 203.f, false, true, true,
                &failures_in_ramp);
    }
  }
  CHECK(failures_in_ramp == 0);

  // Markers: authored (display-encoded) colours the 15 pre-inverted draws (0829620B ...) write as
  // x = (c / Brightness) * luma(c / Brightness)^(1 / Gamma - 1), which the post's response returns to c.
  const std::vector<std::pair<const char*, Float3>> markers = {
      {"red team", {0.75f, 0.12f, 0.1f}}, {"blue team", {0.12f, 0.3f, 0.85f}}, {"selection yellow", {1.f, 0.85f, 0.2f}},
      {"green", {0.25f, 0.75f, 0.2f}},    {"white", {1.f, 1.f, 1.f}},          {"light grey", {0.8f, 0.8f, 0.8f}},
      {"grey", {0.5f, 0.5f, 0.5f}},       {"dark blue", {0.05f, 0.1f, 0.3f}}};
  for (const RuseGrade& grade : {RUSE_MENU_GRADE, RUSE_MEDIAN_GRADE, RUSE_STEEPEST_GRADE}) {
    std::vector<Float4> scene(WIDTH * HEIGHT, Float4{0.f, 0.f, 0.f, 1.f});
    for (UINT i = 0; i < WIDTH * HEIGHT; ++i) {
      const Float3& c = markers[(i % WIDTH) % markers.size()].second;
      const float luma = (0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]) / grade.brightness;
      const float scale = std::pow(luma, 1.f / grade.gamma - 1.f) / grade.brightness;
      for (int channel = 0; channel < 3; ++channel) scene[i][channel] = std::pow(c[channel] * scale, 2.2f);
    }
    std::printf("6. Markers, %s: the HDR modes against the authored colour (SDR's): Y ratio, OkLab distance x 100\n", grade.name);
    const auto sdr = RunRuse(post, scene, grade, 1.f, RuseInjection(0.f));
    const auto extended = RunRuse(post, scene, grade, 1.f, RuseInjection(4.f));
    for (size_t m = 0; m < markers.size(); ++m) {
      const Float3& c = markers[m].second;
      for (int channel = 0; channel < 3; ++channel) {
        CHECK(std::abs(sdr[m][channel] - std::pow(c[channel], 2.2f)) <= 2e-3f);
        CHECK(std::abs(extended[m][channel] - sdr[m][channel]) <= 1e-5f);  // Extended is SDR up to Paper White
      }
    }
    for (size_t mode = 1; mode < RUSE_MODES.size(); ++mode) {
      const auto hdr = RunRuse(post, scene, grade, 1.f, RuseInjection(RUSE_MODES[mode].hdr));
      std::printf("   %-22s", RUSE_MODES[mode].name);
      for (size_t m = 0; m < markers.size(); ++m) {
        const Float3 a = OkLab(sdr[m]);
        const Float3 b = OkLab(hdr[m]);
        std::printf(" %s %.2f %.1f%s", markers[m].first, Luminance(hdr[m]) / Luminance(sdr[m]),
                    100.f * std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])),
                    m + 1 < markers.size() ? "," : "\n");
      }
    }
    // HDR audit R4: V31 on SDR output targets BT.709 (that chain's gamut): every channel inside 0..1, and the BT.2020
    // target (HDR output at the same Peak) gives other colours, or the switch did nothing.
    for (const float mode : {1.f, 2.f}) {
      auto sdr_output = RuseInjection(mode);
      sdr_output.swap_chain_encoding = 2.f;
      sdr_output.peak_white_nits = sdr_output.diffuse_white_nits = sdr_output.graphics_white_nits = 203.f;
      auto hdr_output = sdr_output;
      hdr_output.swap_chain_encoding = 1.f;
      const auto bt709 = RunRuse(post, scene, grade, 1.f, sdr_output);
      const auto bt2020 = RunRuse(post, scene, grade, 1.f, hdr_output);
      float lowest = 1.f;
      float highest = 0.f;
      float moved = 0.f;
      for (size_t m = 0; m < markers.size(); ++m) {
        for (int channel = 0; channel < 3; ++channel) {
          lowest = std::min(lowest, bt709[m][channel]);
          highest = std::max(highest, bt709[m][channel]);
          moved = std::max(moved, std::abs(bt709[m][channel] - bt2020[m][channel]));
        }
      }
      std::printf("   V31 mode %.0f, SDR output: channels %.4f .. %.4f, largest change against the BT.2020 target %.4f\n", mode, lowest,
                  highest, moved);
      CHECK(lowest >= -1e-4f && highest <= 1.f + 1e-3f);
      CHECK(moved > 1e-4f);
    }
  }
}

// 7. Gamma Correction in every mode ////////////////////////////////////////////////////////////////////////////////

// The hdr_to_screen t01 of a game whose frame is in its gamma (twattila/frame_gamma.hlsli), 242d6101's (before Gamma
// Correction acted in its HDR modes) and this tree's.
struct GammaGame {
  const char* name;
  const Pair* shader;
  std::vector<float> modes;  // its Rendering Modes, PsychoV35 last
  std::vector<uint8_t> (*injection)(float mode, float encoding, float correction, float peak);
  Bindings bindings;
  const Shader* table_before = nullptr;  // 7a's HDR modes: the shader reading its colour table as 242d6101's (7c judges how it reads it now)
  const Shader* v35_after = nullptr;  // 7a's PsychoV35 instead of `shader`'s (Warhammer III's, below)
};

template <typename T>
static std::vector<uint8_t> GammaInjection(float mode, float encoding, float correction, float peak) {
  return Bytes(TwInjection<T>(mode, encoding, correction, peak));
}

// WH3's t00 (its tone mapper and hdr_to_screen in one), burn 0.3, at the game's gamma 2.0 as the others (its g_gamma_output
// has never been logged in a game run; at 2.2 its Gamma Correction changes nothing, part 1).
static Bindings Wh3GammaBindings(const std::vector<Float4>& scene) {
  Bindings b = Wh3ToneMapper(scene, true, 1.f, 0.3f);
  b.words["g_gamma_output"] = F({2.f});
  b.words["g_inv_gamma_output"] = F({0.5f});
  return b;
}

// 7c. Warhammer's colour table (a strong one: the square) is read in HDR where Rendering Mode SDR reads it: grey of 0.05 - 0.7 of white,
// PsychoV35 within 1 % of SDR (its own response there is 1: part 8). CONTROL: read as before (`table_before`) it misses by over 10 %.
static void TestWh1ColourTable(const Shader& shader, const Shader& table_before) {
  Bindings bindings = GammaBindings(Scene({{1.f, 1.f, 1.f}}, -4.3f, 0.08f, 1.f));
  const auto lut = IdentityLut3D(32, 2.f);
  for (const char* name : {"lut_texture_1", "lut_texture_2", "lut_texture_3"}) bindings.views[name] = lut;
  const auto run = [&](const Shader& drawn, float mode) {
    bindings.injection = GammaInjection<wh1::ShaderInjectData>(mode, 1.f, 1.f, 1000.f);
    std::vector<Float3> linear;
    for (const auto& o : Draw(drawn, bindings)) linear.push_back(Decode(o, 2.2f));
    return linear;
  };
  const auto sdr = run(shader, 0.f);
  const auto now = run(shader, 3.f);
  const auto before = run(table_before, 3.f);
  float worst = 0.f;
  float control = 0.f;
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float input = std::exp2(-4.3f + (0.08f * static_cast<float>(y)));
    if (input > 0.7f) break;
    worst = std::max(worst, std::abs((Luminance(now[y * WIDTH]) / Luminance(sdr[y * WIDTH])) - 1.f));
    control = std::max(control, std::abs((Luminance(before[y * WIDTH]) / Luminance(sdr[y * WIDTH])) - 1.f));
  }
  std::printf("7c. WH1's colour table in HDR against SDR's: off by %.4f; CONTROL read as before: %.3f\n", worst, control);
  CHECK(worst <= 0.01f);
  CHECK(control > 0.1f);
}

// a. Gamma Correction off (every mode) and Rendering Mode SDR: 242d6101's picture, the frame decoded with its gamma
//    (TW_FRAME_GAMMA; 242d6101's frame: 2.2) within 1e-5 of each texel's brightest channel. Rendering Mode SDR swaps on
//    and off on every display (at in-game gamma 2.0; SDR displays too since fa8_ B1 'fix A'): on is now the 2.2
//    display's decode, off the game's gamma 2.0 as linear. CONTROL: the HDR modes with it on against 242d6101's (which ignored it there) must differ. The colour beyond
//    the spectral locus left out: PsychoV35's edge fix changes it on purpose (part 9).
// b. Gamma Correction on in the HDR modes, Peak 1000 and 400 and SDR output, the scene ramp of part 3: BT.2020 and
//    luminance within Peak (SDR output: luminance alone, the BT.709 channels past 1 are the tone mappers' own), grey
//    never darker, and grey = (off at the corrected Peak, Peak^(1 / 1.1))^1.1 of the UI's white, within Peak. CONTROL:
//    grey = off (no 2.2 decode) must miss it.
// Printed: PsychoV35's grey at 1 %, 5 % and 18 % of Paper White (203 nits), off and on.
static void TestGammaCorrection(const std::vector<GammaGame>& games) {
  const auto columns = PatternColumns();
  constexpr UINT GREY = 48;  // PatternColumns' grey
  const auto worst_difference = [&columns](const std::vector<Float3>& a, const std::vector<Float3>& b) {
    double worst = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
      if (BeyondLocus(columns[i % WIDTH])) continue;
      const double brightest = std::max({1e-6f, std::abs(a[i][0]), std::abs(a[i][1]), std::abs(a[i][2])});
      for (int c = 0; c < 3; ++c) worst = std::max(worst, std::abs(static_cast<double>(a[i][c]) - b[i][c]) / brightest);
    }
    return worst;
  };
  for (const auto& game : games) {
    const auto run = [&](const Shader& shader, float mode, float encoding, float correction, float peak, float gamma) {
      Bindings bindings = game.bindings;
      bindings.injection = game.injection(mode, encoding, correction, peak);
      std::vector<Float3> linear;
      for (const auto& o : Draw(shader, bindings)) linear.push_back(Decode(o, gamma));
      return linear;
    };
    double unchanged = 0.0;
    double control = 0.0;
    for (const float mode : game.modes) {
      const Shader& now = ((game.v35_after != nullptr && mode == game.modes.back()) ? *game.v35_after : (game.table_before != nullptr && mode >= 0.5f) ? *game.table_before : game.shader->after);
      for (const float encoding : {0.f, 1.f, 2.f}) {
        for (const float correction : {0.f, 1.f}) {
          const auto after = run(now, mode, encoding, correction, 1000.f, FrameGamma(correction));
          if (mode >= 0.5f && correction != 0.f) {
            control = std::max(control, worst_difference(after, run(game.shader->before, mode, encoding, correction, 1000.f, 2.2f)));
            continue;
          }
          const float before_correction = ((mode < 0.5f) ? 1.f - correction : correction);
          unchanged = std::max(unchanged, worst_difference(after, run(game.shader->before, mode, encoding, before_correction, 1000.f, 2.2f)));
        }
      }
    }
    std::printf("7a. %-8s off (every mode) and Rendering Mode SDR against 242d6101: worst %.3g; CONTROL on in HDR against 242d6101: %.3g\n",
                game.name, unchanged, control);
    CHECK(unchanged <= 1e-5);
    CHECK(control > 1e-2);

    int failures_in_ramp = 0;
    double worst_grey = 0.0;
    char worst_grey_at[96] = "";
    double control_grey = 0.0;
    const auto scene = Scene(columns, -8.f, 20.f / 47.f, 1.f);
    Bindings ramp = game.bindings;
    const auto ramp_texture = Texture2D(WIDTH, HEIGHT, scene);
    for (const char* name : {"frame_sampler", "frame_texture", "g_hdr_rgb_texture"}) {
      if (ramp.views.contains(name)) ramp.views[name] = ramp_texture;
    }
    for (const auto& [peak, encoding] : {std::pair{1000.f, 1.f}, std::pair{400.f, 0.f}, std::pair{1000.f, 2.f}}) {
      // SDR output: Peak, Paper White and UI all the display's white (the games' OutputShaderInjection).
      const float corrected = 203.f * std::pow(std::max(peak / 203.f, 1.f), 2.f / 2.2f);
      for (const float mode : game.modes) {
        if (mode < 0.5f) continue;
        Bindings bindings = ramp;
        bindings.injection = game.injection(mode, encoding, 1.f, peak);
        std::vector<Float3> on;
        for (const auto& o : Draw(game.shader->after, bindings)) on.push_back(Decode(o, 2.2f));
        bindings.injection = game.injection(mode, encoding, 0.f, corrected);
        std::vector<Float3> off;
        for (const auto& o : Draw(game.shader->after, bindings)) off.push_back(Decode(o, 2.f));
        char label[96];
        std::snprintf(label, sizeof(label), "%s mode %.0f, %.0f nits %s", game.name, mode, peak,
                      encoding == 2.f ? "SDR" : (encoding == 0.f ? "HDR10" : "scRGB"));
        // SDR output (Peak 1): the power never lifts a BT.709 channel past 1 (x^1.1 <= x there), so a channel past 1 is
        // the tone mapper's own (PsychoV31's saturated blue, 1.8 % over with it off); luminance alone. The proxy clips it.
        CheckRamp(label, on, peak, 203.f, encoding == 2.f, encoding != 2.f, true, &failures_in_ramp, "7b.");
        // Grey within Peak (Extended lands 1e-4 past it at SDR's white, the power lifts that on).
        const double grey_limit = (encoding == 2.f ? 1.0 : peak / 203.0);
        for (UINT y = 0; y < HEIGHT; ++y) {
          const float off_grey = off[y * WIDTH + GREY][1];
          const float on_grey = on[y * WIDTH + GREY][1];
          const double scale = std::max(1e-6f, on_grey);
          const double error = std::abs(on_grey - std::min(std::pow(off_grey, 1.1), grey_limit)) / scale;
          if (error > worst_grey) {
            worst_grey = error;
            std::snprintf(worst_grey_at, sizeof(worst_grey_at), " (mode %.0f, %s, row %u: off %.7g, on %.7g)", mode,
                          encoding == 2.f ? "SDR" : (encoding == 0.f ? "HDR10" : "scRGB"), y, off_grey, on_grey);
          }
          if (off_grey > 0.05f && off_grey < 0.5f) control_grey = std::max(control_grey, std::abs(on_grey - off_grey) / scale);
        }
        if (mode != game.modes.back() || encoding != 1.f) continue;
        // PsychoV35's grey at 1 %, 5 % and 18 % of Paper White, off's rows bracketing it (log-log between them).
        std::printf("7b. %-8s PsychoV35 grey at Paper White 203:", game.name);
        for (const float target : {0.01f, 0.05f, 0.18f}) {
          for (UINT y = 0; y + 1 < HEIGHT; ++y) {
            const float a = off[y * WIDTH + GREY][1];
            const float b = off[(y + 1) * WIDTH + GREY][1];
            if (!(a <= target && target < b)) continue;
            const float t = std::log(target / a) / std::log(b / a);
            const float shown = std::exp(std::log(on[y * WIDTH + GREY][1]) +
                                         t * std::log(on[(y + 1) * WIDTH + GREY][1] / on[y * WIDTH + GREY][1]));
            std::printf(" %.0f %% %.2f -> %.2f nits;", target * 100.f, target * 203.f, shown * 203.f);
            break;
          }
        }
        std::printf("\n");
      }
    }
    std::printf("7b. %-8s grey = off^1.1: worst %.3g%s; CONTROL grey = off: %.3g\n", game.name, worst_grey, worst_grey_at,
                control_grey);
    CHECK(failures_in_ramp == 0);
    CHECK(worst_grey <= 1e-4);
    CHECK(control_grey > 1e-2);
  }
}

// 9. Edge inputs ///////////////////////////////////////////////////////////////////////////////////////////////////

struct EdgeCase {
  Float4 color_and_peak;
  Float4 output;
};

static float Spread(const Float3& c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); }
static float Largest(const Float3& c) { return std::max({std::abs(c[0]), std::abs(c[1]), std::abs(c[2])}); }

// R-1956: a colour beyond the locus (a cone under 0) never lands under black: with Gamut Compression 1 every channel of
// the fit's target (BT.2020 HDR, BT.709 SDR) at or over 0 to fp32 rounding at an exact face contact; under 1 (part of the
// colour left outside on purpose) its cone mean, V35's own achromatic measure (its residual is centred). And the channel
// that came in the lowest stays the lowest out: the colour is not inverted.
static bool BeyondLocusKept(const Float3& in, const Float3& out, float peak, bool sdr, float gamut_compression) {
  const float floor = -1e-5f * peak;
  const Float3 target = (sdr ? out : Bt709ToBt2020(out));
  const bool above_black = (gamut_compression == 1.f) ? std::min({target[0], target[1], target[2]}) >= floor : ConeMean(out) >= floor;
  const auto lowest = std::min_element(in.begin(), in.end()) - in.begin();
  return above_black && out[lowest] <= std::min({out[0], out[1], out[2]}) + 1e-6f * Largest(out);
}

enum class Edge { GREY, BELOW_BLACK, DARK_COLOUR, BEYOND_LOCUS, NOT_A_NUMBER, INFINITE_INPUT, HUGE_INPUT };

struct EdgeInput {
  Edge kind;
  Float3 color;
};

// Greys of either sign; colours below black (cone mean under 0: a grade's offset under 0, signed anti-aliasing) and dark
// colours above it (1e-6 to 1e-2 of Paper White, some with a channel under 0); bright colours far beyond the spectral
// locus (cone mean over 0, but blue so far under 0 that V35's response mean is under 0: its negative cone stays linear
// while the others saturate); NaN, infinities and huge values per channel and mixed.
static std::vector<EdgeInput> EdgeInputs() {
  std::vector<EdgeInput> inputs;
  for (const float grey : {0.f, -0.f, 1e-7f, -1e-7f, 1e-6f, -1e-6f, 1e-5f, -1e-5f, 1e-4f, -1e-4f, 1e-3f, -1e-3f, 1e-2f, -1e-2f, -0.1f, -1.f,
                           0.5f, 1.f}) {
    inputs.push_back({Edge::GREY, {grey, grey, grey}});
  }
  for (const float k : {1e-6f, 1e-5f, 1e-4f, 1e-3f, 1e-2f}) {
    for (int h = 0; h < 12; ++h) {
      const Float3 tint = Hue(h * 30.f, 1.f);
      // All channels under 0, the tint's own the least: a dark tinted pixel moved under black.
      inputs.push_back({Edge::BELOW_BLACK, {-k * (1.f - 0.6f * tint[0]), -k * (1.f - 0.6f * tint[1]), -k * (1.f - 0.6f * tint[2])}});
      // The tint's channel above 0, the others under it.
      const Float3 mixed = {k * (1.3f * tint[0] - 1.f), k * (1.3f * tint[1] - 1.f), k * (1.3f * tint[2] - 1.f)};
      if (ConeMean(mixed) < -0.01 * k) inputs.push_back({Edge::BELOW_BLACK, mixed});
      for (const float saturation : {0.3f, 0.7f, 1.f}) {
        const Float3 colour = Hue(h * 30.f, saturation);
        inputs.push_back({Edge::DARK_COLOUR, {k * colour[0], k * colour[1], k * colour[2]}});
      }
      const Float3 signed_colour = {k * (tint[0] - 0.1f), k * (tint[1] - 0.1f), k * (tint[2] - 0.1f)};
      if (ConeMean(signed_colour) > 0.01 * k) inputs.push_back({Edge::DARK_COLOUR, signed_colour});
    }
    // A bluish night grade's crushed black, -(offset^2) per channel (its offsets in its gamma 2.0).
    inputs.push_back({Edge::BELOW_BLACK, {-1.6e-3f * k / 1e-3f, -9e-4f * k / 1e-3f, -1e-4f * k / 1e-3f}});
  }
  for (const Float3& c : {Float3{10.f, 10.f, -12.f}, Float3{20.f, 20.f, -15.f}, Float3{50.f, 50.f, -40.f}, Float3{300.f, 300.f, -300.f},
                          Float3{1000.f, 1000.f, -500.f}}) {
    inputs.push_back({Edge::BEYOND_LOCUS, c});
  }
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  for (const Float3& c : {Float3{nan, 0.f, 0.f}, Float3{0.f, nan, 0.f}, Float3{0.f, 0.f, nan}, Float3{nan, nan, nan}, Float3{nan, 0.5f, 0.5f},
                          Float3{1e-4f, nan, 1e-4f}, Float3{-1e-4f, -1e-4f, nan}}) {
    inputs.push_back({Edge::NOT_A_NUMBER, c});
  }
  for (const Float3& c : {Float3{inf, 0.f, 0.f}, Float3{0.f, inf, 0.f}, Float3{0.f, 0.f, inf}, Float3{inf, inf, inf}, Float3{-inf, 0.f, 0.f},
                          Float3{-inf, -inf, -inf}, Float3{inf, -inf, 0.f}, Float3{inf, 1e-4f, 1e-4f}}) {
    inputs.push_back({Edge::INFINITE_INPUT, c});
  }
  for (const Float3& c : {Float3{1e30f, 1e30f, 1e30f}, Float3{1e30f, 0.f, 0.f}, Float3{3e38f, 3e38f, 3e38f}, Float3{-1e30f, -1e30f, -1e30f},
                          Float3{1e30f, -1e30f, 1e30f}}) {
    inputs.push_back({Edge::HUGE_INPUT, c});
  }
  return inputs;
}

// A night grade for t01's colour matrix (made up: no trace holds Attila's night one; the shader's dot with _m00_m10_m20_m30
// takes the first four words as red's weights for r, g, b and its offset): bluish, offsets under 0, so the darkest pixels
// land below black (stock SDR clips them: saturate after the matrix).
static Words NightGradeMatrix() { return F({0.9f, 0.f, 0.f, -0.04f, 0.f, 0.95f, 0.f, -0.03f, 0.03f, 0.05f, 1.05f, -0.01f, 0, 0, 0, 1}); }

// a. PsychoV35 alone (v35_edges.hlsl: ApplyPsychoV35, every game's) on EdgeInputs(), HDR (Peak 1000 / 203, BT.2020 fit)
//    and SDR output, Recommended's sliders (Musa's defaults), Gamut Compression 0.5 and 0, and each of its own sliders
//    moved: finite everywhere; a grey of either sign stays grey; below black one grey at or under 0, no larger than it
//    came in (black: the stock picture clips it); beyond the locus within Peak, never under black and not inverted
//    (BeyondLocusKept, R-1956; it was "grey at Recommended's shape", the grey under black itself); NaN black; infinities
//    and huge values within Peak (grey ones grey); at Recommended's sliders a
//    dark colour's channels kept (within 1e-3 of the largest, positive ones; the others no more spread than they came in).
//    CONTROL: -Before's (V35 before the fix) must fail these (a grey under 0 turned into a colour, a bluish pixel below
//    black turned red, below black mid grey under Contrast or Flare, NaN Peak-bright, beyond the locus inverted). Part 3's
//    ramp (64 colours x 48 steps) at every slider set: every pixel whose cones are all over 0 the same bits as -Before's;
//    the colour beyond the locus there ((1.2, 0.9, -0.2), S cone under 0) counted apart, never under black and not
//    inverted (BeyondLocusKept), -Before's must fail that (it was "its blue never higher than -Before's", R-1956). Dark
//    colours stay dark at every slider set (no channel past 4x the input's largest).
// b. Attila's t01 (Rendering Mode 3) on a bluish night frame (blue the largest channel, then green, 2^-16 to 2^-2 of
//    white) under NightGradeMatrix(): no pixel redder than blue (ours, V31 and SDR; -Before's V35 must show them), at
//    HDR10, scRGB and SDR output.
// c. The input side: Attila's t00 on a scene of negative, NaN, infinite and tiny pixels (the game's own S-curve path):
//    its output never under 0 (the S-curve texture floors it); NaN / infinities counted; V35 after it finite.
static void TestEdges(const std::filesystem::path& before, const std::filesystem::path& after, const Chain* chain) {
  const auto inputs = EdgeInputs();
  struct Sliders {
    const char* name;
    std::function<void(attila::ShaderInjectData*)> move;
    bool recommended_shape;  // Recommended's response (only Gamut Compression differs)
  };
  const std::vector<Sliders> slider_sets = {
      {"Recommended", [](attila::ShaderInjectData*) {}, true},
      {"Gamut Compression 0.5", [](attila::ShaderInjectData* si) { si->v35_gamut_compression = 0.5f; }, true},
      {"Gamut Compression 0", [](attila::ShaderInjectData* si) { si->v35_gamut_compression = 0.f; }, true},
      {"Exposure 2", [](attila::ShaderInjectData* si) { si->v35_exposure = 2.f; }, false},
      {"Highlights 2", [](attila::ShaderInjectData* si) { si->v35_highlights = 2.f; }, false},
      {"Shadows 0.5", [](attila::ShaderInjectData* si) { si->v35_shadows = 0.5f; }, false},
      {"Contrast 1.5", [](attila::ShaderInjectData* si) { si->v35_contrast = 1.5f; }, false},
      {"Highlight Contrast 2", [](attila::ShaderInjectData* si) { si->v35_highlight_contrast = 2.f; }, false},
      {"Shadow Contrast 0", [](attila::ShaderInjectData* si) { si->v35_shadow_contrast = 0.f; }, false},
      {"Flare 0.1", [](attila::ShaderInjectData* si) { si->v35_flare = 0.1f; }, false},
      {"Saturation 2", [](attila::ShaderInjectData* si) { si->v35_saturation = 2.f; }, false},
      {"Saturation 0", [](attila::ShaderInjectData* si) { si->v35_saturation = 0.f; }, false},
      {"Dechroma 1", [](attila::ShaderInjectData* si) { si->v35_dechroma = 1.f; }, false},
      {"Highlight Saturation 2", [](attila::ShaderInjectData* si) { si->v35_highlight_saturation = 2.f; }, false},
      {"Roll-off 2", [](attila::ShaderInjectData* si) { si->v35_roll_off = 2.f; }, false},
  };
  constexpr float HDR10_PEAK = 1000.f / 203.f;
  const auto ramp = Scene(PatternColumns(), -8.f, 20.f / 47.f, 1.f);
  int ours_failures = 0;
  int control_failures = 0;
  int ramp_differences = 0;
  int ramp_beyond = 0;
  int ramp_beyond_failures[2] = {};
  for (const auto& sliders : slider_sets) {
    auto si = AttilaInjection(3.f, 1.f);
    sliders.move(&si);
    const auto injection = Bytes(si);
    const float gamut_compression = si.v35_gamut_compression;
    for (const bool sdr : {false, true}) {
      const float peak = (sdr ? 1.f : HDR10_PEAK);
      std::vector<EdgeCase> cases;
      for (const auto& input : inputs) cases.push_back({{input.color[0], input.color[1], input.color[2], peak}, {sdr ? 1.f : 0.f, 0, 0, 0}});
      constexpr int KINDS = 7;
      int failed[2][KINDS] = {};
      std::string first[2][KINDS];
      for (int side = 0; side < 2; ++side) {
        const auto results = RunCompute((side == 0 ? after : before) / "v35_edges.cso", cases, injection);
        for (size_t i = 0; i < inputs.size(); ++i) {
          const Float3& in = inputs[i].color;
          const Float3 out = {results[i][0], results[i][1], results[i][2]};
          const bool finite = std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
          const float spread = Spread(out);
          const bool grey_out = spread <= 1e-6f * Largest(out);
          const Float3 target = (sdr ? out : Bt709ToBt2020(out));
          const bool within_peak = std::max({target[0], target[1], target[2]}) <= peak * 1.002f + 1e-3f;
          bool ok = finite;
          switch (inputs[i].kind) {
            case Edge::GREY:
              ok = ok && spread <= 1e-5f * Largest(out);
              break;
            case Edge::BELOW_BLACK:
              ok = ok && grey_out && std::max({out[0], out[1], out[2]}) <= 0.f && Largest(out) <= Largest(in);
              break;
            case Edge::BEYOND_LOCUS:
              // Gamut Compression under 1 leaves part of the colour outside the target (0: the display clips it).
              ok = ok && BeyondLocusKept(in, out, peak, sdr, gamut_compression);
              if (gamut_compression == 1.f) ok = ok && within_peak;
              break;
            case Edge::DARK_COLOUR:
              // Dark stays dark at every slider (Exposure 2, Saturation 2 and Shadow Contrast 0 at most double it); a
              // cone under 0 once became the anchor under Contrast / Flare.
              ok = ok && Largest(out) <= 4.f * Largest(in);
              if (sliders.recommended_shape) {
                ok = ok && spread <= 1.001f * Spread(in) + 1e-6f * Largest(in);
                if (!sdr && std::min({in[0], in[1], in[2]}) >= 0.f) {
                  for (int c = 0; c < 3; ++c) ok = ok && std::abs(out[c] - in[c]) <= 1e-3f * Largest(in);
                }
              }
              break;
            case Edge::NOT_A_NUMBER:
              ok = ok && out[0] == 0.f && out[1] == 0.f && out[2] == 0.f;
              break;
            case Edge::INFINITE_INPUT:
            case Edge::HUGE_INPUT:
              ok = ok && within_peak;
              if (in[0] == in[1] && in[1] == in[2]) ok = ok && grey_out;
              break;
          }
          if (!ok) {
            const int kind = static_cast<int>(inputs[i].kind);
            if (failed[side][kind] == 0) {
              char line[200];
              std::snprintf(line, sizeof(line), "(%.3g %.3g %.3g) -> (%.4g %.4g %.4g)", in[0], in[1], in[2], out[0], out[1], out[2]);
              first[side][kind] = line;
            }
            ++failed[side][kind];
          }
        }
      }
      // Part 3's ramp: the same bits as -Before's where every cone is over 0; the colour beyond the locus (its S cone under
      // 0: (1.2, 0.9, -0.2)) counted apart with its largest change.
      std::vector<EdgeCase> ramp_cases;
      for (const auto& texel : ramp) ramp_cases.push_back({{texel[0], texel[1], texel[2], peak}, {sdr ? 1.f : 0.f, 0, 0, 0}});
      const auto ramp_after = RunCompute(after / "v35_edges.cso", ramp_cases, injection);
      const auto ramp_before = RunCompute(before / "v35_edges.cso", ramp_cases, injection);
      int different = 0;
      int beyond = 0;
      // The largest change of each class (0 in range, 1 beyond the locus), relative to the largest channel.
      double worst[2] = {};
      size_t worst_at[2] = {};
      for (size_t i = 0; i < ramp_cases.size(); ++i) {
        const Float3 in = {ramp_cases[i].color_and_peak[0], ramp_cases[i].color_and_peak[1], ramp_cases[i].color_and_peak[2]};
        const Float3 a = {ramp_after[i][0], ramp_after[i][1], ramp_after[i][2]};
        const Float3 b = {ramp_before[i][0], ramp_before[i][1], ramp_before[i][2]};
        const bool beyond_locus = BeyondLocus(in);
        // Beyond the locus never under black, not inverted (R-1956), ours and -Before's (the CONTROL must fail it).
        if (beyond_locus) {
          ramp_beyond_failures[0] += BeyondLocusKept(in, a, peak, sdr, gamut_compression) ? 0 : 1;
          ramp_beyond_failures[1] += BeyondLocusKept(in, b, peak, sdr, gamut_compression) ? 0 : 1;
        }
        if (std::memcmp(&ramp_after[i], &ramp_before[i], 12) == 0) continue;
        ++(beyond_locus ? beyond : different);
        for (int c = 0; c < 3; ++c) {
          const double relative = std::abs(static_cast<double>(a[c]) - b[c]) / std::max({1e-30f, Largest(a), Largest(b)});
          if (relative > worst[beyond_locus]) {
            worst[beyond_locus] = relative;
            worst_at[beyond_locus] = i;
          }
        }
      }
      // Failures by kind, ours / CONTROL, then the first of each kind.
      constexpr const char* KIND_NAMES[KINDS] = {"grey", "below black", "dark colour", "beyond the locus", "NaN", "infinite", "huge"};
      std::printf("9a. %-24s %s: failing (ours / CONTROL)", sliders.name, sdr ? "SDR" : "HDR");
      for (int kind = 0; kind < KINDS; ++kind) std::printf(" %s %d / %d,", KIND_NAMES[kind], failed[0][kind], failed[1][kind]);
      std::printf(" ramp: %d of %zu pixels differ, %d beyond the locus\n", different, ramp_cases.size(), beyond);
      for (int side = 0; side < 2; ++side) {
        for (int kind = 0; kind < KINDS; ++kind) {
          if (failed[side][kind] != 0) std::printf("      %s %s: %s\n", side == 0 ? "ours" : "CONTROL", KIND_NAMES[kind], first[side][kind].c_str());
        }
      }
      // Printed: the colour beyond the locus (column 55) down the ramp, ours against -Before's, HDR.
      if (beyond != 0 && !sdr) {
        std::printf("      ramp beyond the locus, column 55:");
        for (const UINT row : {0u, 12u, 20u, 28u, 36u, 47u}) {
          const size_t i = row * WIDTH + 55;
          std::printf(" (%.3g %.3g %.3g) -> (%.3g %.3g %.3g) was (%.3g %.3g %.3g);", ramp_cases[i].color_and_peak[0],
                      ramp_cases[i].color_and_peak[1], ramp_cases[i].color_and_peak[2], ramp_after[i][0], ramp_after[i][1],
                      ramp_after[i][2], ramp_before[i][0], ramp_before[i][1], ramp_before[i][2]);
        }
        std::printf("\n");
      }
      for (const int beyond_locus : {0, 1}) {
        if ((beyond_locus ? beyond : different) == 0) continue;
        const auto& in = ramp_cases[worst_at[beyond_locus]].color_and_peak;
        const auto& a = ramp_after[worst_at[beyond_locus]];
        const auto& b = ramp_before[worst_at[beyond_locus]];
        std::printf("      ramp %s: largest change %.3g of the largest channel, (%.6g %.6g %.6g): %.6g %.6g %.6g (-Before's "
                    "%.6g %.6g %.6g)\n",
                    beyond_locus ? "beyond the locus" : "in range", worst[beyond_locus], in[0], in[1], in[2], a[0], a[1], a[2], b[0],
                    b[1], b[2]);
      }
      for (int kind = 0; kind < KINDS; ++kind) {
        ours_failures += failed[0][kind];
        control_failures += failed[1][kind];
      }
      ramp_differences += different;
      ramp_beyond += beyond;
    }
  }
  std::printf("9a. Failures in all: ours %d, CONTROL %d (must be over 0); ramp pixels different from -Before's: %d, beyond the locus %d; "
              "ramp beyond the locus under black or inverted: ours %d, CONTROL %d (must be over 0)\n",
              ours_failures, control_failures, ramp_differences, ramp_beyond, ramp_beyond_failures[0], ramp_beyond_failures[1]);
  CHECK(ours_failures == 0);
  CHECK(control_failures > 0);
  CHECK(ramp_differences == 0);
  CHECK(ramp_beyond_failures[0] == 0);
  CHECK(ramp_beyond_failures[1] > 0);
  // --edges (musa_edges.ps1): part 9a alone.
  if (chain == nullptr) return;

  // b. The night frame through Attila's t01.
  std::vector<Float3> palette;
  for (const Float3& c : {Float3{1.f, 1.f, 1.f}, Float3{0.35f, 0.45f, 0.7f}, Float3{0.2f, 0.3f, 0.6f}, Float3{0.5f, 0.55f, 0.65f},
                          Float3{0.1f, 0.15f, 0.4f}, Float3{0.3f, 0.32f, 0.36f}, Float3{0.6f, 0.7f, 1.f}, Float3{0.05f, 0.1f, 0.3f}}) {
    palette.push_back(c);
  }
  const auto night = Scene(palette, -16.f, 14.f / 47.f, 1.f);
  int control_red = 0;
  for (const float encoding : {0.f, 1.f, 2.f}) {
    const auto run = [&](const Shader& shader, float mode) {
      Bindings bindings = AttilaHdrToScreen(night, true);
      bindings.words["colour_matrix"] = NightGradeMatrix();
      bindings.injection = Bytes(AttilaInjection(mode, encoding));
      std::vector<Float3> linear;
      for (const auto& o : Draw(shader, bindings)) linear.push_back(Decode(o, FrameGamma(1.f)));
      return linear;
    };
    const auto count_red = [](const std::vector<Float3>& picture, Float3* reddest) {
      int red = 0;
      float worst = 0.f;
      for (const auto& c : picture) {
        const float excess = c[0] - c[2];
        if (excess > 1e-7f + 1e-4f * Largest(c)) ++red;
        if (excess > worst) {
          worst = excess;
          *reddest = c;
        }
      }
      return red;
    };
    Float3 reddest = {};
    Float3 control_reddest = {};
    Float3 unused = {};
    const int ours = count_red(run(chain->attila_hdr_to_screen->after, 3.f), &reddest);
    const int control = count_red(run(chain->attila_hdr_to_screen->before, 3.f), &control_reddest);
    const int v31 = count_red(run(chain->attila_hdr_to_screen->after, 2.f), &unused);
    const int stock = count_red(run(chain->attila_hdr_to_screen->after, 0.f), &unused);
    std::printf("9b. Attila t01, night grade, %s: pixels redder than blue: V35 %d, V31 %d, SDR %d; CONTROL V35 %d (reddest %.3g %.3g %.3g of "
                "Paper White)\n",
                encoding == 2.f ? "SDR" : (encoding == 0.f ? "HDR10" : "scRGB"), ours, v31, stock, control, control_reddest[0],
                control_reddest[1], control_reddest[2]);
    CHECK(ours == 0);
    control_red += control;
  }
  CHECK(control_red > 0);

  // c. The input side: t00 on a scene of edge pixels (columns), 2^-20 to 2^-4 of white down the rows.
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  const std::vector<Float3> edge_columns = {{-1.f, -1.f, -1.f}, {-1.f, 0.5f, 1.f}, {0.2f, -0.3f, 1.f},  {1.f, 1.f, -0.5f},
                                            {nan, 1.f, 1.f},    {inf, 1.f, 1.f},   {-inf, 0.f, 0.f},   {1.f, 1.f, 1.f},
                                            {0.3f, 0.5f, 1.f},  {0.f, 0.f, 0.f},   {1e-30f, 0.f, 0.f}, {-1e-30f, -1e-30f, -1e-30f}};
  std::vector<Float4> scene(WIDTH * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float brightness = std::exp2(-20.f + 16.f * y / (HEIGHT - 1));
    for (UINT x = 0; x < WIDTH; ++x) {
      const Float3& c = edge_columns[x % edge_columns.size()];
      scene[y * WIDTH + x] = {c[0] * brightness, c[1] * brightness, c[2] * brightness, 1.f};
    }
  }
  auto si = AttilaInjection(3.f, 1.f);
  Bindings first_pass = AttilaToneMapper(scene, false);
  first_pass.injection = Bytes(si);
  const auto handoff = Draw(chain->attila_tone_mapper->after, first_pass);
  int negative = 0;
  int not_finite = 0;
  for (const auto& texel : handoff) {
    for (int c = 0; c < 3; ++c) {
      if (!std::isfinite(texel[c])) {
        ++not_finite;
      } else if (texel[c] < 0.f) {
        ++negative;
      }
    }
  }
  Bindings second_pass = AttilaHdrToScreen(handoff, true);
  second_pass.injection = Bytes(si);
  int output_not_finite = 0;
  for (const auto& o : Draw(chain->attila_hdr_to_screen->after, second_pass)) {
    output_not_finite += (std::isfinite(o[0]) && std::isfinite(o[1]) && std::isfinite(o[2])) ? 0 : 1;
  }
  std::printf("9c. Attila t00 on negative / NaN / infinite / tiny scene pixels: %d values under 0, %d not finite (of %u); V35 after "
              "it: %d pixels not finite\n",
              negative, not_finite, WIDTH * HEIGHT * 3, output_not_finite);
  CHECK(negative == 0);
  CHECK(output_not_finite == 0);
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 3);
  const std::filesystem::path before = argv[1];
  const std::filesystem::path after = argv[2];
  CreateDevice();
  // --edges: part 9a alone on two folders that hold only v35_edges.cso (musa_edges.ps1, R-991).
  if (argc >= 4 && std::string(argv[3]) == "--edges") {
    TestEdges(before, after, nullptr);
    std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
  }
  const char* ruse_vertex_source =
      "struct O { float2 uv0 : TEXCOORD0; float2 uv1 : TEXCOORD1; float2 motion : TEXCOORD2; float4 position : SV_Position; };"
      "O main(uint id : SV_VertexID) { O o; o.uv0 = float2((id << 1) & 2, id & 2); o.uv1 = o.uv0; o.motion = 0;"
      "o.position = float4(o.uv0 * float2(2, -2) + float2(-1, 1), 0, 1); return o; }";
  ComPtr<ID3DBlob> ruse_vertex_code;
  REQUIRE(SUCCEEDED(D3DCompile(ruse_vertex_source, std::strlen(ruse_vertex_source), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0,
                               &ruse_vertex_code, nullptr)));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(ruse_vertex_code->GetBufferPointer(), ruse_vertex_code->GetBufferSize(), nullptr,
                                               &ruse_full_screen)));

  std::map<std::string, Pair> shaders;
  for (const char* name : {"a_t00", "a_t01", "a_t02", "a_t03", "a_t04", "a_t05", "a_t06", "a_t07", "a_t08", "a_t09", "a_t10", "w_t00", "r_t00",
                           "r_t01", "g_rome2", "g_wh1", "g_wh2", "g_troy", "g_pharaoh", "g_wh3", "th_t00", "th_t01"}) {
    shaders[name] = {LoadPixelShader(before / (std::string(name) + ".cso")), LoadPixelShader(after / (std::string(name) + ".cso"))};
  }
  const bool report_only = (argc >= 4 && std::string(argv[3]) == "--report");
  if (!report_only) {
    TestBits(shaders);
    TestNegativeLuminance(shaders);
    TestHueClip(after);
  }
  const Shader curves = LoadPixelShader(after / "hue_curves.cso");
  const Shader ruse_post = LoadPixelShader(after / "ruse_post.cso");
  const Shader wh1_tone_mapper = LoadPixelShader(after / "w1_t00.cso");
  const Shader wh2_tone_mapper = LoadPixelShader(after / "w2_t00.cso");
  const Chain chain = {&shaders["a_t00"], &shaders["a_t01"], &shaders["w_t00"], &curves, &shaders["r_t00"], &shaders["r_t01"], &ruse_post,
                       &shaders["th_t00"], &shaders["th_t01"], &wh1_tone_mapper, &shaders["g_wh1"].after, &wh2_tone_mapper,
                       &shaders["g_wh2"].after};
  if (!report_only) TestPsychoV35(chain);
  if (!report_only) TestWh2Toe(chain, LoadPixelShader(after / "w2_t00_power.cso"), LoadPixelShader(after / "w2_t00_stock.cso"));
  if (!report_only) TestEdges(before, after, &chain);
  TestSkyHue(chain, LoadPixelShader(after / "hue_curves_sky_twice.cso"), LoadPixelShader(after / "ruse_post_sky_twice.cso"));
  ReportHue(chain);
  ReportToe(chain);
  TestWh3Toe(shaders["g_wh3"], LoadPixelShader(after / "w_t00_dimmed.cso"));
  TestWh3GamutBlend(shaders["g_wh3"], LoadPixelShader(after / "w_t00_without_fit.cso"));
  if (!report_only) TestRuse(ruse_post);
  if (!report_only) {
    const Shader wh3_power = LoadPixelShader(after / "w_t00_power.cso");
    const Bindings gamma = GammaBindings(Scene(PatternColumns(), -6.f, 0.4f, 1.f));
    const Shader wh1_table = LoadPixelShader(after / "g_wh1_table.cso");
    TestWh1ColourTable(shaders["g_wh1"].after, wh1_table);
    TestGammaCorrection({
        {"Rome II", &shaders["g_rome2"], {0.f, 1.f, 2.f, 3.f}, GammaInjection<rome2::ShaderInjectData>, gamma},
        {"WH1", &shaders["g_wh1"], {0.f, 1.f, 2.f, 3.f}, GammaInjection<wh1::ShaderInjectData>, gamma, &wh1_table},
        {"WH2", &shaders["g_wh2"], {0.f, 1.f, 2.f, 3.f, 4.f}, GammaInjection<wh2::ShaderInjectData>, gamma},
        {"Troy", &shaders["g_troy"], {0.f, 1.f, 2.f, 3.f, 4.f}, GammaInjection<troy::ShaderInjectData>, gamma},
        {"Pharaoh", &shaders["g_pharaoh"], {0.f, 1.f, 2.f, 3.f, 4.f}, GammaInjection<pharaoh::ShaderInjectData>, gamma},
        {"WH3", &shaders["g_wh3"], {0.f, 1.f, 2.f, 3.f, 4.f}, GammaInjection<wh3::ShaderInjectData>,
         Wh3GammaBindings(Scene(PatternColumns(), -6.f, 0.4f, 1.f)),
         // 7a's PsychoV35: t00 without its one new line, the game's own curve, which 242d6101 has not (part 8b judges that one).
         nullptr, &wh3_power},
    });
  }
  std::printf("row-constant draws (tile control expects none shifted): %d\n", row_constant_draws);
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
