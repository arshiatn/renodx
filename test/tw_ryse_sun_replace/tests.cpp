// Ryse's Rays Replace Shadow Maps on the GPU, with the add-on's own code (rysesonofrome/contact_shadows.hpp's KeepClouds and
// Apply) and its built csos: into the shadow mask array (RGBA8, two slices, every channel holding the game's values) the game
// draws the clouds' shadow (ps D4E2987B: four vertices, the sun's channel only, here inside a stencil), which KeepClouds
// draws apart before it; then Apply before the lighting. Checked, for the sun in slice 0's G, A, R + B:
// the sun's channels hold the darker of the rays' shadow and the clouds', bit for bit, and nothing of the cascades'; every
// other channel, slice 1 and the sky keep the game's bytes bit for bit; a frame without the clouds' draw after one with it
// holds the rays' alone. The sun in slice 1, or none: nothing changes.
// CONTROLS: the clouds not kept (as before 12-22) loses them; the max pass alone (the row off) keeps the cascades' shadow
// where it is darker (both must differ).
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/rysesonofrome/contact_shadows.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "Ryse sun replace test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

namespace {

int failures = 0;

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
      ++failures;                                              \
    }                                                          \
  } while (false)

// The mask's size (R-631: every test at 4K).
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT TEXELS = WIDTH * HEIGHT;
constexpr UINT SKY_ROWS = HEIGHT / 8;  // depth 1 there (the sky: 0x52C5E003 and rt_sun_keep leave it)
constexpr UINT SUN_TEXELS = (HEIGHT - SKY_ROWS) * WIDTH;

uint32_t seed = 4242;
uint32_t Random() {
  seed = seed * 1664525u + 1013904223u;
  return seed >> 8;
}

// 0x52C5E001's TiledLightShadeInfo: 256 bytes, light_type at 0, shadow_mask_index at 8, shadow_channel at 240.
struct Light {
  uint32_t light_type = 0;
  uint32_t resource_index = 0;
  uint32_t shadow_mask_index = 0;
  uint32_t padding = 0;
  std::array<float, 56> middle = {};
  std::array<float, 4> shadow_channel = {};
};
static_assert(sizeof(Light) == 256);

// The game's draw of the clouds' shadow, in place of ps D4E2987B: a quad of four vertices, a shadow of its own per pixel
// into every channel (the blend state's write mask leaves the sun's).
constexpr const char* CLOUDS = R"(
Texture2D<float> clouds : register(t0);
float4 vertex_main(uint corner : SV_VertexID) : SV_Position {
  return float4((corner & 1) ? 1.f : -1.f, (corner & 2) ? -1.f : 1.f, 0.f, 1.f);
}
float4 pixel_main(float4 position : SV_Position) : SV_Target0 { return clouds.Load(int3(position.xy, 0)); }
)";

ComPtr<ID3DBlob> Compile(const char* entry, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(CLOUDS, std::strlen(CLOUDS), "clouds", nullptr, nullptr, entry, target, 0, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed");
  }
  return code;
}

}  // namespace

