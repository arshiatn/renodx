// The depth of field blurs of Attila / Thrones / WARHAMMER / WARHAMMER II / Troy / Pharaoh (twattila/dof_blur_ps.hlsli, dof_blur_cs.hlsli)
// on the GPU against the game's own bytes.
// tests.exe {<label> <ps_h|ps_v|cs_h|cs_v|coc|coc_ms|coc_sampled> <game .cso> <ours .cso> <mutant .cso>}...: per case, on a 3840 x 2160
// RGBA16F scene of random colours (-0.5 to 3) and circles of confusion (alpha: 0, 1 or random), with a second mip of
// other noise, the game's draw (or dispatch) as the game makes it (camera c27 = size, c28 = texel offset):
// 1. Rendering Mode SDR (the injection all 0): ours = the game's, bit for bit.
//    CONTROL: the mutant (run.ps1: our SDR tap not clipped at 1) differs.
// 2. HDR (the injection all 4): ours keeps a flat (3, 2, 0.5) scene at full CoC (within 1e-3), the game's clips it to
//    (1, 1, 0.5) (within 3e-3: 8-bit taps). CONTROL: on the random scene ours differs from the game's.
// kind "coc": the circle of confusion passes (twattila/dof_coc_ps.hlsli: WARHAMMER II's, Troy's; "coc_ms": Pharaoh's, the MSAA depth at t0 and the
// others one slot up; "coc_sampled": WARHAMMER's, the depth through a point sampler at s0 and the other samplers one up), drawn after the
// upscaler at the display's size, the depth still the render size's in its texture's top-left corner:
// 1. nothing at b12 (100 %): the game's picture, within 1e-5.
// 2. a render share of 0.5 at b12, the depth in the corner (the rest near): the bits of 1. on that depth stretched to the whole texture, but the
//    last row and column (their distortion is filtered over the corner's edge). CONTROL: the mutant (the share left out) differs in over a tenth.
// 3. drawn before the upscaler instead (as Rome II draws its chain): into the corner itself, b12 the draw's share too: the game's picture
//    there, its heat haze (the distortion's z) at half, for half the shift is as wide on the screen; within 1e-5. CONTROL: with only the
//    frame's share at b12, the form that knows one order alone, over a tenth of the corner differs; so does the game's at its whole haze.
// 4. "coc_ms", 100 %, the game's MSAA on: a depth of 4 samples is read, not the plain one: the game's picture, within 1e-5. CONTROL: MSAA off differs.
// 5. where the pass bends the picture (the game's bytes answer to the haze), 100 %: Distortion 0.5 = the game's picture at half the haze,
//    within 1e-5. CONTROL: Distortion 1 differs in over a tenth.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr float SENTINEL = -7.f;

static std::vector<uint8_t> ReadFile(const char* path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static uint16_t ToHalf(float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  const uint32_t sign = (bits >> 16) & 0x8000u;
  const int exponent = static_cast<int>((bits >> 23) & 0xff) - 127 + 15;
  const uint32_t mantissa = bits & 0x7fffffu;
  if (exponent <= 0) return static_cast<uint16_t>(sign);
  if (exponent >= 31) return static_cast<uint16_t>(sign | 0x7c00u);
  return static_cast<uint16_t>(sign | (exponent << 10) | (mantissa >> 13));
}

// The scene and its second mip (other noise: Attila's pixel blurs read the mip of each tap's v): a deterministic noise
// of colours and circles of confusion, or one flat colour.
constexpr UINT MIP0_TEXELS = WIDTH * HEIGHT;
constexpr UINT TEXELS = MIP0_TEXELS + (WIDTH / 2) * (HEIGHT / 2);

static std::vector<uint16_t> Scene(bool flat) {
  std::vector<uint16_t> texels(TEXELS * 4);
  uint32_t state = 0x2545F491u;
  const auto next = [&]() {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 8) / 16777216.f;
  };
  for (UINT i = 0; i < TEXELS; ++i) {
    float rgba[4] = {3.f, 2.f, 0.5f, 1.f};
    if (!flat) {
      for (int c = 0; c < 3; ++c) rgba[c] = next() * 3.5f - 0.5f;
      const float pick = next();
      rgba[3] = (pick < 0.2f) ? 0.f : ((pick < 0.4f) ? 1.f : next());
    }
    for (int c = 0; c < 4; ++c) texels[i * 4 + c] = ToHalf(rgba[c]);
  }
  return texels;
}

