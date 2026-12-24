// Ryse's Rays Replace Shadow Maps on the GPU, with the add-on's own code (rysesonofrome/contact_shadows.hpp's KeepClouds and
// Apply) and its built csos: into the shadow mask array (RGBA8, two slices, every channel holding the game's values) the game
// draws the clouds' shadow (ps D4E2987B: four vertices, the sun's channel only, here inside a stencil), which KeepClouds
// draws apart before it; then Apply before the lighting. Checked, for the sun in slice 0's G, A, R + B:
// the sun's channels hold the darker of the rays' shadow and the clouds', bit for bit, and nothing of the cascades'; every
// other channel, slice 1 and the sky keep the game's bytes bit for bit; a frame without the clouds' draw after one with it
// holds the rays' alone. The sun in slice 1, or none: nothing changes.
// CONTROLS: the clouds not kept (as before 12-22) loses them; the max pass alone (the row off) keeps the cascades' shadow
// where it is darker (both must differ).
// The sun through ears and leaves (sun_through.hlsli), with a G-buffer of 19 surfaces (plain, painted self-shadow, skin of six
// thicknesses with and without its mark, stained skin, four leaves) at six angles to the sun, against the same frame with the two
// pixel shaders of the commit before it (`today`), to the bit in every byte of both slices. Where the sun only shines through
// (N.L <= 0): bar 1 skin keeps the game's shadow under the rays, 2 leaves never under the rays, 3 both without the rays
// (Contact Shadows alone), 4 nothing with keeps_maps 0; everywhere else, and with a G-buffer view missing (bar 6), today's. Bar 5:
// both off, Apply draws nothing and holds nothing. Bar 7: skin is told from leaves (a white leaf counts as skin). `today` itself
// and each planted fault must fail its bar. The debug layer says nothing it does not say about today's shaders.
// Argument: the folder with today\ and the faults' shaders (run.ps1 makes it).
#include <windows.h>

#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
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
#include <map>
#include <string>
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

// The surfaces of the G-buffer's rows and what the game's lighting makes of them: light through (0 none, 1 a leaf's, 2 skin's).
struct Surface {
  const char* name;
  float normal_w;                    // the normal target's alpha when no light comes through
  std::array<float, 3> transmitted;  // else the colour let through (linear)
  float mark;                        // the colour target's alpha
  int through;
};

std::vector<Surface> Surfaces() {
  std::vector<Surface> surfaces = {{"plain", 0.5f, {}, 0.f, 0}, {"painted self-shadow", 0.3f, {}, 0.f, 0}};
  const auto skin = [](float thickness) {
    return std::array<float, 3>{std::exp((thickness - 1.f) * 8.f), std::exp((thickness - 1.f) * 40.f), std::exp((thickness - 1.f) * 64.f)};
  };
  for (const float mark : {0.24f, 0.f}) {
    for (const float thickness : {0.2f, 0.5f, 0.8f, 0.9f, 0.95f, 1.f}) {
      surfaces.push_back({(mark != 0.f) ? "skin, marked" : "skin, no mark", 0.f, skin(thickness), mark, 2});
    }
  }
  auto stained = skin(0.9f);
  stained[0] *= 0.5f;
  surfaces.push_back({"skin, stained", 0.f, stained, 0.24f, 2});
  surfaces.push_back({"leaf, green", 0.f, {0.3f, 0.5f, 0.1f}, 0.f, 1});
  surfaces.push_back({"leaf, yellow", 0.f, {0.6f, 0.55f, 0.1f}, 0.f, 1});
  surfaces.push_back({"leaf, red", 0.f, {0.5f, 0.05f, 0.03f}, 0.f, 1});
  surfaces.push_back({"leaf, white", 0.f, {1.f, 1.f, 1.f}, 0.f, 2});
  return surfaces;
}

constexpr std::array<float, 6> SUN_ANGLES = {-1.f, -0.3f, -1e-3f, 0.f, 1e-3f, 0.5f};  // N.L of the G-buffer's columns
constexpr UINT ANGLE_WIDTH = 16;                                                       // pixels, over and over across the picture

