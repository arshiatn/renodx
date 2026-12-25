// Rome Remastered's ray tracing host (src/games/twromeremastered/ray_tracing.hpp) on the GPU, through the module's own code
// and the shaders the addon embeds (build\twromeremastered.include), the game's own forward PBR pixel shader (ps
// 52170167, the battle's most drawn: its DXBC from the dump, argv[1]) and the cameras and frame constants of ATN's
// 2026-11-14 traces. tests.exe <0x52170167.ps_5_0.cso>
// 1. SceneDraw: a prepass draw into the scene's depth (no target, depth written) is in the scene, captured every frame;
//    out: a unit's, the grass's, a terrain overlay's, a banner's vertex shader, a draw with a target, another depth (the
//    cascades'), depth not written (the forward pass's EQUAL); the battle's kinds only as Battle Objects lets them in
//    (Tested: none, Solid: solid ones, All: an alpha-tested one too). The battle's terrain 7DD754DA flagged terrain (no
//    200 m part limit), every draw its own capture (8.); CONTROL: a prop and the PBR kind are parts.
// 2. The trace's camera: rt_positions (rt_core's bytes) with the jittered battle camera given transposed gives each
//    pixel's world position on a ground plane (against the CPU), the sky 0, the eye where the view says; CONTROL: the
//    camera untransposed is far off.
// 3. Trace without the helper: nothing with the rows off; its objects made, no trace (the helper missing). rt_frame_sun:
//    the frame constants' c2 (toward the sun) normalised into the sun texture's texel 0, texel 1 (the camera) kept;
//    CONTROL: not c1.
// 4. DrawMultiply: the mask's red x the visibility (to 1 / 255), its green kept, 1 keeps the red to the bit; ASSAO's R8 the
//    same; the game's state (targets, viewport, blend, shaders, a view, the topology) the same after. ASSAO's R8 cleared to
//    open first (Multiply's rays in place of the game's AO) the visibility to the bit; CONTROL: not cleared, the game's 204
//    under it.
// 5. The game's bytes: the PBR pixel shader's output is affine in the mask's red (the sun's term x it; 1 is the game's
//    unshadowed light), the mask's green changes nothing; the AO changes it; the mask and the AO multiplied by the module
//    (4) light it as the products would.
// 6. contact_shadows::Draw (Bend's march, twattila's sss_setup / sss_bend, into the mask): a pillar's shadow from a sun at
//    the camera's left darkens the ground the CPU finds shadowed, the sunlit ground and the mask's green kept; CONTROL: the
//    sun at the right (the setup's sign the other way) leaves it lit. Softness (sss_blur): more partial pixels, the same
//    dark share. Softer Away from the Caster (sss_bend_extended_find, sss_soft): each shadowed pixel's penumbra is the CPU
//    caster's distance x tan(half the disk) in pixels at its distance (median within 25%), growing away from the pillar;
//    CONTROL: without the camera's inverse projection, not. The Debug View (sss_debug): 0.8 x the light the mask kept,
//    Screen Edge red only with it, once a frame; CONTROL: a frame without the march leaves the tone mapper's output.
// 7. DLSS below 100% with the rays (rt_core Host::depth_at_render_size): the kept depth's size is the render size; a
//    prepass draw into the render-size depth is the main view's for Capture; CONTROL: without the field, another size;
//    today's rule at the bridge's size kept. DrawMultiply reads the traced visibility's top-left corner texel for texel.
// 8. (Inside 7.) One mesh drawn again with another object matrix (VS b7, outside rt_core's key): captured with every_draw;
//    CONTROL without: dropped.
// 9. Unprojection 1-5 km out: positions in doubles and captures as offsets from the eye within 1 cm; CONTROL the float
//    forms (rt_positions, rt_vertices without RT_VERTICES_RELATIVE) off by more than 10 cm.
// 10. Multiply into the game's targets below its highest settings: a shadow mask of half the render's size (odd sizes too)
//    takes the visibility at (2x + 1, 2y + 1) to the bit, Bend's march the same (in 6.); CONTROL: a third's size stays. The
//    game's last ASSAO pass of each quality (its DXBC from the dump, next to argv[1]) is one the add-on hooks, the rays' AO
//    in its place to the bit.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twromeremastered/contact_shadows.hpp"
#include "src/games/twromeremastered/ray_tracing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

// utils/settings.hpp's (the graphics page's modules through dlaa.hpp)
extern "C" __declspec(dllexport) const char* const NAME = "Rome Remastered test";

using Microsoft::WRL::ComPtr;
namespace rays = twromeremastered::ray_tracing;
namespace dlaa = twromeremastered::dlaa;
using Camera = std::array<float, 48>;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}

// trace_40_021503 (battle): VS b5 at the AO apply, PS b8 there.
constexpr Camera BATTLE = {-0.96002036f, -0.052900452f, -0.27488625f, 0, 0, 0.98198146f, -0.18897732f, 0, 0.27993017f, -0.18142207f,
                           -0.9427222f, 0, -390.28714f, -297.02258f, 43.657784f, 1, 1.0805525f, 0, 0, 0, 0, 1.9209821f, 0, 0, -0.f,
                           -0.f, 1.00004f, 1, 0, 0, -1.00004f, 0, -1.0373523f, -0.10162082f, -0.27489725f, -0.27488625f, 0,
                           1.8863689f, -0.18898489f, -0.18897732f, 0.30247924f, -0.34850857f, -0.94276f, -0.9427222f, -421.72574f,
                           -570.5751f, 42.659492f, 43.657784f};
constexpr std::array<uint32_t, 2> FRAME_BITS = {0x00000F00u, 0x00000870u};  // c0.xy as the trace printed them (5.381e-42, 3.027e-42)
constexpr std::array<float, 14> FRAME_REST = {0.00026041668f, 0.00046296295f, -378.39532f, 299.92102f, 96.52386f, 20.f, 0.03954813f,
                                              0.68519264f, 0.7272873f, 0.f, 0.15909064f, 0.15909027f, 0.1590898f, 9360.f};

using Matrix = std::array<double, 16>;
static Matrix Rows(const float* values) {
  Matrix result = {};
  for (int index = 0; index < 16; ++index) result[index] = values[index];
  return result;
}
static Matrix Inverse(Matrix m) {
  Matrix inverse = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(m[(row * 4) + column]) > std::abs(m[(pivot * 4) + column])) pivot = row;
    }
    for (int index = 0; index < 4; ++index) {
      std::swap(m[(pivot * 4) + index], m[(column * 4) + index]);
      std::swap(inverse[(pivot * 4) + index], inverse[(column * 4) + index]);
    }
    const double scale = 1. / m[(column * 4) + column];
    for (int index = 0; index < 4; ++index) {
      m[(column * 4) + index] *= scale;
      inverse[(column * 4) + index] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[(row * 4) + column];
      for (int index = 0; index < 4; ++index) {
        m[(row * 4) + index] -= factor * m[(column * 4) + index];
        inverse[(row * 4) + index] -= factor * inverse[(column * 4) + index];
      }
    }
  }
  return inverse;
}
static std::array<double, 4> Transform(const std::array<double, 4>& v, const Matrix& m) {
  std::array<double, 4> result = {};
  for (int column = 0; column < 4; ++column) {
    for (int k = 0; k < 4; ++k) result[column] += v[k] * m[(k * 4) + column];
  }
  return result;
}