static ComPtr<ID3D11Buffer> ConstantBuffer(const std::vector<float>& values) {
  D3D11_BUFFER_DESC desc = {};
  desc.ByteWidth = static_cast<UINT>(values.size() * sizeof(float));
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  D3D11_SUBRESOURCE_DATA data = {values.data()};
  ComPtr<ID3D11Buffer> buffer;
  CHECK(SUCCEEDED(device->CreateBuffer(&desc, &data, &buffer)), "constant buffer");
  return buffer;
}

static ComPtr<ID3D11Texture2D> OutputTexture(UINT bind_flags) {
  D3D11_TEXTURE2D_DESC desc = {};
  desc.Width = WIDTH;
  desc.Height = HEIGHT;
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = bind_flags;
  ComPtr<ID3D11Texture2D> output;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &output)), "output");
  return output;
}

static std::vector<float> ReadPixels(ID3D11Texture2D* output) {
  D3D11_TEXTURE2D_DESC desc = {};
  output->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), output);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  std::vector<float> result(WIDTH * HEIGHT * 4);
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(&result[y * WIDTH * 4], static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch, WIDTH * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  return result;
}

// A full-screen draw of the pixel shader `code`: the RGBA32F result.
static std::vector<float> DrawPixels(const std::vector<uint8_t>& code, ID3D11Buffer* const (&buffers)[14], ID3D11ShaderResourceView* const* inputs, UINT input_count, float viewport_share = 1.f, bool point_first = false) {
  const ComPtr<ID3D11Texture2D> output = OutputTexture(D3D11_BIND_RENDER_TARGET);
  const float clear[4] = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  static ComPtr<ID3D11VertexShader> vertex_shader;
  if (vertex_shader == nullptr) {
    const char* source =
        "float4 main(uint id : SV_VertexID) : SV_Position {"
        "  float2 uv = float2((id << 1) & 2, id & 2);"
        "  return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    CHECK(SUCCEEDED(D3DCompile(source, std::strlen(source), "vs", nullptr, nullptr, "main", "vs_4_0", 0, 0, &blob, &errors)),
          "vertex shader");
    device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vertex_shader);
  }
  ComPtr<ID3D11PixelShader> shader;
  CHECK(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)), "pixel shader");
  ComPtr<ID3D11RenderTargetView> output_view;
  device->CreateRenderTargetView(output.Get(), nullptr, &output_view);
  context->ClearRenderTargetView(output_view.Get(), clear);
  D3D11_SAMPLER_DESC sampler_desc = {};
  sampler_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sampler_desc.AddressU = sampler_desc.AddressV = sampler_desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sampler_desc.MaxLOD = D3D11_FLOAT32_MAX;
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, &sampler);
  ComPtr<ID3D11SamplerState> first_sampler = sampler;
  if (point_first) {
    sampler_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    device->CreateSamplerState(&sampler_desc, first_sampler.ReleaseAndGetAddressOf());
  }
  const D3D11_VIEWPORT viewport = {0.f, 0.f, WIDTH * viewport_share, HEIGHT * viewport_share, 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->IASetInputLayout(nullptr);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, input_count, inputs);
  ID3D11SamplerState* samplers[3] = {first_sampler.Get(), sampler.Get(), sampler.Get()};
  context->PSSetSamplers(0, 3, samplers);
  context->PSSetConstantBuffers(0, 14, buffers);
  context->OMSetRenderTargets(1, output_view.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return ReadPixels(output.Get());
}