// The two pixel shaders of one build: Apply's own, today's or a planted fault's.
struct Shaders {
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11PixelShader> keep;
};

}  // namespace

int main(int argument_count, char** arguments) {
  namespace contact_shadows = rysesonofrome::contact_shadows;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("no device (with the debug layer)\n");
    return 2;
  }
  if (argument_count < 2) {
    std::printf("usage: ryse_sun_replace <the folder with today's and the faults' shaders>\n");
    return 2;
  }
  ComPtr<ID3D11InfoQueue> messages;
  if (FAILED(device.As(&messages))) return 2;
  messages->SetMessageCountLimit(static_cast<UINT64>(-1));
  // The debug layer's warnings and errors since the last call, by their number.
  std::map<int, std::string> texts;
  const auto complaints = [&]() {
    std::map<int, size_t> counts;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> storage(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      if (FAILED(messages->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      ++counts[message->ID];
      texts.try_emplace(message->ID, message->pDescription);
    }
    messages->ClearStoredMessages();
    return counts;
  };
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

  // The scene: a flat depth below the sky rows, nearer than 0.4 of the far plane's distance, from where sss_bend fades its shadow out
  // (its FarFade, gone at 0.6; `faded_depth`: half of it left); the rays' visibility random, fully lit on the left quarter.
  std::vector<float> depth(TEXELS);
  std::vector<float> faded_depth(TEXELS);
  std::vector<float> visibility(TEXELS);
  std::vector<float> clouds(TEXELS);  // none in every other block of rows
  for (UINT texel = 0; texel < TEXELS; ++texel) {
    depth[texel] = (texel / WIDTH < SKY_ROWS) ? 1.f : 0.25f;
    faded_depth[texel] = (texel / WIDTH < SKY_ROWS) ? 1.f : 0.5f;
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
  const auto faded_depth_srv = float_texture(faded_depth);
  const auto visibility_srv = float_texture(visibility);
  const auto clouds_srv = float_texture(clouds);
  // PER_BATCH: a camera looking down +z, 48 degrees high. Contact Shadows need a real one: on the flat depth Bend's sum is fully dark
  // from about 1/1,070 of the way to the sun's place on the screen, here 9 of the 9,600 pixels.
  const std::array<float, 32> batch = {-80.f, 45.f, 100.f, 0.f, -80.f, -45.f, 100.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.1f, 100.f, 0.f, 0.f,
                                       0.3f, 0.8f, 0.2f, 0.f, 1.f, 1.f, 1.f, 0.f, 80.f, 45.f, 100.f, 0.f, WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT};
  const auto constants = [&](const void* values, UINT bytes) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
    return buffer;
  };
  // Two suns: along y, where N.L = 0 is exact, and the one above, under which Contact Shadows are fully dark on the flat depth.
  auto batch_y = batch;
  batch_y[16] = 0.f;
  batch_y[17] = 1.f;
  batch_y[18] = 0.f;
  const std::array<ComPtr<ID3D11Buffer>, 2> batch_buffers = {constants(batch_y.data(), sizeof(batch)), constants(batch.data(), sizeof(batch))};
  // The G-buffer as the game's skin and leaf shaders write it, in 16-bit floats, one for each sun: normals (t1), specular (t2),
  // colour (t3). `through`: each texel's light through; -1 where N.L is too near 0 for a sum in another order.
  const std::vector<Surface> surfaces = Surfaces();
  const auto surface_at = [&](size_t texel) { return std::min((texel / WIDTH - SKY_ROWS) * surfaces.size() / (HEIGHT - SKY_ROWS), surfaces.size() - 1); };
  std::array<std::array<ComPtr<ID3D11ShaderResourceView>, 3>, 2> surface_views;
  std::array<std::vector<int8_t>, 2> through;
  for (size_t sun = 0; sun < through.size(); ++sun) {
    const auto& sun_batch = (sun == 0) ? batch_y : batch;
    std::array<float, 3> toward = {sun_batch[16], sun_batch[17], sun_batch[18]};
    const float length = std::sqrt((toward[0] * toward[0]) + (toward[1] * toward[1]) + (toward[2] * toward[2]));
    for (auto& value : toward) value /= length;
    const float across_length = std::hypot(toward[0], toward[1]);
    const std::array<float, 3> across = {toward[1] / across_length, -toward[0] / across_length, 0.f};
    std::array<std::vector<std::array<uint16_t, 4>>, 3> targets;
    for (auto& target : targets) target.resize(TEXELS);
    through[sun].assign(TEXELS, 0);
    const auto half = [](float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); };
    const auto decoded = [](uint16_t value) { return (DirectX::PackedVector::XMConvertHalfToFloat(value) * 2.f) - 1.f; };
    for (size_t texel = SKY_ROWS * WIDTH; texel < TEXELS; ++texel) {
      const Surface& surface = surfaces[surface_at(texel)];
      const float angle = SUN_ANGLES[(texel % WIDTH / ANGLE_WIDTH) % SUN_ANGLES.size()];
      const float side = std::sqrt(1.f - (angle * angle));
      std::array<float, 4> normal = {0.f, 0.f, 0.f, surface.normal_w};
      for (size_t axis = 0; axis < 3; ++axis) normal[axis] = (((toward[axis] * angle) + (across[axis] * side)) * 0.5f) + 0.5f;
      std::array<float, 4> specular = {0.2f, 0.2f, 0.5f, 0.5f};
      if (surface.normal_w == 0.f) {
        const float red = std::sqrt(surface.transmitted[0]);
        const float green = std::sqrt(surface.transmitted[1]);
        const float blue = std::sqrt(surface.transmitted[2]);
        normal[3] = (((0.299f * red) + (0.587f * green) + (0.114f * blue)) * 0.5f) + 0.5f;
        specular[2] = ((-0.1687f * red) - (0.3312f * green) + (0.5f * blue)) + 0.5f;
        specular[3] = ((0.5f * red) - (0.4186f * green) - (0.0813f * blue)) + 0.5f;
      }
      const std::array<float, 4> colour = {0.4f, 0.4f, 0.4f, surface.mark};
      for (size_t part = 0; part < 4; ++part) {
        targets[0][texel][part] = half(normal[part]);
        targets[1][texel][part] = half(specular[part]);
        targets[2][texel][part] = half(colour[part]);
      }
      float facing = 0.f;
      for (size_t axis = 0; axis < 3; ++axis) facing += decoded(targets[0][texel][axis]) * sun_batch[16 + axis];
      // Along y the sum is exact.
      if (sun == 1 && std::abs(facing) <= 1e-6f) {
        through[sun][texel] = -1;
      } else if (facing <= 0.f) {
        through[sun][texel] = static_cast<int8_t>(surface.through);
      }
    }
    for (size_t target = 0; target < targets.size(); ++target) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH,
                                         .Height = HEIGHT,
                                         .MipLevels = 1,
                                         .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                         .SampleDesc = {.Count = 1},
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = targets[target].data(), .SysMemPitch = WIDTH * 8};
      ComPtr<ID3D11Texture2D> texture;
      CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
      CHECK(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, surface_views[sun][target].GetAddressOf())));
    }
  }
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
    size_t sun = 1;            // batch_buffers' and the G-buffer's
    uint32_t views = 0;        // which of the G-buffer's three are bound (bits)
    bool rays = true;
    bool faded = false;  // on `faded_depth`
    contact_shadows::Settings settings = {};
    ID3D11Query* start = nullptr;  // timestamps around Apply
    ID3D11Query* end = nullptr;
  };
  const auto frame = [&](const Frame& how) {
    const auto& [slice, channel, with_sun, replace, cleared, cloudy, kept, applied, sun, views, rays, faded, settings, start, end] = how;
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
    const std::vector<uint32_t> zeros(cleared ? game_mask.size() : 0u, 0u);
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
      const auto& surface_depth = (faded ? faded_depth_srv : depth_srv);
      context->CSSetShaderResources(0, 1, surface_depth.GetAddressOf());
      context->CSSetShaderResources(4, 1, mask_srv.GetAddressOf());
      context->CSSetShaderResources(32, 1, list_srv.GetAddressOf());
      context->CSSetConstantBuffers(0, 1, batch_buffers[sun].GetAddressOf());
      for (UINT view = 0; view < 3; ++view) {
        if ((views & (1u << view)) != 0u) context->CSSetShaderResources(1 + view, 1, surface_views[sun][view].GetAddressOf());
      }
      if (start != nullptr) context->End(start);
      const auto put_in = contact_shadows::Apply(context.Get(), settings, rays ? visibility_srv.Get() : nullptr, nullptr, false, replace);
      if (end != nullptr) context->End(end);
      CHECK(put_in.sun == rays);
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

  // The sun through ears and leaves. Apply's shaders are changed in place: the host's part is this build's in every frame.
  auto& shaders = contact_shadows::internal::objects;
  const Shaders ours = {.pixel = shaders.pixel_shader, .keep = shaders.keep_shader};
  const auto load = [&](const std::string& name) {
    Shaders loaded;
    const auto read = [&](const char* file) {
      std::ifstream stream(std::filesystem::path(arguments[1]) / name / file, std::ios::binary);
      const std::vector<char> code((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
      ComPtr<ID3D11PixelShader> shader;
      if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) {
        std::printf("FAIL no shader %s of %s\n", file, name.c_str());
        ++failures;
      }
      return shader;
    };
    loaded.pixel = read("0x52C5E003.cso");
    loaded.keep = read("rt_sun_keep.cso");
    return loaded;
  };
  const auto use = [&](const Shaders& chosen) {
    shaders.pixel_shader = chosen.pixel;
    shaders.keep_shader = chosen.keep;
  };
  const Shaders today = load("today");
  if (failures != 0) return 1;
  constexpr uint32_t ALL_VIEWS = 7u;
  constexpr std::array<float, 2> KEEPS = {0.f, 1.f};
  complaints();

  for (const auto& sun_case : {cases[0], cases[2]}) {
    // The game's own mask, and today's of each kind of frame.
    use(today);
    const auto game = frame({.channel = sun_case.channel, .cloudy = true, .applied = false});
    std::array<std::vector<uint32_t>, 2> today_rays;     // by replace
    std::array<std::vector<uint32_t>, 2> today_contact;  // by sun
    for (const bool replace : {false, true}) {
      today_rays[replace ? 1 : 0] = frame({.channel = sun_case.channel, .replace = replace, .cloudy = true, .kept = replace, .views = ALL_VIEWS});
    }
    for (size_t sun = 0; sun < 2; ++sun) {
      today_contact[sun] = frame({.channel = sun_case.channel, .cloudy = true, .sun = sun, .views = ALL_VIEWS, .rays = false});
    }
    const auto today_complaints = complaints();
    // Do the frames ask anything: today's shaders darken at least half of the pixels each rule is about.
    const auto darkened = [&](const std::vector<uint32_t>& mask, size_t sun, int kind) {
      size_t count = 0;
      size_t dark = 0;
      for (size_t texel = 0; texel < TEXELS; ++texel) {
        if (through[sun][texel] != kind) continue;
        ++count;
        if (mask[texel] != game[texel]) ++dark;
      }
      std::printf("  %s with the sun only from behind, sun %zu: %zu of %zu changed by today's shaders\n", (kind == 2) ? "skin" : "leaves", sun, dark, count);
      return count != 0 && dark * 2 >= count;
    };
    for (const int kind : {1, 2}) {
      std::printf("rays in the maps' place:\n");
      CHECK(darkened(today_rays[1], 0, kind));
      std::printf("Contact Shadows alone:\n");
      CHECK(darkened(today_contact[1], 1, kind));
    }

    // Every bar with these shaders: how many texels are off, by bar.
    const auto judge = [&](const Shaders& chosen, bool whole) {
      use(chosen);
      std::array<size_t, 8> off = {};
      const auto compare = [&](const std::vector<uint32_t>& now, const std::vector<uint32_t>& before, size_t sun, float keeps, bool rays, int bar) {
        for (size_t texel = 0; texel < now.size(); ++texel) {
          const int kind = (texel < TEXELS) ? through[sun][texel] : 0;
          if (kind < 0) continue;
          const bool stays = kind != 0 && (bar != 6) && (!rays || (keeps != 0.f && kind == 2));
          if (now[texel] != (stays ? game : before)[texel]) ++off[(bar == 1 && kind == 1) ? 2 : bar];
        }
      };
      for (size_t sun = 0; sun < 2; ++sun) {
        for (const bool replace : {false, true}) {
          for (const float keeps : KEEPS) {
            const auto now = frame({.channel = sun_case.channel,
                                    .replace = replace,
                                    .cloudy = true,
                                    .kept = replace,
                                    .sun = sun,
                                    .views = ALL_VIEWS,
                                    .settings = {.keeps_maps = keeps}});
            compare(now, today_rays[replace ? 1 : 0], sun, keeps, true, (keeps == 0.f) ? 4 : 1);
            if (keeps == 0.f || !replace) continue;
            // Bar 7: the game's shadow stays on what counts as skin alone.
            for (size_t row = 0; row < surfaces.size(); ++row) {
              size_t as_skin = 0;
              size_t as_leaf = 0;
              for (size_t texel = SKY_ROWS * WIDTH; texel < TEXELS; ++texel) {
                if (through[sun][texel] <= 0 || surface_at(texel) != row || game[texel] == today_rays[1][texel]) continue;
                ++((now[texel] == game[texel]) ? as_skin : as_leaf);
              }
              if (surfaces[row].through == 0) continue;
              off[7] += (surfaces[row].through == 2) ? as_leaf : as_skin;
              if (whole) std::printf("  %-14s row %2zu, sun %zu: %zu texels kept as skin, %zu not\n", surfaces[row].name, row, sun, as_skin, as_leaf);
              if (whole) CHECK(as_skin + as_leaf > 1000);
            }
          }
        }
        const auto now = frame({.channel = sun_case.channel, .cloudy = true, .sun = sun, .views = ALL_VIEWS, .rays = false});
        compare(now, today_contact[sun], sun, 1.f, false, 3);
      }
      if (whole) {
        for (const uint32_t views : {0u, 6u, 5u, 3u}) {  // none, and each of the three missing
          const auto rays = frame({.channel = sun_case.channel, .replace = true, .cloudy = true, .kept = true, .views = views});
          compare(rays, today_rays[1], 1, 1.f, true, 6);
          const auto contact = frame({.channel = sun_case.channel, .cloudy = true, .views = views, .rays = false});
          compare(contact, today_contact[1], 1, 1.f, false, 6);
        }
        // Both off: no draw, and the game's mask is let go.
        const auto untouched = frame({.channel = sun_case.channel, .cloudy = true, .views = ALL_VIEWS, .rays = false, .settings = {.strength = 0.f}});
        for (size_t texel = 0; texel < untouched.size(); ++texel) off[5] += (untouched[texel] != game[texel]) ? 1u : 0u;
        CHECK(shaders.mask == nullptr && shaders.mask_target == nullptr);
      }
      return off;
    };
    const auto off = judge(ours, true);
    std::printf("sun through surfaces, %s: texels off by bar: 1 %zu, 2 %zu, 3 %zu, 4 %zu, 5 %zu, 6 %zu, 7 %zu\n", sun_case.name, off[1], off[2], off[3], off[4],
                off[5], off[6], off[7]);
    for (size_t bar = 1; bar < off.size(); ++bar) {
      if (off[bar] == 0) continue;
      std::printf("FAIL bar %zu\n", bar);
      ++failures;
    }
    for (const auto& [id, count] : complaints()) {
      const bool known = today_complaints.contains(id);
      std::printf("debug layer, %s: %zu x %s\n", known ? "as today" : "NEW", count, texts[id].c_str());
      CHECK(known);
    }
    if (sun_case.bits != cases[0].bits) continue;

    // CONTROL of `darkened`: where sss_bend leaves half of its shadow, today's shaders darken too few pixels. And that shadow's own
    // byte, into an empty mask, at both places (a report).
    use(today);
    const auto half_dark = frame({.channel = sun_case.channel, .cloudy = true, .sun = 1, .views = ALL_VIEWS, .rays = false, .faded = true});
    for (const int kind : {1, 2}) {
      std::printf("CONTROL Contact Shadows alone, faded:\n");
      CHECK(!darkened(half_dark, 1, kind));
    }
    for (const bool faded : {false, true}) {
      const auto alone = frame({.channel = sun_case.channel, .cleared = true, .sun = 1, .views = ALL_VIEWS, .rays = false, .faded = faded});
      std::array<size_t, 256> bytes = {};
      for (size_t texel = SKY_ROWS * WIDTH; texel < TEXELS; ++texel) ++bytes[(alone[texel] >> 8) & 0xFFu];
      const auto most = std::ranges::max_element(bytes);
      std::printf("Contact Shadows' own shadow%s: %zu / 255 on %zu of %u texels\n", faded ? ", faded" : "", static_cast<size_t>(most - bytes.begin()), *most, SUN_TEXELS);
    }

    // Each planted fault fails its bar.
    struct Fault {
      const char* name;
      size_t bar;
    };
    constexpr std::array<Fault, 9> FAULTS = {{{"today", 1},
                                              {"today", 3},
                                              {"seventh_power", 7},
                                              {"edge_left_out", 1},
                                              {"slots_swapped", 1},
                                              {"always_kept", 4},
                                              {"leaves_kept", 2},
                                              {"keep_pass_forgotten", 1},
                                              {"contact_on_through", 3}}};
    for (const auto& [name, bar] : FAULTS) {
      const auto fault_off = judge(load(name), false);
      std::printf("CONTROL %s: bar %zu %s (off by bar: 1 %zu, 2 %zu, 3 %zu, 4 %zu, 7 %zu)\n", name, bar, (fault_off[bar] != 0) ? "fails, as it must" : "DOES NOT FAIL",
                  fault_off[1], fault_off[2], fault_off[3], fault_off[4], fault_off[7]);
      CHECK(fault_off[bar] != 0);
    }
    complaints();
  }

  // What the two passes cost on this card, before and now (a report, no bar: other programs run beside it).
  for (const bool now : {false, true}) {
    use(now ? ours : today);
    std::vector<double> times;
    for (int turn = 0; turn < 9; ++turn) {
      const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
      const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
      ComPtr<ID3D11Query> disjoint;
      ComPtr<ID3D11Query> start;
      ComPtr<ID3D11Query> end;
      device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf());
      device->CreateQuery(&stamp_desc, start.GetAddressOf());
      device->CreateQuery(&stamp_desc, end.GetAddressOf());
      context->Begin(disjoint.Get());
      frame({.replace = true, .cloudy = true, .kept = true, .views = ALL_VIEWS, .start = start.Get(), .end = end.Get()});
      context->End(disjoint.Get());
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT rate = {};
      UINT64 from = 0;
      UINT64 to = 0;
      while (context->GetData(disjoint.Get(), &rate, sizeof(rate), 0) == S_FALSE) Sleep(0);
      while (context->GetData(start.Get(), &from, sizeof(from), 0) == S_FALSE) Sleep(0);
      while (context->GetData(end.Get(), &to, sizeof(to), 0) == S_FALSE) Sleep(0);
      if (!rate.Disjoint && rate.Frequency != 0) times.push_back(static_cast<double>(to - from) * 1000. / static_cast<double>(rate.Frequency));
    }
    std::ranges::sort(times);
    if (!times.empty()) std::printf("cost of Apply with the rays, %s: %.3f ms (middle of %zu)\n", now ? "now" : "before", times[times.size() / 2], times.size());
  }
  std::printf("private %.1f GB, peak %.1f GB\n", tw_test::PrivateGb(false), tw_test::PrivateGb(true));
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