static mock::Device mock_device;
static mock::CommandList command_list;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static ComPtr<ID3D11Texture2D> MakeTexture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0,
                                           UINT array_size = 1, UINT misc = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = array_size, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc};
  std::vector<D3D11_SUBRESOURCE_DATA> initial(array_size, {.pSysMem = data, .SysMemPitch = pitch});
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr ? initial.data() : nullptr), texture.GetAddressOf())));
  return texture;
}
static ComPtr<ID3D11ShaderResourceView> Srv(ID3D11Resource* resource, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
  ComPtr<ID3D11ShaderResourceView> view;
  if (format == DXGI_FORMAT_UNKNOWN) {
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(resource, nullptr, view.GetAddressOf())));
  } else {
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(resource, &desc, view.GetAddressOf())));
  }
  return view;
}
static ComPtr<ID3D11RenderTargetView> Rtv(ID3D11Resource* resource) {
  ComPtr<ID3D11RenderTargetView> view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(resource, nullptr, view.GetAddressOf())));
  return view;
}
static ComPtr<ID3D11Buffer> ConstantBuffer(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
  return buffer;
}
template <typename T>
static std::vector<T> ReadBack(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const UINT width = desc.Width;
  const UINT height = desc.Height;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> values(static_cast<size_t>(width) * height);
  for (UINT row = 0; row < height; ++row) {
    std::memcpy(&values[static_cast<size_t>(row) * width], static_cast<const std::byte*>(mapped.pData) + (row * mapped.RowPitch), width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return values;
}
static float Half(uint16_t value) {
  const uint32_t exponent = (value >> 10) & 0x1Fu;
  const float magnitude = (exponent == 0) ? std::ldexp(static_cast<float>(value & 0x3FFu), -24)
                                          : std::ldexp(static_cast<float>((value & 0x3FFu) | 0x400u), static_cast<int>(exponent) - 25);
  return ((value & 0x8000u) != 0 ? -magnitude : magnitude);
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 2);
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
  mock_device.native = device;
  command_list.owner = &mock_device;
  command_list.native = context;
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  auto& camera_state = dlaa::internal::state;
  camera_state.display = {WIDTH, HEIGHT};

  // The scene's depth (the prepass's D32) and the cascades' atlas (D16).
  const auto scene_depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  const auto atlas = MakeTexture(128, 128, DXGI_FORMAT_R16_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  ComPtr<ID3D11DepthStencilView> scene_dsv;
  ComPtr<ID3D11DepthStencilView> atlas_dsv;
  const D3D11_DEPTH_STENCIL_VIEW_DESC d32 = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_DEPTH_STENCIL_VIEW_DESC d16 = {.Format = DXGI_FORMAT_D16_UNORM, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(scene_depth.Get(), &d32, scene_dsv.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(atlas.Get(), &d16, atlas_dsv.GetAddressOf())));
  camera_state.depth = Srv(scene_depth.Get(), DXGI_FORMAT_R32_FLOAT);

  // 1. SceneDraw.
  {
    ComPtr<ID3D11DepthStencilState> writes;
    ComPtr<ID3D11DepthStencilState> equal;
    const D3D11_DEPTH_STENCIL_DESC writes_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
    const D3D11_DEPTH_STENCIL_DESC equal_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
    REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&writes_desc, writes.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&equal_desc, equal.GetAddressOf())));
    const auto colour = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto colour_rtv = Rtv(colour.Get());
    const auto scene_draw = [&](uint32_t hash, ID3D11RenderTargetView* target, ID3D11DepthStencilView* depth, ID3D11DepthStencilState* depth_state) {
      context->OMSetRenderTargets((target != nullptr ? 1u : 0u), &target, depth);
      context->OMSetDepthStencilState(depth_state, 0);
      twattila::rt_scene::SceneShader shader = {.hash = hash};
      const bool in = rays::internal::SceneDraw(context.Get(), &shader);
      return std::pair{in, shader.dynamic};
    };
    // The campaign's tested kinds in; the battle's only as Battle Objects lets them in (Solid: no pixel shader here,
    // solid; All: an alpha-tested one too); the banners never.
    const auto [pbr, pbr_dynamic] = scene_draw(0x9594545F, nullptr, scene_dsv.Get(), writes.Get());
    CHECK(pbr && pbr_dynamic);
    CHECK(scene_draw(0x8A00B527, nullptr, scene_dsv.Get(), writes.Get()).first);   // the campaign's terrain
    CHECK(!scene_draw(0xC35BD3D6, nullptr, scene_dsv.Get(), writes.Get()).first);  // a battle prop, Tested
    CHECK(!scene_draw(0x7DD754DA, nullptr, scene_dsv.Get(), writes.Get()).first);  // the battle's terrain, Tested
    rays::battle_scene = 1.f;
    CHECK(scene_draw(0xC35BD3D6, nullptr, scene_dsv.Get(), writes.Get()).first);
    CHECK(scene_draw(0x7DD754DA, nullptr, scene_dsv.Get(), writes.Get()).first);
    {
      // The battle's terrain flagged terrain (the helper's rt_scene_data: a dynamic capture without RT_TERRAIN is a part,
      // its edges 200 m at most; with it MAX_EDGE), every draw its own capture; CONTROL: a prop and the PBR kind aren't.
      const auto flagged = [&](uint32_t hash) {
        context->OMSetRenderTargets(0, nullptr, scene_dsv.Get());
        context->OMSetDepthStencilState(writes.Get(), 0);
        twattila::rt_scene::SceneShader shader = {.hash = hash};
        const bool in = rays::internal::SceneDraw(context.Get(), &shader);
        const uint32_t flags = (shader.terrain ? twattila::dlaa_bridge::RT_TERRAIN : 0u) | (shader.dynamic ? twattila::dlaa_bridge::RT_DYNAMIC : 0u);
        const bool part = (flags & (twattila::dlaa_bridge::RT_TERRAIN | twattila::dlaa_bridge::RT_DYNAMIC)) == twattila::dlaa_bridge::RT_DYNAMIC;
        return std::tuple{in, part, shader.every_draw};
      };
      const auto [terrain_in, terrain_part, terrain_every] = flagged(0x7DD754DA);
      const auto [prop_in, prop_part, prop_every] = flagged(0xC35BD3D6);
      const auto [pbr_in, pbr_part, pbr_every] = flagged(0x9594545F);
      std::printf("battle terrain: in %d, a part (200 m) %d, every draw %d; CONTROL prop / PBR: parts %d / %d\n", terrain_in ? 1 : 0,
                  terrain_part ? 1 : 0, terrain_every ? 1 : 0, prop_part ? 1 : 0, pbr_part ? 1 : 0);
      CHECK(terrain_in && !terrain_part && terrain_every);
      CHECK(prop_in && prop_part && prop_every && pbr_in && pbr_part && pbr_every);
    }
    {
      // An alpha-tested pixel shader (rt_core's classification, as the game's D2F340DB): out at Solid, in at All.
      ComPtr<ID3D11PixelShader> masked;
      ComPtr<ID3DBlob> masked_code;
      constexpr char MASKED_SOURCE[] = "Texture2D t : register(t0); SamplerState s; void main(float4 p : SV_Position, float2 uv : TEXCOORD0) {"
                                       " clip(t.Sample(s, uv).a - 0.5); }";
      REQUIRE(SUCCEEDED(D3DCompile(MASKED_SOURCE, sizeof(MASKED_SOURCE) - 1, nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0,
                                   masked_code.GetAddressOf(), nullptr)));
      REQUIRE(SUCCEEDED(device->CreatePixelShader(masked_code->GetBufferPointer(), masked_code->GetBufferSize(), nullptr, masked.GetAddressOf())));
      twattila::rt_scene::internal::pixel_coverage[reinterpret_cast<uint64_t>(masked.Get())] =
          twattila::rt_scene::internal::ClassifyCoverage({static_cast<const uint8_t*>(masked_code->GetBufferPointer()), masked_code->GetBufferSize()});
      context->PSSetShader(masked.Get(), nullptr, 0);
      const auto alpha_tested = [&] {
        twattila::rt_scene::SceneShader shader = {.hash = 0xC35BD3D6};
        context->OMSetRenderTargets(0, nullptr, scene_dsv.Get());
        context->OMSetDepthStencilState(writes.Get(), 0);
        const bool in = rays::internal::SceneDraw(context.Get(), &shader);
        return std::pair{in, shader.foliage};
      };
      CHECK(!alpha_tested().first);
      rays::battle_scene = 2.f;
      const auto [in, foliage] = alpha_tested();
      CHECK(in && foliage);
      context->PSSetShader(nullptr, nullptr, 0);
    }
    CHECK(!scene_draw(0xB6E1E42E, nullptr, scene_dsv.Get(), writes.Get()).first);  // a banner, All
    CHECK(!scene_draw(0xB31241CA, nullptr, scene_dsv.Get(), writes.Get()).first);  // a unit
    CHECK(!scene_draw(0x826801BF, nullptr, scene_dsv.Get(), writes.Get()).first);  // grass
    CHECK(!scene_draw(0x125EEF55, nullptr, scene_dsv.Get(), writes.Get()).first);  // a terrain overlay
    CHECK(!scene_draw(0x877C08D1, nullptr, scene_dsv.Get(), writes.Get()).first);  // a far tree's card
    CHECK(!scene_draw(0xC35BD3D6, colour_rtv.Get(), scene_dsv.Get(), writes.Get()).first);  // a target
    CHECK(!scene_draw(0xC35BD3D6, nullptr, atlas_dsv.Get(), writes.Get()).first);  // the cascades
    CHECK(!scene_draw(0xC35BD3D6, colour_rtv.Get(), scene_dsv.Get(), equal.Get()).first);  // the forward pass
    CHECK(!scene_draw(0xC35BD3D6, nullptr, scene_dsv.Get(), equal.Get()).first);
    {
      // The helper's ray tracing device starts again within 5 s of a trace at All (a reset or a stall): the untested
      // kinds out until the game starts again, the tested ones kept. CONTROL: no trace for 6 s (the helper's idle
      // release): kept in.
      static twattila::dlaa_bridge::Shared shared;
      twattila::dlaa_bridge::bridge.shared = &shared;
      const auto present = [&](uint32_t helper_device) {
        shared.rt_device = helper_device;
        rays::internal::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
      };
      rays::internal::trace_tick = GetTickCount64() - 6000;
      present(1);
      CHECK(!rays::battle_scene_held);
      CHECK(scene_draw(0xC35BD3D6, nullptr, scene_dsv.Get(), writes.Get()).first);
      rays::internal::trace_tick = GetTickCount64();
      present(2);
      CHECK(rays::battle_scene_held);
      CHECK(!scene_draw(0xC35BD3D6, nullptr, scene_dsv.Get(), writes.Get()).first);
      CHECK(scene_draw(0x9594545F, nullptr, scene_dsv.Get(), writes.Get()).first);
      rays::battle_scene_held = false;
      rays::internal::trace_tick = 0;
      present(0);
      twattila::dlaa_bridge::bridge.shared = nullptr;
    }
    context->ClearState();
  }

  // 2. The trace's camera through rt_positions.
  dlaa::rays = true;
  camera_state.jitter = {0.3f, -0.2f};
  {
    Camera upload = BATTLE;
    void* data = upload.data();
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 192, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    ComPtr<ID3D11Buffer> camera_buffer;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, camera_buffer.GetAddressOf())));
    const reshade::api::resource resource = {reinterpret_cast<uint64_t>(camera_buffer.Get())};
    dlaa::internal::OnMapBufferRegion(&mock_device, resource, 0, UINT64_MAX, reshade::api::map_access::write_discard, &data);
    dlaa::internal::OnUnmapBufferRegion(&mock_device, resource);
  }
  dlaa::internal::Camera camera;
  REQUIRE(dlaa::MainCamera(&camera));
  {
    const Matrix inverse_view = Inverse(Rows(BATTLE.data()));
    double eye_error = 0.;
    for (int axis = 0; axis < 3; ++axis) eye_error = std::max(eye_error, std::abs(camera.position[axis] - inverse_view[12 + axis]));
    std::printf("eye: %.3f %.3f %.3f, %.2e off the view's inverse\n", camera.position[0], camera.position[1], camera.position[2], eye_error);
    CHECK(eye_error < 1e-3);
    const Matrix jittered = Rows(camera.jittered_view_projection.data());
    const Matrix inverse_jittered = Inverse(jittered);
    const double ground = inverse_view[13] - 30.;
    std::vector<float> depth(WIDTH * HEIGHT);
    std::vector<std::array<double, 3>> world(WIDTH * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t at = (static_cast<size_t>(y) * WIDTH) + x;
        const double ndc_x = (((x + 0.5) / WIDTH) * 2.) - 1.;
        const double ndc_y = 1. - (((y + 0.5) / HEIGHT) * 2.);
        auto near_point = Transform({ndc_x, ndc_y, 0., 1.}, inverse_jittered);
        auto far_point = Transform({ndc_x, ndc_y, 0.5, 1.}, inverse_jittered);
        for (int k = 0; k < 3; ++k) {
          near_point[k] /= near_point[3];
          far_point[k] /= far_point[3];
        }
        const double along = (ground - near_point[1]) / (far_point[1] - near_point[1]);
        if (along <= 0. || along > 2000.) {
          depth[at] = 1.f;  // the sky: the depth's cleared value
          world[at] = {0., 0., 0.};
          continue;
        }
        std::array<double, 4> point = {0., 0., 0., 1.};
        for (int k = 0; k < 3; ++k) point[k] = near_point[k] + (along * (far_point[k] - near_point[k]));
        const auto drawn = Transform(point, jittered);
        depth[at] = static_cast<float>(drawn[2] / drawn[3]);
        world[at] = {point[0], point[1], point[2]};
      }
    }
    const auto depth_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), WIDTH * 4);
    const auto depth_srv = Srv(depth_texture.Get());
    const auto positions = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    const auto sun = MakeTexture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> positions_uav;
    ComPtr<ID3D11UnorderedAccessView> sun_uav;
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(positions.Get(), nullptr, positions_uav.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(sun.Get(), nullptr, sun_uav.GetAddressOf())));
    ComPtr<ID3D11ComputeShader> positions_shader;
    REQUIRE(SUCCEEDED(device->CreateComputeShader(__rt_positions.data(), __rt_positions.size(), nullptr, positions_shader.GetAddressOf())));
    const auto run = [&](const std::array<float, 16>& inverse) {
      const twattila::rt_scene::internal::PositionConstants constants = {
          .inverse_view_projection = inverse,
          .camera = {camera.position[0], camera.position[1], camera.position[2], 1.f},
          .size = {WIDTH, HEIGHT, 0, 0},
      };
      const auto buffer = ConstantBuffer(&constants, sizeof(constants));
      const std::array<ID3D11UnorderedAccessView*, 2> uavs = {positions_uav.Get(), sun_uav.Get()};
      context->CSSetShader(positions_shader.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 1, depth_srv.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
      context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
      context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
      context->ClearState();
      const auto values = ReadBack<std::array<float, 4>>(positions.Get());
      double worst = 0.;
      bool sky_zero = true;
      for (size_t at = 0; at < values.size(); ++at) {
        if (depth[at] == 1.f) {
          sky_zero = sky_zero && values[at][0] == 0.f && values[at][3] == 0.f;
          continue;
        }
        const double distance = std::hypot(world[at][0] - camera.position[0], world[at][1] - camera.position[1], world[at][2] - camera.position[2]);
        const double error = std::hypot(values[at][0] - world[at][0], values[at][1] - world[at][1], values[at][2] - world[at][2]);
        worst = std::max(worst, error / (1. + distance));
      }
      return std::pair{worst, sky_zero};
    };
    const auto [worst, sky_zero] = run(dlaa::internal::Transposed(camera.inverse_view_projection));
    const auto [control, control_sky] = run(camera.inverse_view_projection);
    std::printf("rt_positions: worst %.2e of the distance (CONTROL untransposed: %.2e)\n", worst, control);
    CHECK(worst < 1e-3);
    CHECK(sky_zero);
    CHECK(control > 0.1);
  }

  // 3. Trace without the helper; rt_frame_sun.
  std::array<float, 16> frame_constants = {};
  std::memcpy(frame_constants.data(), FRAME_BITS.data(), 8);
  std::copy(FRAME_REST.begin(), FRAME_REST.end(), frame_constants.begin() + 2);
  const auto frame_buffer = ConstantBuffer(frame_constants.data(), 64);
  {
    context->PSSetConstantBuffers(8, 1, frame_buffer.GetAddressOf());
    dlaa::rays = false;
    rays::Trace(&command_list);
    CHECK(!rays::internal::state.objects.device);
    dlaa::rays = true;
    rays::Trace(&command_list);
    CHECK(rays::internal::state.objects.device && !rays::internal::state.objects.failed && rays::internal::state.objects.sun);
    CHECK(twattila::dlaa_bridge::bridge.failed);  // no helper next to the test: no trace
    context->ClearState();
    const std::array<float, 8> marker = {9.f, 9.f, 9.f, 9.f, 7.f, 7.f, 7.f, 7.f};
    const auto sun = MakeTexture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, marker.data(), 32);
    ComPtr<ID3D11UnorderedAccessView> sun_uav;
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(sun.Get(), nullptr, sun_uav.GetAddressOf())));
    context->CSSetShader(rays::internal::state.objects.sun.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, frame_buffer.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, sun_uav.GetAddressOf(), nullptr);
    context->Dispatch(1, 1, 1);
    context->ClearState();
    const auto texels = ReadBack<std::array<float, 4>>(sun.Get());
    const double length = std::sqrt((FRAME_REST[6] * FRAME_REST[6]) + (FRAME_REST[7] * FRAME_REST[7]) + (FRAME_REST[8] * FRAME_REST[8]));
    std::printf("sun texel 0: %.5f %.5f %.5f %.1f (toward the sun, c2 / %.5f)\n", texels[0][0], texels[0][1], texels[0][2], texels[0][3], length);
    for (int axis = 0; axis < 3; ++axis) CHECK(std::abs(texels[0][axis] - (FRAME_REST[6 + axis] / length)) < 1e-5);
    CHECK(texels[0][3] == 1.f);
    CHECK(texels[1][0] == 7.f && texels[1][3] == 7.f);
    CHECK(std::abs(texels[0][0] - FRAME_REST[2]) > 1.f);  // CONTROL: not c1 (the camera)
  }

  // 4. DrawMultiply, the game's state kept.
  ComPtr<ID3D11DeviceContext1> context1;
  REQUIRE(SUCCEEDED(context.As(&context1)));
  std::vector<uint8_t> visibility_bytes(WIDTH * HEIGHT);
  for (size_t at = 0; at < visibility_bytes.size(); ++at) visibility_bytes[at] = static_cast<uint8_t>((at * 37) % 256);
  visibility_bytes[0] = 255;
  const auto visibility = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, visibility_bytes.data(), WIDTH);
  const auto visibility_srv = Srv(visibility.Get());
  {
    std::vector<std::array<uint8_t, 2>> mask_bytes(WIDTH * HEIGHT, {230, 77});
    const auto mask = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, mask_bytes.data(), WIDTH * 2);
    const auto mask_rtv = Rtv(mask.Get());
    std::vector<uint8_t> ao_bytes(WIDTH * HEIGHT, 204);
    const auto ao = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, ao_bytes.data(), WIDTH);
    const auto ao_rtv = Rtv(ao.Get());
    // The game's state at the draw.
    const auto game_target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto game_rtv = Rtv(game_target.Get());
    const auto game_view = Srv(atlas.Get(), DXGI_FORMAT_R16_UNORM);
    // One pixel in from the left and one narrower (DrawMultiply's own viewport is the mask's: 0, WIDTH).
    const D3D11_VIEWPORT game_viewport = {.TopLeftX = 1.f, .Width = WIDTH - 1.f, .Height = HEIGHT - 1.f, .MaxDepth = 1.f};
    D3D11_BLEND_DESC game_blend_desc = {};
    game_blend_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD,
                                       .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                       .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
    ComPtr<ID3D11BlendState> game_blend;
    REQUIRE(SUCCEEDED(device->CreateBlendState(&game_blend_desc, game_blend.GetAddressOf())));
    context->OMSetRenderTargets(1, game_rtv.GetAddressOf(), scene_dsv.Get());
    context->RSSetViewports(1, &game_viewport);
    context->OMSetBlendState(game_blend.Get(), nullptr, 0xFFFFFFFF);
    context->PSSetShaderResources(0, 1, game_view.GetAddressOf());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    rays::internal::DrawMultiply(context1.Get(), mask_rtv.Get(), visibility_srv.Get(), false, false);
    rays::internal::DrawMultiply(context1.Get(), ao_rtv.Get(), visibility_srv.Get(), false, false);
    ComPtr<ID3D11RenderTargetView> after_rtv;
    ComPtr<ID3D11DepthStencilView> after_dsv;
    context->OMGetRenderTargets(1, after_rtv.GetAddressOf(), after_dsv.GetAddressOf());
    D3D11_VIEWPORT after_viewport = {};
    UINT viewports = 1;
    context->RSGetViewports(&viewports, &after_viewport);
    ComPtr<ID3D11BlendState> after_blend;
    context->OMGetBlendState(after_blend.GetAddressOf(), nullptr, nullptr);
    ComPtr<ID3D11ShaderResourceView> after_view;
    context->PSGetShaderResources(0, 1, after_view.GetAddressOf());
    D3D11_PRIMITIVE_TOPOLOGY after_topology = {};
    context->IAGetPrimitiveTopology(&after_topology);
    CHECK(after_rtv == game_rtv && after_dsv == scene_dsv && after_viewport.Width == WIDTH - 1.f && after_viewport.Height == HEIGHT - 1.f
          && after_viewport.TopLeftX == 1.f);
    CHECK(after_blend == game_blend && after_view == game_view && after_topology == D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    context->ClearState();
    const auto mask_after = ReadBack<std::array<uint8_t, 2>>(mask.Get());
    const auto ao_after = ReadBack<uint8_t>(ao.Get());
    int worst = 0;
    bool green_kept = true;
    for (size_t at = 0; at < mask_after.size(); ++at) {
      worst = std::max({worst, std::abs(static_cast<int>(mask_after[at][0]) - static_cast<int>(std::lround(230. * visibility_bytes[at] / 255.))),
                        std::abs(static_cast<int>(ao_after[at]) - static_cast<int>(std::lround(204. * visibility_bytes[at] / 255.)))});
      green_kept = green_kept && mask_after[at][1] == 77;
    }
    std::printf("multiply: worst %d / 255 off the product, green kept %d, visibility 1 keeps %d and %d\n", worst, green_kept ? 1 : 0, mask_after[0][0], ao_after[0]);
    CHECK(worst <= 1);
    CHECK(green_kept);
    CHECK(mask_after[0][0] == 230 && ao_after[0] == 204);
    // The rays' AO in place of ASSAO's: its target cleared to open, then the multiply.
    constexpr std::array<float, 4> OPEN = {1.f, 1.f, 1.f, 1.f};
    context->ClearRenderTargetView(ao_rtv.Get(), OPEN.data());
    rays::internal::DrawMultiply(context1.Get(), ao_rtv.Get(), visibility_srv.Get(), false, false);
    context->ClearState();
    const auto ao_alone = ReadBack<uint8_t>(ao.Get());
    int alone = 0;
    int under_game = 0;
    for (size_t at = 0; at < ao_alone.size(); ++at) {
      alone += (ao_alone[at] == visibility_bytes[at]) ? 1 : 0;
      under_game += (visibility_bytes[at] != 0 && visibility_bytes[at] != 255 && ao_after[at] != visibility_bytes[at]) ? 1 : 0;
    }
    std::printf("rays' AO in place of ASSAO's: %d of %zu texels the visibility to the bit (CONTROL multiplied over the game's 204: %d differ)\n",
                alone, ao_alone.size(), under_game);
    CHECK(alone == static_cast<int>(ao_alone.size()));
    CHECK(under_game > static_cast<int>(ao_alone.size()) / 2);
  }

  // 5. The game's PBR pixel shader.
  {
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    REQUIRE(code.size() == 7732);
    ComPtr<ID3D11PixelShader> pbr;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, pbr.GetAddressOf())));
    // Its inputs (the dump's signature): SV_POSITION, NORMAL, POSITION, TEXCOORD0, SV_InstanceID; a ground plane below the
    // trace's camera facing the sun (its normal map's frame comes from the position's and UV's derivatives: both vary).
    const char* vertex_source = R"(