// One draw (ps_*) or dispatch (cs_*) of `code` on `scene`, the injection's every float at `injection`; the RGBA32F result.
static std::vector<float> Run(const std::string& kind, const std::vector<uint8_t>& code, const std::vector<uint16_t>& scene,
                              float injection) {
  D3D11_TEXTURE2D_DESC desc = {};
  desc.Width = WIDTH;
  desc.Height = HEIGHT;
  desc.MipLevels = 2;
  desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  const D3D11_SUBRESOURCE_DATA data[2] = {{scene.data(), WIDTH * 8}, {scene.data() + MIP0_TEXELS * 4, WIDTH / 2 * 8}};
  ComPtr<ID3D11Texture2D> input;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, data, &input)), "input");
  ComPtr<ID3D11ShaderResourceView> input_view;
  device->CreateShaderResourceView(input.Get(), nullptr, &input_view);

  std::vector<float> camera(64 * 4, 0.f);
  camera[27 * 4 + 0] = static_cast<float>(WIDTH);
  camera[27 * 4 + 1] = static_cast<float>(HEIGHT);
  camera[27 * 4 + 2] = 1.f / WIDTH;
  camera[27 * 4 + 3] = 1.f / HEIGHT;
  camera[28 * 4 + 0] = 0.f;  // g_vpos_texel_offset (D3D11: pixel centres)
  const ComPtr<ID3D11Buffer> camera_buffer = ConstantBuffer(camera);
  const ComPtr<ID3D11Buffer> injection_buffer = ConstantBuffer(std::vector<float>(1024, injection));
  ID3D11Buffer* buffers[14] = {camera_buffer.Get()};
  buffers[13] = injection_buffer.Get();
  if (kind[0] != 'c') return DrawPixels(code, buffers, input_view.GetAddressOf(), 1);

  const ComPtr<ID3D11Texture2D> output = OutputTexture(D3D11_BIND_UNORDERED_ACCESS);
  const float clear[4] = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  ComPtr<ID3D11ComputeShader> shader;
  CHECK(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)), "compute shader");
  ComPtr<ID3D11UnorderedAccessView> output_view;
  device->CreateUnorderedAccessView(output.Get(), nullptr, &output_view);
  context->ClearUnorderedAccessViewFloat(output_view.Get(), clear);
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, input_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->CSSetConstantBuffers(0, 14, buffers);
  if (kind == "cs_h") {
    context->Dispatch((WIDTH + 127) / 128, HEIGHT / 2, 1);
  } else {
    context->Dispatch(WIDTH / 2, (HEIGHT + 127) / 128, 1);
  }
  ID3D11UnorderedAccessView* no_view = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &no_view, nullptr);
  return ReadPixels(output.Get());
}

struct Difference {
  size_t floats = 0;  // not the same bits
  double max = 0.0;
};

static Difference Compare(const std::vector<float>& a, const std::vector<float>& b) {
  Difference d;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::memcmp(&a[i], &b[i], 4) != 0) {
      ++d.floats;
      d.max = std::max(d.max, std::abs(static_cast<double>(a[i]) - b[i]));
    }
  }
  return d;
}

struct CocDraw {
  float share = 0.f;       // the frame's at b12; 0: nothing bound
  float draw_share = 1.f;  // the draw's at b12
  float viewport_share = 1.f;
  bool own_multisampled = false;  // "coc_ms": the shader has the MSAA depth's slot
  bool multisampled = false;      // the game's MSAA is on
  bool whole_distortion = false;  // the distortion lies in the whole texture, not in the share's corner alone
  bool depth_sampled = false;     // "coc_sampled": the shader samples the depth at s0
  float haze = 1.f;               // x the distortion's z
  float distortion_slider = 1.f;  // SI.uvdistort
};