int main() {
  namespace contact_shadows = rysesonofrome::contact_shadows;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("no device\n");
    return 2;
  }
  const auto vertex_code = Compile("vertex_main", "vs_5_0");
  const auto pixel_code = Compile("pixel_main", "ps_5_0");
  ComPtr<ID3D11VertexShader> clouds_vertex;
  ComPtr<ID3D11PixelShader> clouds_pixel;
  if (!vertex_code || !pixel_code
      || FAILED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, clouds_vertex.GetAddressOf()))
      || FAILED(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, clouds_pixel.GetAddressOf()))) {
    return 2;
  }
  // The clouds' draw: only where the stencil is 1 (the right half), the darker of the mask's and its own.
  const D3D11_DEPTH_STENCILOP_DESC keep_stencil = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_EQUAL};
  const D3D11_DEPTH_STENCIL_DESC stencil_desc = {
      .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0, .FrontFace = keep_stencil, .BackFace = keep_stencil};
  ComPtr<ID3D11DepthStencilState> stencil_state;
  CHECK(SUCCEEDED(device->CreateDepthStencilState(&stencil_desc, stencil_state.GetAddressOf())));
  std::vector<uint32_t> stencil_texels(static_cast<size_t>(TEXELS));
  for (UINT texel = 0; texel < TEXELS; ++texel) stencil_texels[texel] = (texel % WIDTH >= WIDTH / 2) ? 0x01000000u : 0u;
  const D3D11_TEXTURE2D_DESC stencil_texture_desc = {.Width = WIDTH,
                                                     .Height = HEIGHT,
                                                     .MipLevels = 1,
                                                     .ArraySize = 1,
                                                     .Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                                     .SampleDesc = {.Count = 1},
                                                     .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  const D3D11_SUBRESOURCE_DATA stencil_data = {.pSysMem = stencil_texels.data(), .SysMemPitch = WIDTH * 4};
  ComPtr<ID3D11Texture2D> stencil_texture;
  ComPtr<ID3D11DepthStencilView> stencil;
  CHECK(SUCCEEDED(device->CreateTexture2D(&stencil_texture_desc, &stencil_data, stencil_texture.GetAddressOf())));
  D3D11_DEPTH_STENCIL_VIEW_DESC stencil_view_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY};
  stencil_view_desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = 0, .ArraySize = 1};
  CHECK(SUCCEEDED(device->CreateDepthStencilView(stencil_texture.Get(), &stencil_view_desc, stencil.GetAddressOf())));

  // The scene: depth 0.5 below the sky rows; the rays' visibility random, fully lit on the left quarter.
  std::vector<float> depth(TEXELS);
  std::vector<float> visibility(TEXELS);
  std::vector<float> clouds(TEXELS);  // none in every other block of rows
  for (UINT texel = 0; texel < TEXELS; ++texel) {
    depth[texel] = (texel / WIDTH < SKY_ROWS) ? 1.f : 0.5f;
    visibility[texel] = (texel % WIDTH < WIDTH / 4) ? 1.f : static_cast<float>(Random() % 1001) / 1000.f;
    clouds[texel] = ((texel / WIDTH / 64) % 2 == 0) ? static_cast<float>(Random() % 1001) / 1000.f : 0.f;
  }
  const auto float_texture = [&](const std::vector<float>& texels) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH,
                                       .Height = HEIGHT,
                                       .MipLevels = 1,
                                       .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R32_FLOAT,
                                       .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = WIDTH * 4};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    device->CreateTexture2D(&desc, &data, texture.GetAddressOf());
    device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf());
    return srv;
  };
  const auto depth_srv = float_texture(depth);
  const auto visibility_srv = float_texture(visibility);
  const auto clouds_srv = float_texture(clouds);
  // PER_BATCH: a camera looking down +z (the march is off; only the sky test and the sun's direction are read).
  const std::array<float, 32> batch = {-1.f, 1.f, 100.f, 0.f, -1.f, -1.f, 100.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.1f, 100.f, 0.f, 0.f,
                                       0.3f, 0.8f, 0.2f, 0.f, 1.f, 1.f, 1.f, 0.f, 1.f, 1.f, 100.f, 0.f, WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT};
  const auto constants = [&](const void* values, UINT bytes) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
    return buffer;
  };
  const auto batch_buffer = constants(batch.data(), sizeof(batch));
  // The game's mask: random bytes in both slices (Random() has 24 bits: two of them for all four bytes).
  std::vector<uint32_t> game_mask(static_cast<size_t>(TEXELS) * 2);
  for (auto& texel : game_mask) texel = (Random() << 8) ^ Random();
  // One frame: the light list (a probe, then the sun at `slice` with `channel` weights; `with_sun` false: probes only), the
  // game's draw of the clouds' shadow (`cloudy`; `kept`: KeepClouds before it, as the add-on), then Apply into the mask
  // (`cleared`: a mask of zeros in place of the game's; `applied` false: the game's draws alone). Both slices' texels.
  struct Frame {
    uint32_t slice = 0;
    std::array<float, 4> channel = {0.f, 1.f, 0.f, 0.f};
    bool with_sun = true;
    bool replace = false;
    bool cleared = false;
    bool cloudy = false;
    bool kept = false;
    bool applied = true;
  };
  const auto frame = [&](const Frame& how) {
    const auto& [slice, channel, with_sun, replace, cleared, cloudy, kept, applied] = how;
    std::array<Light, 4> lights = {};
    lights[0].light_type = 1;
    lights[1].light_type = with_sun ? 8u : 1u;
    lights[1].shadow_mask_index = slice;
    lights[1].shadow_channel = channel;
    const D3D11_BUFFER_DESC list_desc = {.ByteWidth = sizeof(lights),
                                         .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                                         .StructureByteStride = sizeof(Light)};
    const D3D11_SUBRESOURCE_DATA list_data = {.pSysMem = lights.data()};
    ComPtr<ID3D11Buffer> list;
    ComPtr<ID3D11ShaderResourceView> list_srv;
    device->CreateBuffer(&list_desc, &list_data, list.GetAddressOf());
    device->CreateShaderResourceView(list.Get(), nullptr, list_srv.GetAddressOf());
    const D3D11_TEXTURE2D_DESC mask_desc = {.Width = WIDTH,
                                            .Height = HEIGHT,
                                            .MipLevels = 1,
                                            .ArraySize = 2,
                                            .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                            .SampleDesc = {.Count = 1},
                                            .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
    const std::vector<uint32_t> zeros(game_mask.size(), 0u);
    const std::array<D3D11_SUBRESOURCE_DATA, 2> mask_data = {{{.pSysMem = (cleared ? zeros : game_mask).data(), .SysMemPitch = WIDTH * 4},
                                                              {.pSysMem = (cleared ? zeros : game_mask).data() + TEXELS, .SysMemPitch = WIDTH * 4}}};
    ComPtr<ID3D11Texture2D> mask;
    device->CreateTexture2D(&mask_desc, mask_data.data(), mask.GetAddressOf());
    // contact_shadows.hpp's target: slice 0 as a one-slice array.
    D3D11_RENDER_TARGET_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY};
    target_desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = 0, .ArraySize = 1};
    ComPtr<ID3D11RenderTargetView> target;
    device->CreateRenderTargetView(mask.Get(), &target_desc, target.GetAddressOf());

    context->ClearState();
    const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    if (cloudy) {
      D3D11_BLEND_DESC blend_desc = {};
      blend_desc.RenderTarget[0] = {
          .BlendEnable = TRUE,
          .SrcBlend = D3D11_BLEND_ONE,
          .DestBlend = D3D11_BLEND_ONE,
          .BlendOp = D3D11_BLEND_OP_MAX,
          .SrcBlendAlpha = D3D11_BLEND_ONE,
          .DestBlendAlpha = D3D11_BLEND_ONE,
          .BlendOpAlpha = D3D11_BLEND_OP_MAX,
      };
      for (UINT index = 0; index < 4; ++index) blend_desc.RenderTarget[0].RenderTargetWriteMask |= static_cast<UINT8>(channel[index] != 0.f ? 1u << index : 0u);
      ComPtr<ID3D11BlendState> blend;
      device->CreateBlendState(&blend_desc, blend.GetAddressOf());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
      context->VSSetShader(clouds_vertex.Get(), nullptr, 0);
      context->PSSetShader(clouds_pixel.Get(), nullptr, 0);
      context->PSSetShaderResources(0, 1, clouds_srv.GetAddressOf());
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFF);
      context->OMSetDepthStencilState(stencil_state.Get(), 1);
      context->OMSetRenderTargets(1, target.GetAddressOf(), stencil.Get());
      if (kept) {
        contact_shadows::KeepClouds(context.Get(), true);
      }
      context->Draw(4, 0);
      context->ClearState();
    }
    if (applied) {
      ComPtr<ID3D11ShaderResourceView> mask_srv;
      device->CreateShaderResourceView(mask.Get(), nullptr, mask_srv.GetAddressOf());
      context->CSSetShaderResources(0, 1, depth_srv.GetAddressOf());
      context->CSSetShaderResources(4, 1, mask_srv.GetAddressOf());
      context->CSSetShaderResources(32, 1, list_srv.GetAddressOf());
      context->CSSetConstantBuffers(0, 1, batch_buffer.GetAddressOf());
      CHECK(contact_shadows::Apply(context.Get(), {}, visibility_srv.Get(), nullptr, false, replace).sun);
      context->ClearState();
    }

    D3D11_TEXTURE2D_DESC staging_desc = mask_desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf());
    context->CopyResource(staging.Get(), mask.Get());
    std::vector<uint32_t> texels(game_mask.size());
    for (UINT index = 0; index < 2; ++index) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(context->Map(staging.Get(), index, D3D11_MAP_READ, 0, &mapped))) continue;
      for (UINT y = 0; y < HEIGHT; ++y) {
        std::copy_n(reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch)), WIDTH,
                    texels.begin() + (((static_cast<size_t>(index) * HEIGHT) + y) * WIDTH));
      }
      context->Unmap(staging.Get(), index);
    }
    return texels;
  };

  // Per case: texels where the sun's channels differ from the darker of the rays' and the clouds', where any other byte
  // differs from what the game drew.
  struct Case {
    const char* name;
    std::array<float, 4> channel;
    uint32_t bits;
  };
  const std::array<Case, 3> cases = {{{"G", {0.f, 1.f, 0.f, 0.f}, 0x0000FF00u}, {"A", {0.f, 0.f, 0.f, 1.f}, 0xFF000000u},
                                      {"R + B", {1.f, 0.f, 1.f, 0.f}, 0x00FF00FFu}}};
  for (const auto& sun_case : cases) {
    const auto rays_alone = frame({.channel = sun_case.channel, .cleared = true});
    const auto clouds_alone = frame({.channel = sun_case.channel, .cleared = true, .cloudy = true, .applied = false});
    const auto game = frame({.channel = sun_case.channel, .cloudy = true, .applied = false});
    const auto replaced = frame({.channel = sun_case.channel, .replace = true, .cloudy = true, .kept = true});
    // The next frame, no clouds drawn: none of the last frame's.
    const auto cloudless = frame({.channel = sun_case.channel, .replace = true});
    const auto lost = frame({.channel = sun_case.channel, .replace = true, .cloudy = true});
    const auto darker = frame({.channel = sun_case.channel, .cloudy = true, .kept = true});
    size_t sun_off = 0;
    size_t kept_off = 0;
    size_t cloudless_off = 0;
    size_t clouds_lost = 0;
    size_t control_differs = 0;
    size_t shadowed = 0;
    for (size_t texel = 0; texel < game_mask.size(); ++texel) {
      const bool sun_texel = texel < TEXELS && texel / WIDTH >= SKY_ROWS;
      const uint32_t bits = sun_texel ? sun_case.bits : 0u;
      uint32_t expected = 0;
      for (uint32_t byte = 0xFF; byte != 0; byte <<= 8) expected |= std::max(rays_alone[texel] & byte, clouds_alone[texel] & byte);
      if ((replaced[texel] & bits) != (expected & bits)) ++sun_off;
      if ((replaced[texel] & ~bits) != (game[texel] & ~bits)) ++kept_off;
      if ((cloudless[texel] & bits) != (rays_alone[texel] & bits) || (cloudless[texel] & ~bits) != (game_mask[texel] & ~bits)) ++cloudless_off;
      if ((lost[texel] & bits) != (expected & bits)) ++clouds_lost;
      if ((darker[texel] & bits) != (expected & bits)) ++control_differs;
      if ((rays_alone[texel] & bits) != 0u) ++shadowed;
    }
    std::printf("sun in slice 0 %s: the sun's channels %zu of %u texels off the rays' and the clouds' (%zu texels shadowed by rays), other bytes / "
                "slice 1 / sky %zu off the game's; the next frame without clouds %zu off the rays' alone; CONTROLS: clouds not kept %zu texels "
                "without them, max alone %zu texels keep the cascades' darker shadow\n",
                sun_case.name, sun_off, SUN_TEXELS, shadowed, kept_off, cloudless_off, clouds_lost, control_differs);
    CHECK(sun_off == 0);
    CHECK(kept_off == 0);
    CHECK(cloudless_off == 0);
    // The 64x64 mask's bars (> 1000 of its 56 x 64 sun texels) as the same share of the 4K mask's.
    CHECK(shadowed * (56 * 64) > 1000ull * SUN_TEXELS);
    CHECK(control_differs * (56 * 64) > 1000ull * SUN_TEXELS);
    // Clouds lie on a quarter of the texels and are darker than the rays on half of those or more (the rays are random too).
    CHECK(clouds_lost * 10 > SUN_TEXELS);
  }
  // The sun in slice 1 (its target isn't bound), or no sun: the mask untouched.
  for (const bool with_sun : {true, false}) {
    const auto untouched = frame({.slice = 1, .with_sun = with_sun, .replace = true});
    size_t off = 0;
    for (size_t texel = 0; texel < game_mask.size(); ++texel) off += (untouched[texel] != game_mask[texel]) ? 1u : 0u;
    std::printf("%s: %zu texels off the game's mask\n", with_sun ? "sun in slice 1" : "no sun", off);
    CHECK(off == 0);
  }
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