struct Output { float4 position : SV_POSITION; float3 normal : NORMAL; float3 world : POSITION; float2 uv : TEXCOORD0; nointerpolation uint instance : SV_InstanceID; };
Output main(uint id : SV_VertexID) {
  Output output;
  const float2 uv = float2((id << 1) & 2, id & 2);
  output.position = float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);
  output.normal = float3(0.f, 1.f, 0.f);
  output.world = float3(-380.f + 20.f * uv.x, 270.f, 90.f + 20.f * uv.y);
  output.uv = uv * 4.f;
  output.instance = 0u;
  return output;
})";
    ComPtr<ID3DBlob> vertex_code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_code.GetAddressOf(), errors.GetAddressOf()))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "vs compile failed");
      REQUIRE(false);
    }
    ComPtr<ID3D11VertexShader> vertex_shader;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
    const std::array<uint8_t, 4> albedo = {160, 140, 120, 255};
    const std::array<uint8_t, 4> normal_map = {128, 128, 255, 255};
    const std::array<uint8_t, 4> material = {128, 64, 255, 255};
    const auto t0 = MakeTexture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, albedo.data(), 4);
    const auto t1 = MakeTexture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, normal_map.data(), 4);
    const auto t2 = MakeTexture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, material.data(), 4);
    const std::array<uint16_t, 4> sky = {0x3400, 0x3400, 0x3800, 0x3C00};  // 0.25, 0.25, 0.5, 1 (half)
    const auto t14 = MakeTexture(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, sky.data(), 8, 6, D3D11_RESOURCE_MISC_TEXTURECUBE);
    const D3D11_SHADER_RESOURCE_VIEW_DESC cube_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE, .TextureCube = {.MipLevels = 1}};
    ComPtr<ID3D11ShaderResourceView> t14_srv;
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(t14.Get(), &cube_desc, t14_srv.GetAddressOf())));
    const std::array<uint16_t, 4> ambient = {0x3400, 0x3400, 0x3400, 0x3C00};
    const auto t15 = MakeTexture(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, ambient.data(), 8);
    // The Forward+ lists: none (every tile's count 0).
    const std::vector<uint32_t> zeros(28 * 512 / 4, 0u);
    const auto structured = [&](UINT stride) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = stride * 512, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = stride};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = zeros.data()};
      ComPtr<ID3D11Buffer> buffer;
      REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
      return Srv(buffer.Get());
    };
    const auto t16 = structured(4);
    const auto t17 = structured(28);
    // b4: the light tiles (the trace's 240 x 135 ...), b0: the material's (ones), b8: the trace's frame constants.
    const std::array<uint32_t, 4> tiles = {240, 135, 230, 33};
    const auto b4 = ConstantBuffer(tiles.data(), 16);
    const std::array<float, 8> material_constants = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    const auto b0 = ConstantBuffer(material_constants.data(), 32);
    ComPtr<ID3D11SamplerState> sampler;
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
    // The whole frame at the trace's 4K (c0 = 1 / 3840, 1 / 2160), its centre pixel read.
    const auto output = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto output_rtv = Rtv(output.Get());
    const auto t0_srv = Srv(t0.Get());
    const auto t1_srv = Srv(t1.Get());
    const auto t2_srv = Srv(t2.Get());
    const auto t15_srv = Srv(t15.Get());
    // The pixel's lit colour with the mask (`mask_red`, `mask_green`) and the AO (`ao`) as 8-bit values, or their textures.
    const auto shade = [&](ID3D11ShaderResourceView* mask_view, ID3D11ShaderResourceView* ao_view) {
      const std::array<ID3D11ShaderResourceView*, 18> views = {t0_srv.Get(), t1_srv.Get(), t2_srv.Get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                                               nullptr, nullptr, nullptr, mask_view, ao_view, t14_srv.Get(), t15_srv.Get(), t16.Get(), t17.Get()};
      const std::array<ID3D11SamplerState*, 6> samplers = {sampler.Get(), sampler.Get(), sampler.Get(), sampler.Get(), sampler.Get(), sampler.Get()};
      const std::array<ID3D11Buffer*, 9> constants = {b0.Get(), nullptr, nullptr, nullptr, b4.Get(), nullptr, nullptr, nullptr, frame_buffer.Get()};
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
      context->ClearState();
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader(pbr.Get(), nullptr, 0);
      context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
      context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, output_rtv.GetAddressOf(), nullptr);
      context->Draw(3, 0);
      context->ClearState();
      const auto pixel = ReadBack<std::array<uint16_t, 4>>(output.Get())[(static_cast<size_t>(HEIGHT / 2) * WIDTH) + (WIDTH / 2)];
      return std::array<double, 3>{Half(pixel[0]), Half(pixel[1]), Half(pixel[2])};
    };
    const auto uniform = [&](uint8_t red, uint8_t green, bool two_channels) {
      const std::vector<std::array<uint8_t, 2>> texels(16, {red, green});
      const std::vector<uint8_t> single(16, red);
      const auto texture = (two_channels ? MakeTexture(4, 4, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_SHADER_RESOURCE, texels.data(), 8)
                                         : MakeTexture(4, 4, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, single.data(), 4));
      return Srv(texture.Get());
    };
    const auto ao_full = uniform(255, 0, false);
    const auto lit = [&](uint8_t red, uint8_t green) { return shade(uniform(red, green, true).Get(), ao_full.Get()); };
    const auto none = lit(0, 0);
    const auto full = lit(255, 0);
    double affine = 0.;
    for (const uint8_t red : {51, 128, 204}) {
      const auto partial = lit(red, 0);
      for (int channel = 0; channel < 3; ++channel) {
        const double expected = none[channel] + ((red / 255.) * (full[channel] - none[channel]));
        affine = std::max(affine, std::abs(partial[channel] - expected) / std::max(std::abs(full[channel]), 1e-3));
      }
    }
    const auto green = lit(255, 255);
    const double sun_share = (full[1] - none[1]) / std::max(full[1], 1e-6);
    std::printf("PBR 52170167: unshadowed %.4f %.4f %.4f, the sun's share %.3f, affine in the mask's red within %.2e, green %.4f\n", full[0], full[1],
                full[2], sun_share, affine, green[1]);
    CHECK(sun_share > 0.05);
    CHECK(affine < 4e-3);
    CHECK(green == full);
    const auto mask_08 = uniform(204, 0, true);
    const auto ao_04 = uniform(102, 0, false);
    const auto darker = shade(mask_08.Get(), ao_04.Get());
    const auto lighter = shade(mask_08.Get(), ao_full.Get());
    std::printf("AO 0.4 against 1: %.4f against %.4f\n", darker[1], lighter[1]);
    CHECK(darker[1] < lighter[1]);
    // The module's products lit as the products: the mask 0.9 x 0.5, the AO 0.8 x 0.5.
    std::vector<std::array<uint8_t, 2>> mask_bytes(16, {230, 77});
    const auto mask = MakeTexture(4, 4, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, mask_bytes.data(), 8);
    std::vector<uint8_t> ao_bytes(16, 204);
    const auto ao = MakeTexture(4, 4, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, ao_bytes.data(), 4);
    const std::vector<uint8_t> half_open(16, 128);
    const auto half_visibility = MakeTexture(4, 4, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, half_open.data(), 4);
    rays::internal::DrawMultiply(context1.Get(), Rtv(mask.Get()).Get(), Srv(half_visibility.Get()).Get(), false, false);
    rays::internal::DrawMultiply(context1.Get(), Rtv(ao.Get()).Get(), Srv(half_visibility.Get()).Get(), false, false);
    context->ClearState();
    const auto multiplied = shade(Srv(mask.Get()).Get(), Srv(ao.Get()).Get());
    const auto products = shade(uniform(static_cast<uint8_t>(std::lround(230. * 128. / 255.)), 77, true).Get(),
                                uniform(static_cast<uint8_t>(std::lround(204. * 128. / 255.)), 0, false).Get());
    std::printf("multiplied by the module: %.4f, the products: %.4f\n", multiplied[1], products[1]);
    for (int channel = 0; channel < 3; ++channel) CHECK(std::abs(multiplied[channel] - products[channel]) <= 2e-3 * std::max(products[channel], 1e-3));
  }

  // 6. contact_shadows::Draw: a 3 x 8 x 3 m pillar on the ground 64 m in front of the battle camera (unjittered), the
  //    sun from the camera's left (c2 toward it). The ground the CPU finds in the pillar's shadow darkened in the mask's
  //    red (more of it with a thicker Thickness), the ground in the sun kept, the green kept; CONTROL: the sun from the
  //    right leaves that shadow lit.
  {
    // Bend's march, Softness and the 3-pixel clearance stay in pixels (the game's kernels are); the scene (the battle
    // camera, the pillar) is the same in screen fractions; counts x AREA_OVER_BEFORE.
    constexpr UINT SIZE_X = WIDTH;
    constexpr UINT SIZE_Y = HEIGHT;
    constexpr UINT AREA_OVER_BEFORE = (SIZE_X * SIZE_Y) / (480 * 270);  // 64: 3840 x 2160 over the 480 x 270 before
    dlaa::internal::Camera battle;
    std::copy_n(BATTLE.begin(), 16, battle.view.begin());
    std::copy_n(BATTLE.begin() + 16, 16, battle.projection.begin());
    std::copy_n(BATTLE.begin() + 32, 16, battle.view_projection.begin());
    battle.jittered_view_projection = battle.view_projection;
    const Matrix view_projection = Rows(battle.view_projection.data());
    const Matrix inverse = Inverse(view_projection);
    battle.inverse_rows = inverse;
    const Matrix inverse_view = Inverse(Rows(BATTLE.data()));
    const std::array<double, 3> eye = {inverse_view[12], inverse_view[13], inverse_view[14]};
    const std::array<double, 3> forward = {BATTLE[2], BATTLE[6], BATTLE[10]};
    const std::array<double, 3> right = {BATTLE[0], BATTLE[4], BATTLE[8]};
    const double ground = eye[1] - 12.;
    const double reach = 12. / -forward[1];
    const std::array<double, 3> base = {eye[0] + (reach * forward[0]), ground, eye[2] + (reach * forward[2])};
    const std::array<double, 3> box_min = {base[0] - 1.5, ground, base[2] - 1.5};
    const std::array<double, 3> box_max = {base[0] + 1.5, ground + 8., base[2] + 1.5};
    // The nearest positive distance along `direction` from `origin` into the pillar (slabs), or -1.
    const auto box_hit = [&](const std::array<double, 3>& origin, const std::array<double, 3>& direction) {
      double enter = 0.;
      double leave = 1e30;
      for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1e-12) {
          if (origin[axis] < box_min[axis] || origin[axis] > box_max[axis]) return -1.;
          continue;
        }
        double near_t = (box_min[axis] - origin[axis]) / direction[axis];
        double far_t = (box_max[axis] - origin[axis]) / direction[axis];
        if (near_t > far_t) std::swap(near_t, far_t);
        enter = std::max(enter, near_t);
        leave = std::min(leave, far_t);
      }
      return (enter <= leave && leave > 0.) ? enter : -1.;
    };
    std::vector<float> depth(SIZE_X * SIZE_Y, 1.f);
    std::vector<int> kind(SIZE_X * SIZE_Y, 0);  // 0 sky, 1 the pillar, 2 ground in the sun, 3 ground in the shadow
    std::vector<double> caster(SIZE_X * SIZE_Y, -1.);  // the ground's: metres toward the sun to the pillar, -1 none
    std::vector<double> view_depth(SIZE_X * SIZE_Y, 0.);
    const auto sun_from = [](double x, double z) { return std::array<double, 3>{x, 1., z}; };
    const auto normalized = [](std::array<double, 3> v) {
      const double length = std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
      for (double& value : v) value /= length;
      return v;
    };
    const auto toward_sun = normalized(sun_from(-right[0], -right[2]));  // from the camera's left
    for (UINT y = 0; y < SIZE_Y; ++y) {
      for (UINT x = 0; x < SIZE_X; ++x) {
        const size_t at = (static_cast<size_t>(y) * SIZE_X) + x;
        const double ndc_x = (((x + 0.5) / SIZE_X) * 2.) - 1.;
        const double ndc_y = 1. - (((y + 0.5) / SIZE_Y) * 2.);
        auto near_point = Transform({ndc_x, ndc_y, 0., 1.}, inverse);
        auto far_point = Transform({ndc_x, ndc_y, 0.5, 1.}, inverse);
        std::array<double, 3> direction = {};
        for (int k = 0; k < 3; ++k) {
          near_point[k] /= near_point[3];
          far_point[k] /= far_point[3];
          direction[k] = far_point[k] - near_point[k];
        }
        const std::array<double, 3> origin = {near_point[0], near_point[1], near_point[2]};
        const double pillar = box_hit(origin, direction);
        const double plane = (direction[1] < 0.) ? (ground - origin[1]) / direction[1] : -1.;
        double along = -1.;
        if (pillar > 0. && (plane < 0. || pillar <= plane)) {
          along = pillar;
          kind[at] = 1;
        } else if (plane > 0. && plane < 400.) {
          along = plane;
          const std::array<double, 3> point = {origin[0] + (plane * direction[0]), ground, origin[2] + (plane * direction[2])};
          caster[at] = box_hit(point, toward_sun);
          view_depth[at] = (point[0] * BATTLE[2]) + (point[1] * BATTLE[6]) + (point[2] * BATTLE[10]) + BATTLE[14];
          kind[at] = (caster[at] > 0. ? 3 : 2);
        }
        if (along < 0.) continue;
        const auto drawn = Transform({origin[0] + (along * direction[0]), origin[1] + (along * direction[1]), origin[2] + (along * direction[2]), 1.},
                                     view_projection);
        depth[at] = static_cast<float>(drawn[2] / drawn[3]);
      }
    }
    const auto depth_texture = MakeTexture(SIZE_X, SIZE_Y, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), SIZE_X * 4);
    const auto depth_srv = Srv(depth_texture.Get());
    // The red of the mask after the screen-space shadows with the sun toward `sun`.
    const auto shadowed = [&](const std::array<double, 3>& sun) {
      std::array<float, 16> constants = frame_constants;
      for (int axis = 0; axis < 3; ++axis) constants[8 + axis] = static_cast<float>(sun[axis]);
      const auto frame = ConstantBuffer(constants.data(), 64);
      const std::vector<std::array<uint8_t, 2>> mask_bytes(SIZE_X * SIZE_Y, {255, 77});
      const auto mask = MakeTexture(SIZE_X, SIZE_Y, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, mask_bytes.data(), SIZE_X * 2);
      twromeremastered::contact_shadows::internal::Draw(context1.Get(), depth_srv.Get(), battle, frame.Get(), Rtv(mask.Get()).Get(), {SIZE_X, SIZE_Y});
      context->ClearState();
      return ReadBack<std::array<uint8_t, 2>>(mask.Get());
    };
    // Shares of the shadow's and of the sun's ground darker than half (the sun's ground 3 pixels clear of the shadow).
    const auto shares = [&](const std::vector<std::array<uint8_t, 2>>& red) {
      size_t shadow_count = 0;
      size_t shadow_dark = 0;
      size_t sun_count = 0;
      size_t sun_dark = 0;
      bool green_kept = true;
      for (UINT y = 0; y < SIZE_Y; ++y) {
        for (UINT x = 0; x < SIZE_X; ++x) {
          const size_t at = (static_cast<size_t>(y) * SIZE_X) + x;
          green_kept = green_kept && red[at][1] == 77;
          if (kind[at] == 3) {
            ++shadow_count;
            shadow_dark += (red[at][0] < 128) ? 1 : 0;
          } else if (kind[at] == 2) {
            bool clear = true;
            for (int dy = -3; dy <= 3 && clear; ++dy) {
              for (int dx = -3; dx <= 3 && clear; ++dx) {
                const int sx = std::clamp(static_cast<int>(x) + dx, 0, static_cast<int>(SIZE_X) - 1);
                const int sy = std::clamp(static_cast<int>(y) + dy, 0, static_cast<int>(SIZE_Y) - 1);
                clear = kind[(static_cast<size_t>(sy) * SIZE_X) + sx] != 3 && kind[(static_cast<size_t>(sy) * SIZE_X) + sx] != 1;
              }
            }
            if (clear) {
              ++sun_count;
              sun_dark += (red[at][0] < 128) ? 1 : 0;
            }
          }
        }
      }
      return std::tuple{shadow_count, static_cast<double>(shadow_dark) / std::max<size_t>(shadow_count, 1),
                        static_cast<double>(sun_dark) / std::max<size_t>(sun_count, 1), green_kept};
    };
    // Bend takes each pixel as thin (Thickness x its distance, ~0.3 m here at the default): where the CPU's shadow ray
    // passes deep behind the pillar's front face it stays lit, so the default covers part of the shadow, a thicker row more.
    twromeremastered::contact_shadows::rows = {.enabled = 1.f};
    const auto hard = shadowed(toward_sun);
    // Into a mask of half the size (Shadow Resolution Low and Medium): each texel the full mask's at (2x + 1, 2y + 1).
    {
      std::array<float, 16> constants = frame_constants;
      for (int axis = 0; axis < 3; ++axis) constants[8 + axis] = static_cast<float>(toward_sun[axis]);
      const auto frame = ConstantBuffer(constants.data(), 64);
      constexpr UINT HALF_X = SIZE_X / 2;
      constexpr UINT HALF_Y = SIZE_Y / 2;
      const std::vector<std::array<uint8_t, 2>> mask_bytes(static_cast<size_t>(HALF_X) * HALF_Y, {255, 77});
      const auto mask = MakeTexture(HALF_X, HALF_Y, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, mask_bytes.data(), HALF_X * 2);
      twromeremastered::contact_shadows::internal::Draw(context1.Get(), depth_srv.Get(), battle, frame.Get(), Rtv(mask.Get()).Get(), {SIZE_X, SIZE_Y});
      context->ClearState();
      const auto half = ReadBack<std::array<uint8_t, 2>>(mask.Get());
      size_t same = 0;
      size_t dark = 0;
      for (UINT y = 0; y < HALF_Y; ++y) {
        for (UINT x = 0; x < HALF_X; ++x) {
          const auto& texel = half[(static_cast<size_t>(y) * HALF_X) + x];
          same += (texel == hard[(((static_cast<size_t>(y) * 2) + 1) * SIZE_X) + (static_cast<size_t>(x) * 2) + 1]) ? 1 : 0;
          dark += (texel[0] < 128) ? 1 : 0;
        }
      }
      std::printf("contact shadows in a half-size mask: %zu of %zu texels the full mask's, %zu dark\n", same, half.size(), dark);
      CHECK(same == half.size());
      CHECK(dark > 0);
    }
    const auto [shadow_pixels, shadow_dark, sun_dark, green_kept] = shares(hard);
    const auto [control_pixels, control_dark, control_sun_dark, control_green] = shares(shadowed(normalized(sun_from(right[0], right[2]))));
    twromeremastered::contact_shadows::rows.thickness = 0.05f;
    const auto [thick_pixels, thick_dark, thick_sun_dark, thick_green] = shares(shadowed(toward_sun));
    // Softness 2 px (sss_blur): more pixels between lit and shadowed, the shadow's dark share and the sun's ground kept.
    twromeremastered::contact_shadows::rows = {.enabled = 1.f, .softness = 2.f};
    const auto soft = shadowed(toward_sun);
    const auto [soft_pixels, soft_dark, soft_sun_dark, soft_green] = shares(soft);
    twromeremastered::contact_shadows::rows = {};
    const auto partial = [](const std::vector<std::array<uint8_t, 2>>& red) {
      return std::ranges::count_if(red, [](const std::array<uint8_t, 2>& texel) { return texel[0] > 25 && texel[0] < 230; });
    };
    std::printf("contact shadows: %zu shadow pixels, %.3f of them dark (Thickness 0.05: %.3f; Softness 2: %.3f), %.3f of the sun's ground dark "
                "(%.3f; %.3f), green kept %d; partial pixels %td, Softness 2: %td; CONTROL sun from the right: %.3f of them dark\n",
                shadow_pixels, shadow_dark, thick_dark, soft_dark, sun_dark, thick_sun_dark, soft_sun_dark, green_kept ? 1 : 0, partial(hard),
                partial(soft), control_dark);
    CHECK(shadow_pixels > 50 * AREA_OVER_BEFORE);
    CHECK(shadow_dark > 0.3);
    CHECK(thick_dark > shadow_dark + 0.1);
    CHECK(sun_dark < 0.02 && thick_sun_dark < 0.05 && soft_sun_dark < 0.02);
    CHECK(green_kept && control_green && thick_green && soft_green);
    CHECK(control_dark < 0.05);
    CHECK(partial(soft) > partial(hard));
    CHECK(std::abs(soft_dark - shadow_dark) < 0.15);

    // Length on screen below 100% Resolution Scale: Length 60 with the scene drawn at a third (the depth of every third
    // pixel's centre, 3n + 1) and shown at the full size shadows the same share of the shadow's ground as at 100% (within
    // 0.05), plain and with Softer Away from the Caster; CONTROL: the shown size not given (60 of the render's pixels, 180
    // on screen): at least 0.1 more.
    {
      constexpr UINT LOW_X = SIZE_X / 3;
      constexpr UINT LOW_Y = SIZE_Y / 3;
      std::vector<float> low_depth(static_cast<size_t>(LOW_X) * LOW_Y);
      const auto full_at = [](UINT x, UINT y) { return (((static_cast<size_t>(y) * 3) + 1) * SIZE_X) + (static_cast<size_t>(x) * 3) + 1; };
      for (UINT y = 0; y < LOW_Y; ++y) {
        for (UINT x = 0; x < LOW_X; ++x) low_depth[(static_cast<size_t>(y) * LOW_X) + x] = depth[full_at(x, y)];
      }
      const auto low_texture = MakeTexture(LOW_X, LOW_Y, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, low_depth.data(), LOW_X * 4);
      const auto low_srv = Srv(low_texture.Get());
      std::array<float, 16> constants = frame_constants;
      for (int axis = 0; axis < 3; ++axis) constants[8 + axis] = static_cast<float>(toward_sun[axis]);
      const auto low_frame = ConstantBuffer(constants.data(), 64);
      const auto low_dark = [&](const std::array<UINT, 2>& screen) {
        const std::vector<std::array<uint8_t, 2>> mask_bytes(static_cast<size_t>(LOW_X) * LOW_Y, {255, 77});
        const auto mask = MakeTexture(LOW_X, LOW_Y, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                                      mask_bytes.data(), LOW_X * 2);
        twromeremastered::contact_shadows::internal::Draw(context1.Get(), low_srv.Get(), battle, low_frame.Get(), Rtv(mask.Get()).Get(), screen);
        context->ClearState();
        const auto red = ReadBack<std::array<uint8_t, 2>>(mask.Get());
        size_t count = 0;
        size_t dark = 0;
        for (UINT y = 0; y < LOW_Y; ++y) {
          for (UINT x = 0; x < LOW_X; ++x) {
            if (kind[full_at(x, y)] != 3) continue;
            ++count;
            dark += (red[(static_cast<size_t>(y) * LOW_X) + x][0] < 128) ? 1 : 0;
          }
        }
        return static_cast<double>(dark) / static_cast<double>(std::max<size_t>(count, 1));
      };
      for (const float distance_softness : {0.f, 0.5f}) {
        twromeremastered::contact_shadows::rows = {.enabled = 1.f, .length = 0.f, .distance_softness = distance_softness};
        const double at_full = std::get<1>(shares(shadowed(toward_sun)));
        const double at_third = low_dark({SIZE_X, SIZE_Y});
        const double control = low_dark({LOW_X, LOW_Y});
        std::printf("contact shadows, Length 60, softer %.1f: %.3f of the shadow dark at 100%%, %.3f drawn at a third; CONTROL without the shown size %.3f\n",
                    distance_softness, at_full, at_third, control);
        CHECK(std::abs(at_third - at_full) < 0.05);
        CHECK(control > at_full + 0.1);
      }
      twromeremastered::contact_shadows::rows = {};
    }

    // Bend's edge test below 100% (Edge Threshold): a deck 2 m below the eye (3 x 1 x 40 m, 52 to 104 rows under the
    // horizon) on a floor 3 m below it changes its depth by 1.0 to 1.9% a row at 100%, twice that drawn at a half: under the
    // threshold (2%) at 100% and, by the render's share, at a half. With Ignore Edge Pixels an edge casts nothing: the
    // deck's shadow stays as dark at a half as at 100% (within 0.1); CONTROL: the threshold not by the share: at least 0.2
    // less. The sun low at the camera's left (the shadow reaches past what the deck hides of it), the march thick enough to see
    // the whole deck; the floor past 60 m, whose rays meet the deck's top (nearer, its front: no edges there).
    {
      const double level = std::hypot(forward[0], forward[2]);
      const auto toward_low_sun = normalized({-right[0], 0.15, -right[2]});
      // A ray in the deck's frame: right, up from the floor, ahead.
      const auto turned = [&](const std::array<double, 3>& v) {
        return std::array<double, 3>{(v[0] * right[0]) + (v[2] * right[2]), v[1], ((v[0] * forward[0]) + (v[2] * forward[2])) / level};
      };
      const auto deck_hit = [](const std::array<double, 3>& origin, const std::array<double, 3>& direction) {
        constexpr std::array<double, 3> DECK_MIN = {2., 0., 40.};
        constexpr std::array<double, 3> DECK_MAX = {5., 1., 80.};
        double enter = 0.;
        double leave = 1e30;
        for (int axis = 0; axis < 3; ++axis) {
          const double inverse_direction = 1. / (direction[axis] != 0. ? direction[axis] : 1e-12);
          const double first = (DECK_MIN[axis] - origin[axis]) * inverse_direction;
          const double second = (DECK_MAX[axis] - origin[axis]) * inverse_direction;
          enter = std::max(enter, std::min(first, second));
          leave = std::min(leave, std::max(first, second));
        }
        return (enter <= leave && leave > 0.) ? enter : -1.;
      };
      std::array<float, 16> constants = frame_constants;
      for (int axis = 0; axis < 3; ++axis) constants[8 + axis] = static_cast<float>(toward_low_sun[axis]);
      const auto low_frame = ConstantBuffer(constants.data(), 64);
      const auto low_sun = turned(toward_low_sun);
      // The share of the deck's shadow on the floor that the march darkens, the scene drawn at 1 / `scale`.
      const auto deck_dark = [&](UINT scale, float threshold) {
        const UINT width = SIZE_X / scale;
        const UINT height = SIZE_Y / scale;
        std::vector<float> deck_depth(static_cast<size_t>(width) * height, 1.f);
        std::vector<uint8_t> shadow(deck_depth.size(), 0);
        for (UINT y = 0; y < height; ++y) {
          for (UINT x = 0; x < width; ++x) {
            const size_t at = (static_cast<size_t>(y) * width) + x;
            auto far_point = Transform({(((x + 0.5) / width) * 2.) - 1., 1. - (((y + 0.5) / height) * 2.), 0.5, 1.}, inverse);
            for (int k = 0; k < 3; ++k) far_point[k] = (far_point[k] / far_point[3]) - eye[k];
            const std::array<double, 3> ray = {far_point[0], far_point[1], far_point[2]};
            const auto direction = turned(ray);
            const double deck = deck_hit({0., 3., 0.}, direction);
            const double floor = (direction[1] < 0. ? -3. / direction[1] : -1.);
            const double along = (deck > 0. && (floor < 0. || deck < floor) ? deck : floor);
            if (along <= 0. || along * direction[2] > 400.) continue;
            const auto drawn = Transform({eye[0] + (along * ray[0]), eye[1] + (along * ray[1]), eye[2] + (along * ray[2]), 1.}, view_projection);
            deck_depth[at] = static_cast<float>(drawn[2] / drawn[3]);
            shadow[at] = (along == floor && along * direction[2] > 60. && deck_hit({along * direction[0], 0., along * direction[2]}, low_sun) > 0.) ? 1 : 0;
          }
        }
        const auto deck_texture = MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, deck_depth.data(), width * 4);
        const std::vector<std::array<uint8_t, 2>> mask_bytes(deck_depth.size(), {255, 77});
        const auto mask = MakeTexture(width, height, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, mask_bytes.data(), width * 2);
        twromeremastered::contact_shadows::rows = {.enabled = 1.f, .thickness = 0.4f, .edge_threshold = threshold, .ignore_edges = 1.f};
        twromeremastered::contact_shadows::internal::Draw(context1.Get(), Srv(deck_texture.Get()).Get(), battle, low_frame.Get(), Rtv(mask.Get()).Get(), {SIZE_X, SIZE_Y});
        context->ClearState();
        twromeremastered::contact_shadows::rows = {};
        const auto red = ReadBack<std::array<uint8_t, 2>>(mask.Get());
        size_t count = 0;
        size_t dark = 0;
        for (size_t at = 0; at < red.size(); ++at) {
          count += shadow[at];
          dark += (shadow[at] != 0 && red[at][0] < 128) ? 1 : 0;
        }
        CHECK(count > 500);
        return static_cast<double>(dark) / static_cast<double>(std::max<size_t>(count, 1));
      };
      const double at_full = deck_dark(1, 0.02f);
      const double at_half = deck_dark(2, 0.02f);
      const double control = deck_dark(2, 0.01f);  // x 2 by the share: what 0.02 was without it
      std::printf("contact shadows' edge test: %.3f of the deck's shadow dark at 100%%, %.3f drawn at a half; CONTROL the threshold not by the share %.3f\n",
                  at_full, at_half, control);
      CHECK(at_full > 0.3);
      CHECK(std::abs(at_half - at_full) < 0.1);
      CHECK(control < at_full - 0.2);
    }

    // Softer Away from the Caster at the row's most (2 degrees): the penumbra (R16F) of the shadow's pixels against the CPU's
    // caster distance x tan(1 degree) x half the height x the projection's y scale / the view depth (the penumbra's cap
    // left out), as their median ratio, and its mean within 3 m of the pillar and past 7 m.
    namespace bend = twromeremastered::contact_shadows;
    const double soft_cap = 32. * SIZE_Y / 2160.;
    const auto penumbra = [&](double disk) {
      ComPtr<ID3D11Resource> resource;
      bend::internal::state.objects.penumbra_srv->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(resource.As(&texture)));
      const auto radii = ReadBack<uint16_t>(texture.Get());
      const double scale = std::tan(disk * 3.14159265358979 / 360.) * 0.5 * SIZE_Y * BATTLE[16 + 5];
      std::vector<double> ratios;
      std::array<double, 2> sums = {};
      std::array<int, 2> counts = {};
      for (size_t at = 0; at < radii.size(); ++at) {
        const double expected = caster[at] * scale / view_depth[at];
        const float radius = Half(radii[at]);
        if (kind[at] != 3 || radius <= 0.f || expected >= soft_cap) continue;
        ratios.push_back(radius / expected);
        if (caster[at] < 3. || caster[at] > 7.) {
          sums[caster[at] < 3. ? 0 : 1] += radius;
          ++counts[caster[at] < 3. ? 0 : 1];
        }
      }
      std::ranges::nth_element(ratios, ratios.begin() + static_cast<ptrdiff_t>(ratios.size() / 2));
      return std::tuple{ratios.size(), ratios.empty() ? 0. : ratios[ratios.size() / 2], sums[0] / std::max(counts[0], 1), sums[1] / std::max(counts[1], 1)};
    };
    bend::rows = {.enabled = 1.f, .distance_softness = 2.f};
    const auto softer = shadowed(toward_sun);
    const auto [softer_count, softer_median, softer_near, softer_far] = penumbra(2.);
    const auto [softer_pixels, softer_dark, softer_sun_dark, softer_green] = shares(softer);
    // CONTROL: the camera without its inverse (Camera::inverse_rows zero): the view positions, so the penumbra, wrong.
    battle.inverse_rows = {};
    shadowed(toward_sun);
    const auto [control_count, control_median, control_near, control_far] = penumbra(2.);
    battle.inverse_rows = inverse;
    // A 20 degree disk (past the row's 2): sss_soft widens the shadow.
    bend::rows.distance_softness = 20.f;
    const auto wide = shadowed(toward_sun);
    const auto [wide_pixels, wide_dark, wide_sun_dark, wide_green] = shares(wide);
    std::printf("Softer Away from the Caster 2 degrees: %zu shadow pixels with a penumbra, median %.3f of the reference, mean %.2f px within 3 m "
                "of the pillar, %.2f px past 7 m; %.3f dark, %.3f of the sun's ground; CONTROL without the inverse projection: %zu, median "
                "%.3f, %.2f / %.2f px. 20 degrees: partial pixels %td (hard %td), %.3f dark\n",
                softer_count, softer_median, softer_near, softer_far, softer_dark, softer_sun_dark, control_count, control_median, control_near,
                control_far, partial(wide), partial(hard), wide_dark);
    CHECK(softer_count > 30 * AREA_OVER_BEFORE && softer_median > 0.75 && softer_median < 1.25);
    CHECK(softer_far > 1.5 * softer_near);
    CHECK(std::abs(softer_dark - shadow_dark) < 0.15 && softer_sun_dark < 0.02 && softer_green);
    CHECK(!(control_median > 0.75 && control_median < 1.25 && control_far > 1.5 * control_near));
    CHECK(partial(wide) > partial(hard) && std::abs(wide_dark - shadow_dark) < 0.2 && wide_sun_dark < 0.05 && wide_green);

    // The Debug View over a tone mapper output of the mask's size, in the frame the march ran in (battle.frame).
    const auto output = MakeTexture(SIZE_X, SIZE_Y, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    battle.frame = 41;
    bend::rows = {.enabled = 1.f, .debug_view = 1.f};
    const auto kept = shadowed(toward_sun);
    const bool debug_drawn = bend::internal::DrawDebug(context1.Get(), output.Get(), 41);
    const bool debug_again = bend::internal::DrawDebug(context1.Get(), output.Get(), 41);
    const auto picture = ReadBack<std::array<uint16_t, 4>>(output.Get());
    double debug_worst = 0.;
    const auto red_count = [](const std::vector<std::array<uint16_t, 4>>& texels) {
      return std::ranges::count_if(texels, [](const std::array<uint16_t, 4>& texel) { return Half(texel[0]) > Half(texel[1]) + 0.05f; });
    };
    for (size_t at = 0; at < picture.size(); ++at) {
      for (int channel = 0; channel < 3; ++channel) {
        debug_worst = std::max(debug_worst, std::abs(static_cast<double>(Half(picture[at][channel])) - (0.8 * kept[at][0] / 255.)));
      }
    }
    battle.frame = 42;
    bend::rows.debug_view = 2.f;
    shadowed(toward_sun);
    const bool edge_drawn = bend::internal::DrawDebug(context1.Get(), output.Get(), 42);
    const auto edge_picture = ReadBack<std::array<uint16_t, 4>>(output.Get());
    // CONTROL: frame 43, the march not run in it.
    const bool control_drawn = bend::internal::DrawDebug(context1.Get(), output.Get(), 43);
    const bool control_kept = ReadBack<std::array<uint16_t, 4>>(output.Get()) == edge_picture;
    bend::rows = {};
    battle.frame = 0;
    std::printf("Debug View: drawn %d (again %d), worst %.4f off 0.8 x the mask's light, red pixels %td; Screen Edge: drawn %d, red pixels %td; "
                "CONTROL a frame without the march: drawn %d, output kept %d\n",
                debug_drawn ? 1 : 0, debug_again ? 1 : 0, debug_worst, red_count(picture), edge_drawn ? 1 : 0, red_count(edge_picture),
                control_drawn ? 1 : 0, control_kept ? 1 : 0);
    CHECK(debug_drawn && !debug_again && debug_worst < 2e-3 && red_count(picture) == 0);
    CHECK(edge_drawn && red_count(edge_picture) > 1000 * AREA_OVER_BEFORE);
    CHECK(!control_drawn && control_kept);
  }

  // 7. DLSS below 100% with the rays (rt_core's Host::depth_at_render_size): the kept depth's size is the rays' render
  //    size; a prepass draw into the render-size depth (2560 x 1440, the bridge DLSS's 3840 x 2160: DLSS Quality at 4K) is
  //    the main view's (Capture marks it) with Rome's host; CONTROL: that host without the field (the bridge's size,
  //    today's rule), a depth of another size. DrawMultiply reads the visibility's top-left corner (the traced render)
  //    texel for texel.
  {
    constexpr UINT RENDER_WIDTH = WIDTH * 2 / 3;
    constexpr UINT RENDER_HEIGHT = HEIGHT * 2 / 3;
    constexpr UINT BRIDGE_WIDTH = WIDTH;
    constexpr UINT BRIDGE_HEIGHT = HEIGHT;
    const auto render_depth = MakeTexture(RENDER_WIDTH, RENDER_HEIGHT, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    ComPtr<ID3D11DepthStencilView> render_dsv;
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(render_depth.Get(), &d32, render_dsv.GetAddressOf())));
    const auto render_depth_srv = Srv(render_depth.Get(), DXGI_FORMAT_R32_FLOAT);
    dlaa::rays = true;
    context->PSSetShaderResources(1, 1, render_depth_srv.GetAddressOf());
    dlaa::KeepDepth(&command_list, false, 1);
    context->ClearState();
    const std::array<UINT, 2> scene_size = dlaa::SceneSize();
    CHECK(scene_size[0] == RENDER_WIDTH && scene_size[1] == RENDER_HEIGHT);
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto& runtime = twattila::rt_scene::internal::runtime;
    const auto kept_bridge = std::tuple{bridge.width, bridge.height, bridge.ray_tracing};
    bridge.width = BRIDGE_WIDTH;
    bridge.height = BRIDGE_HEIGHT;
    bridge.input_width = BRIDGE_WIDTH;
    bridge.input_height = BRIDGE_HEIGHT;
    bridge.ray_tracing = true;
    {
      // Full (the frame's dynamic room): Capture returns right after the main view's mark.
      const std::unique_lock lock(runtime.mutex);
      runtime.settings.sun_shadows = true;
      runtime.dynamic_vertices = twattila::rt_scene::internal::MAX_DYNAMIC_VERTICES;
      runtime.frame = 100;
    }
    const auto other_depth = MakeTexture(RENDER_WIDTH + 8, RENDER_HEIGHT, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    ComPtr<ID3D11DepthStencilView> other_dsv;
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(other_depth.Get(), &d32, other_dsv.GetAddressOf())));
    // Whether a prepass draw (3 vertices, a dynamic scene shader) into `dsv` marked this frame's main view with `host`.
    const auto main_view = [&](const twattila::rt_scene::Host& host, ID3D11DepthStencilView* dsv) {
      twattila::rt_scene::internal::host = host;
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.main_view_frame = 0;
      }
      context->OMSetRenderTargets(0, nullptr, dsv);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const twattila::rt_scene::SceneShader shader = {.hash = 0x9594545F, .dynamic = true};
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &command_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
      twattila::rt_scene::internal::Capture(command, shader);
      context->ClearState();
      const std::unique_lock lock(runtime.mutex);
      return runtime.main_view_frame == runtime.frame;
    };
    twattila::rt_scene::Host today = rays::HOST;
    today.depth_at_render_size = false;
    const bool render_sized = main_view(rays::HOST, render_dsv.Get());
    const bool today_rule = main_view(today, render_dsv.Get());
    const bool other_size = main_view(rays::HOST, other_dsv.Get());

    // 8. One mesh drawn twice with other object matrices at VS b7 (outside rt_core's key: its slots 1-4, textures, buffers,
    //    ranges): the second draw, its key captured this frame, goes on to the main view's mark with every_draw (Rome's
    //    SceneDraw sets it); CONTROL without: dropped before it. The key as Capture makes it for a draw with nothing bound.
    const auto empty_draw_key = [](uint32_t hash) {
      uint64_t key = 14695981039346656037ull;
      const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
      for (const uint64_t value : {uint64_t{hash}, uint64_t{3}, uint64_t{1}, uint64_t{0}, uint64_t{0}}) mix(value);
      // Constant buffers and their first constants, textures, vertex buffers with strides and offsets; the index buffer,
      // its format and offset, the mask: none bound, all 0.
      for (int value = 0; value < (4 * 2) + 4 + (4 * 2) + 3; ++value) mix(0);
      return key;
    };
    std::array<float, 16> object_matrix = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
    const auto drawn_again = [&](bool every_draw) {
      object_matrix[12] += 25.f;  // the next object, 25 m on
      const auto object_constants = ConstantBuffer(object_matrix.data(), 64);
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.captured_keys.insert(empty_draw_key(0x77472F17));
        runtime.main_view_frame = 0;
      }
      twattila::rt_scene::internal::host = rays::HOST;
      context->OMSetRenderTargets(0, nullptr, render_dsv.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetConstantBuffers(7, 1, object_constants.GetAddressOf());
      const twattila::rt_scene::SceneShader shader = {.hash = 0x77472F17, .dynamic = true, .every_draw = every_draw};
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &command_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
      twattila::rt_scene::internal::Capture(command, shader);
      context->ClearState();
      const std::unique_lock lock(runtime.mutex);
      runtime.captured_keys.clear();
      return runtime.main_view_frame == runtime.frame;
    };
    const bool every_draw_on = drawn_again(true);
    const bool every_draw_off = drawn_again(false);
    std::printf("one mesh, another object matrix, its key captured this frame: every_draw %d; CONTROL without %d\n", every_draw_on ? 1 : 0,
                every_draw_off ? 1 : 0);
    CHECK(every_draw_on);
    CHECK(!every_draw_off);  // CONTROL: one capture a key a frame (the dropped BasicLit instances)

    // The bridge at the render size (100%): today's rule takes it too.
    bridge.width = RENDER_WIDTH;
    bridge.height = RENDER_HEIGHT;
    bridge.input_width = RENDER_WIDTH;
    bridge.input_height = RENDER_HEIGHT;
    const bool today_full = main_view(today, render_dsv.Get());
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.settings.sun_shadows = false;
      runtime.dynamic_vertices = 0;
    }
    twattila::rt_scene::internal::host = {};
    std::tie(bridge.width, bridge.height, bridge.ray_tracing) = kept_bridge;

    // The traced visibility in a bridge-size texture: 128 in the render's corner, 0 past it; the render-size mask's red 200.
    std::vector<uint8_t> traced(BRIDGE_WIDTH * BRIDGE_HEIGHT, 0);
    for (UINT y = 0; y < RENDER_HEIGHT; ++y) std::fill_n(traced.begin() + (static_cast<size_t>(y) * BRIDGE_WIDTH), RENDER_WIDTH, uint8_t{128});
    const auto traced_texture = MakeTexture(BRIDGE_WIDTH, BRIDGE_HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, traced.data(), BRIDGE_WIDTH);
    const std::vector<std::array<uint8_t, 2>> corner_bytes(RENDER_WIDTH * RENDER_HEIGHT, {200, 77});
    const auto corner_mask = MakeTexture(RENDER_WIDTH, RENDER_HEIGHT, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, corner_bytes.data(),
                                         RENDER_WIDTH * 2);
    rays::internal::DrawMultiply(context1.Get(), Rtv(corner_mask.Get()).Get(), Srv(traced_texture.Get()).Get(), false, false);
    context->ClearState();
    const auto multiplied = ReadBack<std::array<uint8_t, 2>>(corner_mask.Get());
    const bool corner_read = std::ranges::all_of(multiplied, [](const std::array<uint8_t, 2>& texel) {
      return std::abs(static_cast<int>(texel[0]) - 100) <= 1 && texel[1] == 77;
    });
    std::printf("render-size depth (DLSS below 100%%) with the rays: kept size %ux%u; main view %d (today's rule %d, another size %d, "
                "today's rule at 100%% %d); visibility's corner multiplied texel for texel %d\n",
                scene_size[0], scene_size[1], render_sized ? 1 : 0, today_rule ? 1 : 0, other_size ? 1 : 0, today_full ? 1 : 0, corner_read ? 1 : 0);
    CHECK(render_sized);
    CHECK(!today_rule);   // CONTROL: without the field the render-size depth is no main view below 100%
    CHECK(!other_size);   // CONTROL: a depth of another size
    CHECK(today_full);    // today's rule unchanged at the bridge's size
    CHECK(corner_read);
    dlaa::rays = false;
  }

  // 9. Unprojection 1-5 km out with the jittered battle camera (near 1 m, far 25 km), each pixel's surface at 1 + 4 x its
  //    index / the count km. Positions (rt_positions_double through WritePositions) against the depth as stored,
  //    unprojected in doubles: within 1 cm; CONTROL rt_core's rt_positions (floats, the inverse's w row): metres. Captures
  //    (the clip positions a vertex shader's floats give, rt_vertices with RT_VERTICES_RELATIVE and RelativeInverse)
  //    against their world points: within 1 cm; CONTROL rt_vertices as the other games build it: metres.
  {
    const Matrix jittered = Rows(camera.jittered_view_projection.data());
    const Matrix inverse_jittered = Inverse(jittered);
    const size_t count = static_cast<size_t>(WIDTH) * HEIGHT;
    std::vector<float> depth(count);
    std::vector<std::array<double, 3>> stored(count);   // the stored depth unprojected in doubles
    std::vector<std::array<float, 4>> points(count);    // the world points as a vertex shader gets them
    std::vector<std::array<float, 4>> clips(count);     // and its clip positions (float multiply-adds)
    for (size_t at = 0; at < count; ++at) {
      const float ndc_x = ((static_cast<float>(at % WIDTH) + 0.5f) / static_cast<float>(WIDTH) * 2.f) - 1.f;
      const float ndc_y = 1.f - ((static_cast<float>(at / WIDTH) + 0.5f) / static_cast<float>(HEIGHT) * 2.f);
      auto near_point = Transform({ndc_x, ndc_y, 0., 1.}, inverse_jittered);
      auto far_point = Transform({ndc_x, ndc_y, 0.5, 1.}, inverse_jittered);
      std::array<double, 3> direction = {};
      double length = 0.;
      for (int k = 0; k < 3; ++k) {
        near_point[k] /= near_point[3];
        far_point[k] /= far_point[3];
        direction[k] = far_point[k] - near_point[k];
        length += direction[k] * direction[k];
      }
      const double distance = 1000. + (4000. * static_cast<double>(at) / static_cast<double>(count - 1));
      for (int k = 0; k < 3; ++k) points[at][k] = static_cast<float>(camera.position[k] + (direction[k] / std::sqrt(length) * distance));
      points[at][3] = 1.f;
      const auto drawn = Transform({points[at][0], points[at][1], points[at][2], 1.}, jittered);
      depth[at] = static_cast<float>(drawn[2] / drawn[3]);
      const auto unprojected = Transform({ndc_x, ndc_y, depth[at], 1.}, inverse_jittered);
      for (int k = 0; k < 3; ++k) stored[at][k] = unprojected[k] / unprojected[3];
      for (int column = 0; column < 4; ++column) {
        float sum = 0.f;
        for (int k = 0; k < 4; ++k) sum += points[at][k] * camera.jittered_view_projection[(k * 4) + column];
        clips[at][column] = sum;
      }
    }
    const auto worst = [](const std::vector<std::array<float, 4>>& got, auto expected) {
      double error = 0.;
      for (size_t at = 0; at < got.size(); ++at) {
        for (int k = 0; k < 3; ++k) error = std::max(error, std::abs(static_cast<double>(got[at][k]) - expected(at, k)));
      }
      return error;
    };
    // Positions.
    const auto depth_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), WIDTH * 4);
    const auto positions = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    const auto sun = MakeTexture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> positions_uav;
    ComPtr<ID3D11UnorderedAccessView> sun_uav;
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(positions.Get(), nullptr, positions_uav.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(sun.Get(), nullptr, sun_uav.GetAddressOf())));
    const auto depth_srv = Srv(depth_texture.Get());
    REQUIRE(rays::internal::MakeObjects(device.Get()));
    const bool written = rays::internal::WritePositions(context1.Get(), depth_srv.Get(), camera, positions_uav.Get(), sun_uav.Get(), {WIDTH, HEIGHT});
    context->ClearState();
    const auto stored_at = [&](size_t at, int k) { return stored[at][k]; };
    const double precise_positions = worst(ReadBack<std::array<float, 4>>(positions.Get()), stored_at);
    const auto sun_texels = ReadBack<std::array<float, 4>>(sun.Get());
    ComPtr<ID3D11ComputeShader> float_positions;
    REQUIRE(SUCCEEDED(device->CreateComputeShader(__rt_positions.data(), __rt_positions.size(), nullptr, float_positions.GetAddressOf())));
    struct FloatPositions {
      std::array<float, 16> inverse_view_projection;
      std::array<float, 4> camera;
      std::array<uint32_t, 4> size;
    };
    const FloatPositions float_constants = {.inverse_view_projection = dlaa::internal::Transposed(camera.inverse_view_projection),
                                            .camera = {camera.position[0], camera.position[1], camera.position[2], 1.f},
                                            .size = {WIDTH, HEIGHT, 0, 0}};
    const auto float_buffer = ConstantBuffer(&float_constants, sizeof(float_constants));
    const std::array<ID3D11UnorderedAccessView*, 2> outputs = {positions_uav.Get(), sun_uav.Get()};
    context->CSSetShader(float_positions.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, float_buffer.GetAddressOf());
    context->CSSetShaderResources(0, 1, depth_srv.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
    context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    context->ClearState();
    const double float_positions_error = worst(ReadBack<std::array<float, 4>>(positions.Get()), stored_at);
    double quantised = 0.;  // the depth's own step: the stored depth's point against the surface's
    for (size_t at = 0; at < count; ++at) {
      for (int k = 0; k < 3; ++k) quantised = std::max(quantised, std::abs(stored[at][k] - static_cast<double>(points[at][k])));
    }

    // Captures.
    const auto make_buffer = [&](const void* data, UINT bytes, DXGI_FORMAT format, UINT elements) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
      view_desc.Buffer.NumElements = elements;
      ComPtr<ID3D11ShaderResourceView> view;
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), &view_desc, view.GetAddressOf())));
      return view;
    };
    const auto captured = make_buffer(clips.data(), static_cast<UINT>(count * 16), DXGI_FORMAT_R32G32B32A32_FLOAT, static_cast<UINT>(count));
    const std::vector<std::array<float, 2>> uvs(count, {0.f, 0.f});
    const auto captured_uv = make_buffer(uvs.data(), static_cast<UINT>(count * 8), DXGI_FORMAT_R32G32_FLOAT, static_cast<UINT>(count));
    const auto vertices = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> vertices_uav;
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(vertices.Get(), nullptr, vertices_uav.GetAddressOf())));
    struct VertexConstants {
      std::array<uint32_t, 4> counts;
      std::array<float, 16> inverse;
    };
    const auto unproject = [&](ID3D11ComputeShader* shader, const std::array<float, 16>& inverse) {
      const VertexConstants constants = {.counts = {static_cast<uint32_t>(count), WIDTH, 1u, 0u}, .inverse = inverse};
      const auto buffer = ConstantBuffer(&constants, sizeof(constants));
      const std::array<ID3D11ShaderResourceView*, 2> inputs = {captured.Get(), captured_uv.Get()};
      context->CSSetShader(shader, nullptr, 0);
      context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
      context->CSSetShaderResources(0, 2, inputs.data());
      context->CSSetUnorderedAccessViews(0, 1, vertices_uav.GetAddressOf(), nullptr);
      context->Dispatch(static_cast<UINT>((count + 255) / 256), 1, 1);
      context->ClearState();
      return worst(ReadBack<std::array<float, 4>>(vertices.Get()), [&](size_t at, int k) { return static_cast<double>(points[at][k]); });
    };
    ComPtr<ID3D11ComputeShader> relative_vertices;
    REQUIRE(SUCCEEDED(device->CreateComputeShader(__rt_vertices.data(), __rt_vertices.size(), nullptr, relative_vertices.GetAddressOf())));
    const double relative_error = unproject(relative_vertices.Get(), rays::internal::RelativeInverse(camera));
    // CONTROL: rt_vertices without RT_VERTICES_RELATIVE (the other games' build), from this tree's source.
    const std::wstring source = (std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src/games/twattila/rt_vertices.cs_5_0.hlsl").wstring();
    ComPtr<ID3DBlob> plain_code;
    REQUIRE(SUCCEEDED(D3DCompileFromFile(source.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", 0, 0, plain_code.GetAddressOf(), nullptr)));
    ComPtr<ID3D11ComputeShader> plain_vertices;
    REQUIRE(SUCCEEDED(device->CreateComputeShader(plain_code->GetBufferPointer(), plain_code->GetBufferSize(), nullptr, plain_vertices.GetAddressOf())));
    const double plain_error = unproject(plain_vertices.Get(), dlaa::internal::Transposed(camera.inverse_view_projection));

    std::printf("1-5 km: positions in doubles %.4f m off the stored depth's points (CONTROL floats %.3f m; the depth's own step %.3f m); "
                "captures relative %.4f m off their points (CONTROL the inverse %.3f m); sun texel 1 %.2f %.2f %.2f\n",
                precise_positions, float_positions_error, quantised, relative_error, plain_error, sun_texels[1][0], sun_texels[1][1], sun_texels[1][2]);
    CHECK(written);
    CHECK(precise_positions < 0.01);
    CHECK(float_positions_error > 0.1);  // CONTROL
    CHECK(relative_error < 0.01);
    CHECK(plain_error > 0.1);  // CONTROL
    CHECK(sun_texels[1][0] == camera.position[0] && sun_texels[1][1] == camera.position[1] && sun_texels[1][2] == camera.position[2]);
  }

  // With RENODX_TW_STATE_CHECK=1 set: no binding Capture reused differed from D3D11's.
  const auto mismatches = std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("State check") != std::string::npos && line.find("differs") != std::string::npos; });
  std::printf("state check (RENODX_TW_STATE_CHECK %s): %zu differences logged\n", (std::getenv("RENODX_TW_STATE_CHECK") != nullptr ? "set" : "unset"),
              static_cast<size_t>(mismatches));
  CHECK(mismatches == 0);
  // 10. Multiply into the game's targets below its highest settings.
  {
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto& runtime = twattila::rt_scene::internal::runtime;
    dlaa::rays = true;
    rays::sliders.sun_shadows = 1.f;
    rays::sliders.ambient_occlusion = 1.f;
    // The rays' answer this frame, for a render of `width` x `height`: its depth kept, the visibility `bytes`.
    std::vector<uint8_t> bytes;
    const auto traced = [&](UINT width, UINT height) {
      bytes.resize(static_cast<size_t>(width) * height);
      for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) bytes[(static_cast<size_t>(y) * width) + x] = static_cast<uint8_t>(((x * 37) + (y * 101)) % 256);
      }
      bridge.rt_visibility.srv = Srv(MakeTexture(width, height, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, bytes.data(), width).Get());
      bridge.rt_ambient.srv = bridge.rt_visibility.srv;
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.traced_frame = runtime.frame;
      }
      const auto depth_view = Srv(MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE).Get());
      context->PSSetShaderResources(1, 1, depth_view.GetAddressOf());
      dlaa::KeepDepth(&command_list, false, 1);
      context->ClearState();
    };
    const auto multiplied_mask = [&](UINT mask_width, UINT mask_height) {
      const std::vector<std::array<uint8_t, 2>> open(static_cast<size_t>(mask_width) * mask_height, {255, 77});
      const auto mask = MakeTexture(mask_width, mask_height, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, open.data(), mask_width * 2);
      context->OMSetRenderTargets(1, Rtv(mask.Get()).GetAddressOf(), nullptr);
      const bool drawn = rays::Multiply(&command_list, false);
      context->ClearState();
      return std::pair{drawn, ReadBack<std::array<uint8_t, 2>>(mask.Get())};
    };
    for (const auto& [width, height] : {std::array<UINT, 2>{WIDTH, HEIGHT}, std::array<UINT, 2>{2572, 1446}, std::array<UINT, 2>{2571, 1447}}) {
      traced(width, height);
      const UINT mask_width = width >> 1u;
      const UINT mask_height = height >> 1u;
      const auto [drawn, half] = multiplied_mask(mask_width, mask_height);
      size_t same = 0;
      for (UINT y = 0; y < mask_height; ++y) {
        for (UINT x = 0; x < mask_width; ++x) {
          const std::array<uint8_t, 2> expected = {bytes[(((static_cast<size_t>(y) * 2) + 1) * width) + (static_cast<size_t>(x) * 2) + 1], 77};
          same += (half[(static_cast<size_t>(y) * mask_width) + x] == expected) ? 1 : 0;
        }
      }
      const auto [third_drawn, third] = multiplied_mask(width / 3, height / 3);
      const bool third_kept = std::ranges::all_of(third, [](const std::array<uint8_t, 2>& texel) { return texel == std::array<uint8_t, 2>{255, 77}; });
      std::printf("rays' sun in a half-size mask %ux%u of %ux%u: drawn %d, %zu of %zu texels the visibility's; CONTROL a third: drawn %d, kept %d\n",
                  mask_width, mask_height, width, height, drawn ? 1 : 0, same, half.size(), third_drawn ? 1 : 0, third_kept ? 1 : 0);
      CHECK(drawn && same == half.size());
      CHECK(!third_drawn && third_kept);
    }

    // ASSAO's last pass at each quality, the game's bytes drawn over slices of 100 / 255.
    traced(WIDTH, HEIGHT);
    constexpr char FULL_SCREEN_SOURCE[] = R"(