// One draw of a circle of confusion pass: `depth` (behind the MSAA one's slot), noise, one distortion.
static std::vector<float> RunCoc(const std::vector<uint8_t>& code, const std::vector<float>& depth, const std::vector<uint16_t>& scene, const CocDraw& draw) {
  const float share = draw.share;
  D3D11_TEXTURE2D_DESC desc = {};
  desc.Width = WIDTH;
  desc.Height = HEIGHT;
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11ShaderResourceView> views[3];
  std::vector<float> distortion(MIP0_TEXELS * 4, 0.f);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const bool inside = (share == 0.f || draw.whole_distortion || (x < WIDTH * share && y < HEIGHT * share));
      const float texel[4] = {inside ? 0.7f : 0.f, inside ? 0.4f : 1.f, (inside ? 0.5f : 1.f) * draw.haze, 0.f};
      std::memcpy(&distortion[(static_cast<size_t>(y) * WIDTH + x) * 4], texel, 16);
    }
  }
  const auto view = [&](UINT slot, DXGI_FORMAT format, const void* texels, UINT texel_bytes) {
    desc.Format = format;
    const D3D11_SUBRESOURCE_DATA data = {texels, WIDTH * texel_bytes};
    ComPtr<ID3D11Texture2D> texture;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &views[slot])), "coc input t%u", slot);
  };
  view(0, DXGI_FORMAT_R32_FLOAT, depth.data(), 4);
  view(1, DXGI_FORMAT_R16G16B16A16_FLOAT, scene.data(), 8);
  view(2, DXGI_FORMAT_R32G32B32A32_FLOAT, distortion.data(), 16);
  ComPtr<ID3D11ShaderResourceView> multisampled_view;
  if (draw.own_multisampled) {
    desc.Format = DXGI_FORMAT_R32_FLOAT;
    desc.SampleDesc.Count = 4;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &target))
              && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &multisampled_view)),
          "the MSAA depth");
    const float everywhere[4] = {1.00005f - (5.f / 45.f), 0.f, 0.f, 0.f};
    context->ClearRenderTargetView(target.Get(), everywhere);
  }
  std::vector<float> camera(64 * 4, 0.f);
  const int samples = (draw.multisampled ? 4 : 1);
  std::memcpy(&camera[(36 * 4) + 3], &samples, 4);
  camera[19 * 4 + 3] = -5.f;  // inv_projection: a near plane at 5, no far one
  camera[20 * 4 + 2] = 1.f;
  camera[20 * 4 + 3] = -1.00005f;
  camera[27 * 4 + 0] = static_cast<float>(WIDTH);
  camera[27 * 4 + 1] = static_cast<float>(HEIGHT);
  camera[27 * 4 + 2] = 1.f / WIDTH;
  camera[27 * 4 + 3] = 1.f / HEIGHT;
  constexpr size_t DISTORTION_SETTING = 6;  // SI.uvdistort, in the shared.h of all four games
  std::vector<float> injection(1024, 1.f);
  injection[DISTORTION_SETTING] = draw.distortion_slider;
  const ComPtr<ID3D11Buffer> camera_buffer = ConstantBuffer(camera), coc_buffer = ConstantBuffer({40.f, 12.f, 1.f, 0.f}), share_buffer = ConstantBuffer({draw.draw_share, draw.draw_share, share, share}),
                             injection_buffer = ConstantBuffer(injection);
  ID3D11Buffer* buffers[14] = {camera_buffer.Get(), coc_buffer.Get()};
  if (share != 0.f) {
    buffers[12] = share_buffer.Get();
  }
  buffers[13] = injection_buffer.Get();
  std::vector<ID3D11ShaderResourceView*> inputs = {views[0].Get(), views[1].Get(), views[2].Get()};
  if (draw.own_multisampled) inputs.insert(inputs.begin(), multisampled_view.Get());
  return DrawPixels(code, buffers, inputs.data(), static_cast<UINT>(inputs.size()), draw.viewport_share, draw.depth_sampled);
}