struct Output { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
Output main(uint id : SV_VertexID)
{
  Output output;
  output.uv = float2((id >> 1) * 2.f, 1.f - ((id & 1) * 2.f));
  output.position = float4(((id >> 1) * 4.f) - 1.f, ((id & 1) * 4.f) - 1.f, 0.f, 1.f);
  return output;
})";
    ComPtr<ID3DBlob> code;
    REQUIRE(SUCCEEDED(D3DCompile(FULL_SCREEN_SOURCE, sizeof(FULL_SCREEN_SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> full_screen;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, full_screen.GetAddressOf())));
    const D3D11_RASTERIZER_DESC no_cull_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    ComPtr<ID3D11RasterizerState> no_cull;
    REQUIRE(SUCCEEDED(device->CreateRasterizerState(&no_cull_desc, no_cull.GetAddressOf())));
    const D3D11_SAMPLER_DESC clamp_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> clamp;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&clamp_desc, clamp.GetAddressOf())));
    const std::vector<std::array<uint8_t, 2>> slice(static_cast<size_t>(WIDTH / 2) * (HEIGHT / 2), {100, 0});
    const auto slices = Srv(MakeTexture(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_SHADER_RESOURCE, slice.data(), WIDTH, 4).Get());
    const std::array<float, 36> assao_constants = {};
    const auto assao_buffer = ConstantBuffer(assao_constants.data(), sizeof(assao_constants));
    constexpr D3D11_VIEWPORT VIEWPORT = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    for (const uint32_t hash : {0x6A73BA10u, 0x8C4C139Bu, 0x9408D362u}) {
      char name[32] = {};
      std::snprintf(name, sizeof(name), "0x%08X.ps_5_0.cso", hash);
      std::ifstream file(std::filesystem::path(argv[1]).parent_path() / name, std::ios::binary);
      const std::vector<char> bytecode((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      ComPtr<ID3D11PixelShader> apply;
      REQUIRE(!bytecode.empty() && SUCCEEDED(device->CreatePixelShader(bytecode.data(), bytecode.size(), nullptr, apply.GetAddressOf())));
      const auto ao = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
      const auto ao_rtv = Rtv(ao.Get());
      context->OMSetRenderTargets(1, ao_rtv.GetAddressOf(), nullptr);
      context->RSSetViewports(1, &VIEWPORT);
      context->RSSetState(no_cull.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(full_screen.Get(), nullptr, 0);
      context->PSSetShader(apply.Get(), nullptr, 0);
      context->PSSetShaderResources(4, 1, slices.GetAddressOf());
      context->PSSetSamplers(1, 1, clamp.GetAddressOf());
      context->PSSetConstantBuffers(0, 1, assao_buffer.GetAddressOf());
      context->Draw(3, 0);
      const auto game = ReadBack<uint8_t>(ao.Get());
      const bool hooked = std::ranges::find(rays::AO_APPLY_PIXEL_SHADERS, hash) != rays::AO_APPLY_PIXEL_SHADERS.end();
      if (hooked) {
        rays::Multiply(&command_list, true);
      }
      context->ClearState();
      const bool replaced = ReadBack<uint8_t>(ao.Get()) == bytes;
      std::printf("ASSAO's last pass %08X: the game's %d / 255, hooked %d, the rays' AO in its place %d\n", hash, game[(static_cast<size_t>(HEIGHT / 2) * WIDTH) + (WIDTH / 2)],
                  hooked ? 1 : 0, replaced ? 1 : 0);
      CHECK(std::ranges::all_of(game, [](uint8_t value) { return value >= 99 && value <= 101; }));
      CHECK(hooked && replaced);
    }
    rays::sliders = {};
    dlaa::rays = false;
    bridge.rt_visibility = {};
    bridge.rt_ambient = {};
  }

  std::printf("%s (%d failures)\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return (failures == 0 ? 0 : 1);
}