int main(int argc, char** argv) {
  if (argc < 6 || (argc - 1) % 5 != 0) {
    std::printf("usage: tests.exe {<label> <ps_h|ps_v|cs_h|cs_v|coc|coc_ms|coc_sampled> <game .cso> <ours .cso> <mutant .cso>}...\n");
    return 2;
  }
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr,
                               &context))) {
    std::printf("FAIL: no device\n");
    return 1;
  }
  const std::vector<uint16_t> noise = Scene(false);
  const std::vector<uint16_t> flat = Scene(true);
  for (int i = 1; i < argc; i += 5) {
    const char* label = argv[i];
    const std::string kind = argv[i + 1];
    const std::vector<uint8_t> game = ReadFile(argv[i + 2]);
    const std::vector<uint8_t> ours = ReadFile(argv[i + 3]);
    const std::vector<uint8_t> mutant = ReadFile(argv[i + 4]);
    CHECK(!game.empty() && !ours.empty() && !mutant.empty(), "%s: a .cso missing", label);
    if (game.empty() || ours.empty() || mutant.empty()) continue;
    const int before = failures;

    if (kind.starts_with("coc")) {
      const bool own_multisampled = kind == "coc_ms";
      const bool depth_sampled = kind == "coc_sampled";
      // Random depths from 5 m out, blocks of 7 pixels at the render size: in the corner, and stretched as the passes read them.
      constexpr UINT RENDER_WIDTH = WIDTH / 2, RENDER_HEIGHT = HEIGHT / 2;
      const auto depth_at = [](UINT x, UINT y) {
        const float random = static_cast<float>(((x / 7) * 7919u + (y / 7) * 104729u) % 1009u) / 1009.f;
        return 1.00005f - (5.f / (6.f + (120.f * random)));
      };
      std::vector<float> corner(MIP0_TEXELS, 0.1f), stretched(MIP0_TEXELS);
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          if (x < RENDER_WIDTH && y < RENDER_HEIGHT) {
            corner[y * WIDTH + x] = depth_at(x, y);
          }
          stretched[y * WIDTH + x] = depth_at(x / 2, y / 2);
        }
      }
      const std::vector<float> whole = RunCoc(ours, stretched, noise, {.own_multisampled = own_multisampled, .depth_sampled = depth_sampled}),
                               scaled = RunCoc(ours, corner, noise, {.share = 0.5f, .own_multisampled = own_multisampled, .depth_sampled = depth_sampled}),
                               game_whole = RunCoc(game, stretched, noise, {.own_multisampled = own_multisampled, .depth_sampled = depth_sampled});
      const Difference unscaled = Compare(game_whole, whole);
      CHECK(unscaled.max <= 1e-5, "%s 100 %%: %zu floats differ from the game's (max %g)", label, unscaled.floats, unscaled.max);
      const auto pixels_apart = [&](const std::vector<float>& picture) {
        size_t apart = 0;
        for (UINT y = 0; y + 1 < HEIGHT; ++y) {
          for (UINT x = 0; x + 1 < WIDTH; ++x) {
            const size_t at = (static_cast<size_t>(y) * WIDTH + x) * 4;
            apart += (std::memcmp(&picture[at], &whole[at], 16) != 0 ? 1 : 0);
          }
        }
        return apart;
      };
      size_t blurred = 0;
      for (size_t at = 3; at < whole.size(); at += 4) blurred += (whole[at] > 0.05f && whole[at] < 0.95f ? 1 : 0);
      const size_t apart = pixels_apart(scaled), without = pixels_apart(RunCoc(mutant, corner, noise, {.share = 0.5f, .own_multisampled = own_multisampled, .depth_sampled = depth_sampled}));
      CHECK(apart == 0 && blurred > MIP0_TEXELS / 10, "%s 50 %%: %zu pixels apart from the whole depth's, %zu partly blurred", label, apart, blurred);
      CHECK(without > MIP0_TEXELS / 10, "%s CONTROL the share left out: %zu pixels apart", label, without);
      // Before the upscaler: the whole pass in the corner (the distortion filled everywhere, as the game's share-less read needs none).
      const auto game_before = [&](float haze) {
        return RunCoc(game, corner, noise, {.viewport_share = 0.5f, .own_multisampled = own_multisampled, .depth_sampled = depth_sampled, .haze = haze});
      };
      const auto apart_before = [&](float draw_share, const std::vector<float>& game_picture) {
        const std::vector<float> ours_before =
            RunCoc(ours, corner, noise, {.share = 0.5f, .draw_share = draw_share, .viewport_share = 0.5f, .own_multisampled = own_multisampled, .whole_distortion = true, .depth_sampled = depth_sampled});
        size_t pixels = 0;
        for (UINT y = 0; y < RENDER_HEIGHT; ++y) {
          for (UINT x = 0; x < RENDER_WIDTH; ++x) {
            const size_t at = (static_cast<size_t>(y) * WIDTH + x) * 4;
            bool same = true;
            for (size_t c = 0; c < 4; ++c) same = same && std::abs(ours_before[at + c] - game_picture[at + c]) <= 1e-5f;
            pixels += (same ? 0 : 1);
          }
        }
        return pixels;
      };
      const std::vector<float> game_half_before = game_before(0.5f);
      const size_t before_apart = apart_before(0.5f, game_half_before), one_order = apart_before(1.f, game_half_before);
      CHECK(before_apart == 0, "%s before the upscaler: %zu pixels apart from the game's", label, before_apart);
      CHECK(one_order > MIP0_TEXELS / 40, "%s CONTROL the frame's share alone before the upscaler: %zu pixels apart", label, one_order);
      const std::vector<float> game_half = RunCoc(game, stretched, noise, {.own_multisampled = own_multisampled, .depth_sampled = depth_sampled, .haze = 0.5f});
      double slider_error = 0.0;
      size_t slider_off = 0, whole_haze_before = 0;
      const bool bends = Compare(game_whole, game_half).floats > 0;
      if (bends) {
        slider_error = Compare(game_half, RunCoc(ours, stretched, noise, {.own_multisampled = own_multisampled, .depth_sampled = depth_sampled, .distortion_slider = 0.5f})).max;
        slider_off = Compare(game_half, whole).floats;
        whole_haze_before = apart_before(0.5f, game_before(1.f));
        CHECK(slider_error <= 1e-5, "%s Distortion 0.5: off the game's at half its haze by %g", label, slider_error);
        CHECK(slider_off > MIP0_TEXELS / 10, "%s CONTROL Distortion 1: %zu floats differ", label, slider_off);
        CHECK(whole_haze_before > MIP0_TEXELS / 40, "%s CONTROL the whole haze before the upscaler: %zu pixels apart", label, whole_haze_before);
      }
      double multisampled_error = 0.0;
      size_t multisampled_off = 0;
      if (own_multisampled) {
        const std::vector<float> ours_multisampled = RunCoc(ours, stretched, noise, {.own_multisampled = true, .multisampled = true});
        multisampled_error = Compare(RunCoc(game, stretched, noise, {.own_multisampled = true, .multisampled = true}), ours_multisampled).max;
        multisampled_off = Compare(whole, ours_multisampled).floats;
        CHECK(multisampled_error <= 1e-5, "%s MSAA: off the game's by %g", label, multisampled_error);
        CHECK(multisampled_off > MIP0_TEXELS / 10, "%s CONTROL MSAA off: %zu floats differ", label, multisampled_off);
      }
      std::printf("%s %s: 100 %% %zu floats differ from the game's (max %g); 50 %% %zu pixels apart; without the share %zu; before the upscaler %zu, with one order alone %zu; "
                  "MSAA off the game's by %g, without it %zu; %s: Distortion 0.5 off the game's half haze by %g, Distortion 1 %zu; the whole haze before the upscaler %zu\n",
                  failures == before ? "PASS" : "FAIL", label, unscaled.floats, unscaled.max, apart, without, before_apart, one_order, multisampled_error, multisampled_off,
                  bends ? "bends" : "no haze", slider_error, slider_off, whole_haze_before);
      continue;
    }

    const std::vector<float> game_sdr = Run(kind, game, noise, 0.f);
    const Difference sdr = Compare(game_sdr, Run(kind, ours, noise, 0.f));
    CHECK(sdr.floats == 0, "%s SDR: %zu floats differ from the game's (max %g)", label, sdr.floats, sdr.max);
    const Difference control = Compare(game_sdr, Run(kind, mutant, noise, 0.f));
    CHECK(control.floats > 0 && control.max > 1e-3, "%s CONTROL mutant: %zu floats differ (max %g)", label, control.floats,
          control.max);

    const std::vector<float> ours_flat = Run(kind, ours, flat, 4.f);
    const std::vector<float> game_flat = Run(kind, game, flat, 4.f);
    double ours_error = 0.0;
    double game_error = 0.0;
    const float expected_ours[4] = {3.f, 2.f, 0.5f, 1.f};
    const float expected_game[4] = {1.f, 1.f, 0.5f, 1.f};
    for (size_t p = 0; p < ours_flat.size(); ++p) {
      ours_error = std::max(ours_error, std::abs(static_cast<double>(ours_flat[p]) - expected_ours[p % 4]));
      game_error = std::max(game_error, std::abs(static_cast<double>(game_flat[p]) - expected_game[p % 4]));
    }
    CHECK(ours_error < 1e-3, "%s HDR flat: ours off (3, 2, 0.5, 1) by %g", label, ours_error);
    // (The compute blurs' 8-bit taps: 0.5 = 127 / 255.)
    CHECK(game_error < 3e-3, "%s HDR flat: the game's off (1, 1, 0.5, 1) by %g", label, game_error);
    const Difference hdr = Compare(game_sdr, Run(kind, ours, noise, 4.f));
    CHECK(hdr.floats > 0 && hdr.max > 1e-2, "%s CONTROL HDR: %zu floats differ (max %g)", label, hdr.floats, hdr.max);

    std::printf("%s %s: SDR %zu floats differ (max %g); mutant %zu (max %g); HDR flat ours %.2g, game %.2g; HDR noise %zu "
                "(max %.3g) -> %s\n",
                failures == before ? "PASS" : "FAIL", label, sdr.floats, sdr.max, control.floats, control.max, ours_error,
                game_error, hdr.floats, hdr.max, failures == before ? "ok" : "failed");
  }
  std::printf("%s (%d failures)\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
