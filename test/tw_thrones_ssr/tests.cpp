// The environment_specular_light replacements (src/games/twattila/shaders/ssr00-07: the same bytes in Attila and
// Thrones of Britannia, Thrones' files include Attila's) against the game's own shaders on the GPU,
// each with g_buffers_scale 1 and 0.5, on a synthetic scene (a floor, a wall and a back wall in
// the G-buffer depth and normals, a light buffer pattern, stencil 1 but every 16th pixel), the add-on's settings at b13
// (SSR Quality 1, Effects at Output Resolution's share 1: the game's look), the rays' textures (t46, t47) and the
// hierarchical march's (t10) unbound.
// tests.exe <the game's dumped csos> <the add-on's built csos (build32\<game>.include\embed)> <ssr_quality's float in b13>
//           <effects_share's float in b13> <rays_sharp_reflections' float in b13> <reflection_occlusion's float in b13>
//           [<an older build's csos: part F's CONTROL, "-": none>] [<the build before part H's row: its reference, "-": none>]
//           [<the build before part I's row: its reference>]
//           [<part R's shaders (run.ps1 -Whole): part R alone, "-" for the csos the other parts read; "-": the other parts>]
//           [msaa: the game's MSAA builds alone (run.ps1 -Multisampled)]
// Shader Model 5 (66006BEA, 47D75349: ssr00 / ssr01) and 4 / 4.1 (485F33D7, 0AC579F6, 8E734BAA, C8BD2B2F: their code at
// those shader models):
// A. 100%: the replacement (nothing at b12) and the game's shader: o0 and o1.y bit for bit, o1.x (the blur's step, x
//    effects_share in ssr00 / ssr01) within 1e-6.
//    A' (12-22) Attila's half-size pass (ssr00, ssr02, ssr04 at g_buffers_scale 0.5) gives a texel one whole pixel of its 2 x 2
//    (reflection_pixel.hlsli), the game's the corner of the four: bit for bit the game's own shader at g_buffers_scale 1 with the
//    half-size pass's samples, at that pixel (o1.x within 1e-6). CONTROL: the game's half-size pass differs. Its parts B to I at
//    half size are the older builds' pictures, so only at full size; part R has the rays there.
// B. 50%: the replacement on display-size (2x) textures holding the view in their top-left part (the rest the view's last
//    row / column, as a clamp sampler holds it at 100%), its viewport half its target, the camera's screen size the display's,
//    its viewport the view's, b12 (0.5, 0.5, 0.5, 0.5): its targets in the viewport bit for bit A's.
//    On the 5090 its display-size sampling gives other bits (3.59M of 7.78M pixels at g_buffers_scale 1), so B's count is
//    information and the gate a smoke bar: every written value of the 50% targets finite where 100%'s is, and the same pixels drawn
//    (none discarded at one scale alone). CONTROLS (GPU): 50% with the stencil t8 unbound (every pixel discarded)
//    is caught at exactly the pixels 100% draws, and with a view-size stencil of all 1 (no pixel discarded) at exactly
//    those 100% discards (every 16th: 518400 / 259200 missed discards).
// C. CONTROL: the game's shader the same at 50% differs from A.
// D. CONTROL: SSR Quality 2 at 100% differs from A (the row reaches the march).
// The game's MSAA (5724C43A, 1469E169, 42F48C08, 97F6C9FC: the G-buffer, light buffer and stencil multisampled, every sample
// the scene's), at 100% only (no render scale under the game's MSAA):
// E. the replacement and the game's shader bit for bit; CONTROL SSR Quality 2 differs.
// M. (12-25, Attila's: our ambient occlusion, rt_scene.hpp BindAmbientOnEnvironment) with an AO at t46, random between 0 and 1 a
//    texel, against one of 1 everywhere, at every drawn pixel:
//    (a) the light buffer black, off the water: o0 = that with 1 x the AO of the texel int(v0.xy / g_buffers_scale), within 2^-16 of it.
//    (b) the environment and the terrain black: o0 bit for bit the same, so what the reflection met takes none.
//    (c) the water (material flag 4): o0 and o1 bit for bit as with t46 unbound.
//    (e) o1.y, over the scene's random AO: bit for bit that of a white AO with t46 unbound, so the AO isn't on the reflection twice.
//    t46 unbound is E's. The scene: the light buffer shows in at least 5 % of the pixels off the water.
//    run.ps1 -Fault: the AO read at v0.xy fails (a) at g_buffers_scale 0.5 alone, the AO after the march (b), o1.y with the game's AO (e).
// ssr00 / ssr01 with Ray-Traced Specular Occlusion (t46 bound, noise 0.2 - 1; the environment dimmed by it):
// F. one occlusion a reflection: o1.y (the AO the reflection is multiplied by; ssr01: times its reflectance) bit for bit
//    the same as with a white AO and t46 unbound, and o0 apart from A's somewhere (t46 reaches the environment). CONTROL:
//    the older build's (else the game's) o1.y with t46 bound differs from the white-AO one (the AO on top).
// ssr00 / ssr01 with Ray-Traced Reflections (t47 bound: the rays' light, the share that met a surface 0.3 - 1):
// G. one reflection method: with the water's own rays (b10.x 1) o0 is bit for bit the same with the light buffer black, so
//    the screen-space march (its only reader; the hierarchical march's t10 under the same branch) is left out; without them
//    (b10 unbound) only the water's pixels (material flag 4) keep it. CONTROL: without t47 the light buffer reaches the
//    pixels that reflect it.
// H. Sharp Ray-Traced Reflections (Experimental, b13's rays_sharp_reflections): off, with the rays (t47, the water's rays on)
//    and without them, o0 and o1 bit for bit the older build's (today's); on, where the rays reflect, o1.x (the reflections
//    blur's roughness step) is 0 and o0 / o1.y keep their bits; without the rays nothing changes. CONTROL: on differs from
//    off. Numbers: the step in texels ((o1.x x 1.9 + 0.1), reflections_blur) before / after, its 9 taps' reach
//    (+-(4 x step + 0.5) texels), and the game's own blur_x (AEA114D4, the game's bytes) with each o1 over a checkerboard of
//    8-texel squares in place of the reflection: how far the blurred board is from the board (mean |blur - board|).
// I. Path-Traced Reflection Occlusion (b13's reflection_occlusion: the add-on writes 1 with the row at 0, without
//    Path-Traced Ambient and with Ray-Traced Specular Occlusion's own row; the row's value when it traces t46 for it): at 1
//    o0 and o1 bit for bit the build before it (today's) with t46 unbound and bound, the scene's light buffer and AO and
//    Path-Traced Ambient's (light buffer black: the environment alone; AO white). CONTROL: 0.5 with t46 bound differs.
//    Numbers under Path-Traced Ambient: the reflection (o0 x o1.y) with t46 over without, as t46 to a power (1: the
//    occlusion once, 2 twice, 0 none), at 1 and at 0.5 (against 0.5 + 0.5 x t46), and o1.y the same as without t46.
// R. (Attila, a run of its own) the whole ray-traced reflections (b10.y 1: rays at every roughness, t47's a the mark; R-2538)
//    through the reflection pass and its two blurs, full size (ssr01, blur X, Y) and half size (ssr00, X, Y half), on a dull
//    scene: roughness 0.9, AO 0.5, tiles that are traced, cut (t47 0, 0, 0, 1) and without the mark, a quarter of them water.
//    Bars (the brief's row R and H1's, written before any data):
//    (12-22: "the game's" at half size is A''s, its full-size picture at the texel's pixel; CONTROL its half-size pass.)
//    R1 a pixel with the mark: o0 = t47 and o1.y the game's with a white AO, bit for bit; without it o0 the game's
//       environment (its march with 0 samples) and o1.y the game's under the AO, bit for bit; o1.x the game's within 1e-6.
//       The water with its own rays off (b10.x 0): the game's bytes, its march included.
//    R2 the first blur at a pixel with the mark = t47's bits, the second = t47 x the factor the game's own second blur
//       gives a flat reflection of 1 there, within 1/1024, a cut pixel exactly 0; every other pixel the game's blur's bytes.
//       At half size that factor with o1.y 1 everywhere (no neighbour's occlusion on the rays' light).
//       The water, its own rays on or off (on: ruled 12-25, before the run; its blur is the game's look): the game's blur over the lit pixels alone, those of 0, 0, 0 (cut) left out: the game's
//       own result over the share its taps give the lit ones (drawn by the game's shader on a picture of 1 and 0). Its sampler's
//       fractions have 8 bits (D3D11.3 7.18.8): bar 1/64 of the brightest light x the factor.
//    R3 g_flags 4, 8 or 16 in the reflection pass: the game's bytes under the same flags (o1.x within 1e-6).
//    R4 b10.y 0 (what the add-on sends until it asks for whole reflections): bit for bit the code without
//       RENODX_ATTILA_REFLECT, t47 the split's shares, t46 bound and not, at roughness 0.9 and 0 to 0.4.
//    R5 t47, t48 and b10 not bound (the rays off): the pass bit for bit the code without RENODX_ATTILA_REFLECT and the game's
//       (o1.x within 1e-6), the blurs the game's bytes.
//    R6 the view in the top left quarter of the same textures (a render scale of 50%), the water's rays on: R1 and R2.
//    R7 (R-2757) the mark 2, the light with its material in it: the reflection pass as with a mark of 1, bit for bit, but no light
//       at the marked pixels (the second blur takes it from t47). With the water's own rays off, the marks over the ground under
//       it too: through the pass and both blurs the water has the same bits whatever light stands at the marks.
//    R8 b10.y 2, the split behind Squared Lobe: o1.y has the white AO exactly where the helper traces, for each of the 256 bytes of
//       the G-buffer's gloss: its roughness guide's byte (aa_rr_guides.cs_5_0.hlsl) at most ROUGH_LIMIT (rt_path.hlsli).
//    R1 to R3 and R5 also for the Shader Model 4.1 and 4.0 builds (ssr02 to ssr05).
//    CONTROLS, each must fail: the 0.75 test left in the reflection pass (o1.y, at full size the picture too, half as bright); the game's
//    own blurs behind it (9 taps); the mark ignored; g_flags ignored; b10.y ignored (R4); the occlusion left on the rays'
//    light (half size); the cut pixels left in the water's taps; t47 read at twice the place (R6); the mark 2 taken for a share,
//    the marked light left in the first blur's picture, the mark taken on the water (R7); the game's own roughness against the limit (R8).
// The march's share of the picture: pixels whose result changes at 100% with the light buffer black (it reflects there).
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
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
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

constexpr UINT WIDTH = 3840;  // the view at 100%, 4K (R-631; even: the uv's halving exact)
constexpr UINT HEIGHT = 2160;
constexpr float SENTINEL = -7.f;
constexpr float NEAR_PLANE = 0.5f;
constexpr float FAR_PLANE = 1000.f;

static std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A texture of `width` x `height` RGBA floats (or uints), one mip, as a shader resource.
static ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, DXGI_FORMAT format, const void* data) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * 16};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateTexture2D(&desc, &initial, texture.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) {
    return nullptr;
  }
  return view;
}

// The view's texels (W x H) on a display-size texture (2W x 2H): the top-left part, the rest its last row / column.
template <typename T>
static std::vector<T> Display(const std::vector<T>& view) {
  std::vector<T> display(WIDTH * HEIGHT * 4 * 4);
  for (UINT y = 0; y < HEIGHT * 2; ++y) {
    for (UINT x = 0; x < WIDTH * 2; ++x) {
      const UINT from = (std::min(y, HEIGHT - 1) * WIDTH + std::min(x, WIDTH - 1)) * 4;
      std::memcpy(&display[(y * WIDTH * 2 + x) * 4], &view[from], 4 * sizeof(T));
    }
  }
  return display;
}

static float Hash(UINT x, UINT y, UINT salt) {
  UINT h = x * 73856093u ^ y * 19349663u ^ salt * 83492791u;
  h ^= h >> 13;
  h *= 0x5BD1E995u;
  h ^= h >> 15;
  return static_cast<float>(h & 0xFFFFu) / 65535.f;
}

struct Scene {
  std::vector<float> normals, channel2, channel3, depth, light;
  std::vector<uint32_t> stencil;
};

// The view: a floor (y -1.5), walls (x 4 and x -4, z 5-30), a ceiling (y 3, z 8-25) and a back wall (z 40), seen from the
// origin along +z.
static Scene MakeScene(float xs, float ys, float q) {
  Scene scene;
  for (auto* texels : {&scene.normals, &scene.channel2, &scene.channel3, &scene.depth, &scene.light}) texels->resize(WIDTH * HEIGHT * 4);
  scene.stencil.resize(WIDTH * HEIGHT * 4);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const float u = (x + 0.5f) / WIDTH;
      const float v = (y + 0.5f) / HEIGHT;
      const std::array<float, 3> ray = {(u * 2.f - 1.f) / xs, (1.f - v * 2.f) / ys, 1.f};
      float t = 40.f;
      std::array<float, 3> normal = {0.f, 0.f, -1.f};
      if (ray[1] < 0.f && -1.5f / ray[1] < t) {
        t = -1.5f / ray[1];
        normal = {0.f, 1.f, 0.f};
      }
      if (ray[0] > 0.f && 4.f / ray[0] < t && 4.f / ray[0] > 5.f && 4.f / ray[0] < 30.f) {
        t = 4.f / ray[0];
        normal = {-1.f, 0.f, 0.f};
      }
      if (ray[0] < 0.f && -4.f / ray[0] < t && -4.f / ray[0] > 5.f && -4.f / ray[0] < 30.f) {
        t = -4.f / ray[0];
        normal = {1.f, 0.f, 0.f};
      }
      if (ray[1] > 0.f && 3.f / ray[1] < t && 3.f / ray[1] > 8.f && 3.f / ray[1] < 25.f) {
        t = 3.f / ray[1];
        normal = {0.f, -1.f, 0.f};
      }
      const UINT at = (y * WIDTH + x) * 4;
      const float tilt = (Hash(x, y, 1) - 0.5f) * 0.2f;
      const float length = std::sqrt(normal[0] * normal[0] + (normal[1] + tilt) * (normal[1] + tilt) + (normal[2] + tilt) * (normal[2] + tilt));
      scene.normals[at + 0] = normal[0] / length * 0.5f + 0.5f;
      scene.normals[at + 1] = (normal[1] + tilt) / length * 0.5f + 0.5f;
      scene.normals[at + 2] = (normal[2] + tilt) / length * 0.5f + 0.5f;
      scene.normals[at + 3] = 0.6f + 0.4f * Hash(x, y, 2);
      scene.channel2[at + 3] = 0.5f + 0.5f * Hash(x, y, 3);
      scene.channel3[at + 3] = (Hash(x, y, 4) < 0.1f) ? 4.f / 255.f : 0.f;
      scene.depth[at] = q - NEAR_PLANE * q / t;
      scene.light[at + 0] = static_cast<float>(x % 32) / 32.f;
      scene.light[at + 1] = static_cast<float>(y % 16) / 16.f;
      scene.light[at + 2] = Hash(x / 8, y / 8, 5);
      scene.stencil[at + 1] = ((x + y * 7) % 16 == 0) ? 0u : 1u;
    }
  }
  return scene;
}

struct Targets {
  std::vector<float> o0, o1;
};

// One draw of `shader` (a full-screen triangle) into two RGBA float targets of `width` x `height`, its viewport the
// top-left `view_width` x `view_height`; `textures` t0-t9, b0-b2 the camera / lighting / parameters, b12 `render_scale` or none,
// b13 the add-on's settings, t46 `specular_occlusion` or none, t47 `reflection` and b10 `reflection_flags` or none, t48
// `material` (part R's first blur) or none.
static Targets Draw(ID3D11PixelShader* shader, UINT width, UINT height, UINT view_width, UINT view_height,
                    const std::array<ID3D11ShaderResourceView*, 10>& textures, const std::array<ID3D11Buffer*, 3>& buffers,
                    ID3D11Buffer* render_scale, ID3D11Buffer* settings, ID3D11ShaderResourceView* specular_occlusion = nullptr,
                    ID3D11ShaderResourceView* reflection = nullptr, ID3D11Buffer* reflection_flags = nullptr,
                    ID3D11ShaderResourceView* material = nullptr) {
  // The last draw's released 4K targets and textures go (made and released per draw, the driver keeps them until a
  // Flush). Past tw_test::MaxPrivateGb() the run stops (a setup failure).
  context->Flush();
  static const double cap_gb = tw_test::MaxPrivateGb();
  if (tw_test::PrivateGb(true) > cap_gb) {
    std::printf("FAIL setup: private bytes past RENODX_TW_TEST_MAX_PRIVATE_GB (%.1f GB)\n", cap_gb);
    std::exit(1);
  }
  static ComPtr<ID3D11VertexShader> vertex_shader;
  if (!vertex_shader) {
    constexpr char SOURCE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> code;
    D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(), nullptr);
    device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf());
  }
  std::array<ComPtr<ID3D11Texture2D>, 2> targets;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> views;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  constexpr std::array<float, 4> CLEAR = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  for (size_t index = 0; index < 2; ++index) {
    device->CreateTexture2D(&desc, nullptr, targets[index].GetAddressOf());
    device->CreateRenderTargetView(targets[index].Get(), nullptr, views[index].GetAddressOf());
    context->ClearRenderTargetView(views[index].Get(), CLEAR.data());
  }
  ID3D11RenderTargetView* bound[] = {views[0].Get(), views[1].Get()};
  context->OMSetRenderTargets(2, bound, nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(view_width), .Height = static_cast<float>(view_height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, 10, textures.data());
  context->PSSetShaderResources(46, 1, &specular_occlusion);
  context->PSSetShaderResources(47, 1, &reflection);
  context->PSSetShaderResources(48, 1, &material);
  context->PSSetConstantBuffers(10, 1, &reflection_flags);
  context->PSSetConstantBuffers(0, 3, buffers.data());
  context->PSSetConstantBuffers(12, 1, &render_scale);
  context->PSSetConstantBuffers(13, 1, &settings);
  static std::array<ComPtr<ID3D11SamplerState>, 8> samplers;
  if (!samplers[0]) {
    for (UINT slot = 0; slot < 8; ++slot) {
      const bool wrap = (slot == 0 || slot == 7);  // the environment, the terrain
      const auto address = wrap ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
      const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = address, .AddressV = address,
                                          .AddressW = address, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER,
                                          .MaxLOD = D3D11_FLOAT32_MAX};
      device->CreateSamplerState(&sampler, samplers[slot].GetAddressOf());
    }
  }
  ID3D11SamplerState* states[8];
  for (UINT slot = 0; slot < 8; ++slot) states[slot] = samplers[slot].Get();
  context->PSSetSamplers(0, 8, states);
  context->Draw(3, 0);
  Targets out;
  for (size_t index = 0; index < 2; ++index) {
    D3D11_TEXTURE2D_DESC staging_desc = desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf());
    context->CopyResource(staging.Get(), targets[index].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    auto& texels = (index == 0) ? out.o0 : out.o1;
    texels.resize(static_cast<size_t>(view_width) * view_height * 4);
    for (UINT y = 0; y < view_height; ++y) {
      std::memcpy(&texels[static_cast<size_t>(y) * view_width * 4], static_cast<const char*>(mapped.pData) + y * mapped.RowPitch,
                  view_width * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  ID3D11ShaderResourceView* none[10] = {};
  context->PSSetShaderResources(0, 10, none);
  context->PSSetShaderResources(46, 3, none);
  return out;
}

// The render pixel (x, y) a texel of the reflection pass stands for: the game's reads at its centre over g_buffers_scale, Attila's
// half-size pass on one whole pixel of the 2 x 2 (twattila reflection_pixel.hlsli).
static std::array<size_t, 2> RenderPixel(size_t x, size_t y, UINT step) {
  if (step == 1u) return {x, y};
  return {2 * x + (y & 1), 2 * y + (x & 1)};
}

// What Attila's half-size pass must give: the game's own full-size picture at the pixel each texel stands for.
static Targets AtHalfSize(const Targets& full, UINT view_width, UINT view_height) {
  Targets half = {.o0 = std::vector<float>(full.o0.size() / 4), .o1 = std::vector<float>(full.o1.size() / 4)};
  for (UINT y = 0; y < view_height / 2; ++y) {
    for (UINT x = 0; x < view_width / 2; ++x) {
      const auto [from_x, from_y] = RenderPixel(x, y, 2u);
      const size_t from = (from_y * view_width + from_x) * 4;
      const size_t to = (static_cast<size_t>(y) * (view_width / 2) + x) * 4;
      std::copy_n(&full.o0[from], 4, &half.o0[to]);
      std::copy_n(&full.o1[from], 4, &half.o1[to]);
    }
  }
  return half;
}

// Pixels whose written components (o0 xyz, o1 xy) differ in their bits; o1.x by more than `blur_step` when given.
static UINT Differ(const Targets& a, const Targets& b, float blur_step = 0.f) {
  UINT count = 0;
  for (size_t pixel = 0; pixel < a.o0.size() / 4; ++pixel) {
    const bool o0 = std::memcmp(&a.o0[pixel * 4], &b.o0[pixel * 4], 12) != 0;
    const bool o1x = blur_step > 0.f ? std::fabs(a.o1[pixel * 4] - b.o1[pixel * 4]) > blur_step
                                     : std::memcmp(&a.o1[pixel * 4], &b.o1[pixel * 4], 4) != 0;
    const bool o1y = std::memcmp(&a.o1[pixel * 4 + 1], &b.o1[pixel * 4 + 1], 4) != 0;
    count += (o0 || o1x || o1y) ? 1u : 0u;
  }
  return count;
}

// A multisampled copy of `view` (`format`: floats or uints), every sample its texel (drawn: a multisampled texture takes no
// initial data); its samples the most of 4, 2 the format allows.
static ComPtr<ID3D11ShaderResourceView> Multisampled(ID3D11ShaderResourceView* view, DXGI_FORMAT format) {
  const bool uints = format == DXGI_FORMAT_R32G32B32A32_UINT;
  const std::string source = std::string(uints ? "Texture2D<uint4> t : register(t0); uint4" : "Texture2D<float4> t : register(t0); float4")
                             + " main(float4 p : SV_Position) : SV_Target { return t.Load(int3(p.xy, 0)); }";
  ComPtr<ID3DBlob> code;
  ComPtr<ID3D11PixelShader> copy;
  D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, code.GetAddressOf(), nullptr);
  device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, copy.GetAddressOf());
  UINT samples = 4;
  UINT levels = 0;
  while (samples > 1 && (FAILED(device->CheckMultisampleQualityLevels(format, samples, &levels)) || levels == 0)) samples /= 2;
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = samples}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> result;
  device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
  device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf());
  device->CreateShaderResourceView(texture.Get(), nullptr, result.GetAddressOf());
  static ComPtr<ID3D11VertexShader> triangle;
  if (!triangle) {
    constexpr char SOURCE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> vertex_code;
    D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, vertex_code.GetAddressOf(), nullptr);
    device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, triangle.GetAddressOf());
  }
  ID3D11RenderTargetView* bound = target.Get();
  context->OMSetRenderTargets(1, &bound, nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(triangle.Get(), nullptr, 0);
  context->PSSetShader(copy.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, &view);
  context->Draw(3, 0);
  ID3D11ShaderResourceView* none = nullptr;
  context->PSSetShaderResources(0, 1, &none);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return result;
}

static ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  return buffer;
}

// A matrix as the game's camera holds it (row vectors: register c of a 4x4 its column c).
static void PutMatrix(std::array<float, 144>* camera, UINT first, const double (&matrix)[4][4]) {
  for (UINT column = 0; column < 4; ++column) {
    for (UINT row = 0; row < 4; ++row) (*camera)[(first + column) * 4 + row] = static_cast<float>(matrix[row][column]);
  }
}

static void Invert(const double (&m)[4][4], double (&out)[4][4]) {
  double a[4][8];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 8; ++c) a[r][c] = (c < 4) ? m[r][c] : (c - 4 == r ? 1.0 : 0.0);
  }
  for (int c = 0; c < 4; ++c) {
    int pivot = c;
    for (int r = c + 1; r < 4; ++r) {
      if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
    }
    for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[pivot][k]);
    const double scale = a[c][c];
    for (int k = 0; k < 8; ++k) a[c][k] /= scale;
    for (int r = 0; r < 4; ++r) {
      if (r == c) continue;
      const double factor = a[r][c];
      for (int k = 0; k < 8; ++k) a[r][k] -= factor * a[c][k];
    }
  }
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) out[r][c] = a[r][c + 4];
  }
}

int main(int argc, char** argv) {
  if (argc < 7) {
    std::printf("usage: tests.exe <the game's dumped csos> <the add-on's built csos> <ssr_quality's float in b13> <effects_share's>"
                " <rays_sharp_reflections'> <reflection_occlusion's> [<an older build's csos>] [<part H's reference>] [<part I's>] [<part R's shaders>] [msaa]\n");
    return 2;
  }
  const std::string game_folder = argv[1];
  const std::string built_folder = argv[2];
  const int ssr_quality = std::atoi(argv[3]);
  const int effects_share = std::atoi(argv[4]);
  const bool whole_pixel = effects_share == 84;  // Attila's settings (run.ps1): its half-size pass is not the game's
  const int sharp_reflections = std::atoi(argv[5]);
  const int reflection_occlusion = std::atoi(argv[6]);
  const std::string older_folder = (argc > 7 && std::string(argv[7]) != "-") ? argv[7] : "";
  const std::string reference_folder = (argc > 8 && std::string(argv[8]) != "-") ? argv[8] : "";
  const std::string today_folder = (argc > 9 && std::string(argv[9]) != "-") ? argv[9] : "";
  const std::string whole_folder = (argc > 10 && std::string(argv[10]) != "-") ? argv[10] : "";
  const bool multisampled_alone = argc > 11 && std::string(argv[11]) == "msaa";
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("FAIL: no device\n");
    return 1;
  }

  // The camera: at the origin, the view's projection (60 degrees, row vectors: clip = view x projection).
  const double ys = 1.0 / std::tan(30.0 * 3.14159265358979323846 / 180.0);
  const double xs = ys * HEIGHT / WIDTH;
  const double q = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  const double identity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
  const double projection[4][4] = {{xs, 0, 0, 0}, {0, ys, 0, 0}, {0, 0, q, 1}, {0, 0, -NEAR_PLANE * q, 0}};
  double inverse[4][4];
  Invert(projection, inverse);
  const auto camera_for = [&](UINT screen_width, UINT screen_height, UINT view_width = WIDTH, UINT view_height = HEIGHT) {
    std::array<float, 144> camera = {};
    PutMatrix(&camera, 1, identity);
    PutMatrix(&camera, 5, projection);
    PutMatrix(&camera, 9, projection);
    PutMatrix(&camera, 13, identity);
    PutMatrix(&camera, 17, inverse);
    PutMatrix(&camera, 21, inverse);
    camera[25 * 4 + 0] = NEAR_PLANE;
    camera[25 * 4 + 1] = FAR_PLANE;
    const std::array<float, 4> screen = {static_cast<float>(screen_width), static_cast<float>(screen_height), 1.f / screen_width,
                                         1.f / screen_height};
    const std::array<float, 4> view = {static_cast<float>(view_width), static_cast<float>(view_height), 1.f / view_width, 1.f / view_height};
    std::memcpy(&camera[27 * 4], screen.data(), 16);
    std::memcpy(&camera[29 * 4], view.data(), 16);
    std::memcpy(&camera[30 * 4], screen.data(), 16);
    return Constants(camera.data(), sizeof(camera));
  };
  // lighting_VS_PS: g_apply_environment_specular 1 (c0.x, unused), sun_direction (c0.yzw; .y, c0.z, is the one read),
  // sun_colour, g_hdr_on.
  std::array<float, 48> lighting = {};
  const uint32_t yes = 1;
  std::memcpy(&lighting[0], &yes, 4);
  lighting[1] = 0.3f;
  lighting[2] = -0.8f;
  lighting[3] = 0.52f;
  lighting[4] = 1.f;
  lighting[5] = 0.9f;
  lighting[6] = 0.8f;
  lighting[44] = 1.f;
  const auto lighting_buffer = Constants(lighting.data(), sizeof(lighting));
  const auto parameters_for = [&](float buffers_scale, float samples = 24.f, int flags = 0) {
    std::array<float, 24> parameters = {};
    // g_flags, ray length x 1, 24 samples; acceptance 0.05-1; border falloff 0.7-0.95; depth bias 0.01; depth falloff 0-1.5;
    // blur radius (1, 1), steep adjustment 0.001; terrain offset / scale (0, 0, 100, 100); g_buffers_scale.
    const std::array<float, 21> values = {std::bit_cast<float>(flags), 1.f, samples, 0.f, 0.05f, 1.f, 0.7f, 0.95f, 0.01f, 0.f, 1.5f, 0.f,
                                          1.f, 1.f, 0.001f, 0.f, 0.f, 0.f, 100.f, 100.f, buffers_scale};
    std::memcpy(parameters.data(), values.data(), sizeof(values));
    return Constants(parameters.data(), sizeof(parameters));
  };
  const std::array<float, 4> half = {0.5f, 0.5f, 0.5f, 0.5f};
  const auto render_scale = Constants(half.data(), 16);

  const Scene scene = MakeScene(static_cast<float>(xs), static_cast<float>(ys), static_cast<float>(q));
  const std::vector<float> black(WIDTH * HEIGHT * 4, 0.f);
  std::vector<float> ssao(WIDTH / 2 * HEIGHT / 2 * 4), jitter(64 * 64 * 4), terrain(64 * 64 * 4);
  for (UINT i = 0; i < ssao.size(); ++i) ssao[i] = Hash(i, 7, 6);
  for (UINT i = 0; i < jitter.size(); ++i) jitter[i] = Hash(i, 3, 7);
  for (UINT i = 0; i < terrain.size(); ++i) terrain[i] = Hash(i, 5, 8);
  // The environment cube: a colour per face.
  std::vector<uint32_t> faces(16 * 16 * 6);
  for (UINT i = 0; i < faces.size(); ++i) faces[i] = 0xFF000000u | (0x3050A0u * (i / 256 + 1));
  D3D11_SUBRESOURCE_DATA face_data[6];
  for (UINT face = 0; face < 6; ++face) face_data[face] = {.pSysMem = &faces[face * 256], .SysMemPitch = 64};
  const D3D11_TEXTURE2D_DESC cube_desc = {.Width = 16, .Height = 16, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                          .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> cube;
  ComPtr<ID3D11ShaderResourceView> environment;
  device->CreateTexture2D(&cube_desc, face_data, cube.GetAddressOf());
  device->CreateShaderResourceView(cube.Get(), nullptr, environment.GetAddressOf());
  const auto shared_ssao = Texture(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, ssao.data());
  const std::vector<float> ones(WIDTH / 2 * HEIGHT / 2 * 4, 1.f);
  const auto white_ssao = Texture(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, ones.data());
  // Part F's specular occlusion at the render pixels (x read).
  std::vector<float> open(WIDTH * HEIGHT * 4);
  for (UINT i = 0; i < open.size(); ++i) open[i] = 0.2f + 0.8f * Hash(i / 4, 11, 9);
  const auto specular_occlusion = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, open.data());
  // Part G's reflections at the render pixels (rgb the light, a the share that met a surface) and the water's flag (b10.x).
  std::vector<float> traced(WIDTH * HEIGHT * 4);
  for (UINT i = 0; i < traced.size(); ++i) traced[i] = (i % 4 == 3) ? 0.3f + 0.7f * Hash(i / 4, 13, 10) : Hash(i, 17, 11);
  const auto rays_reflection = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, traced.data());
  const std::array<uint32_t, 4> water_rays = {1u, 0u, 0u, 0u};
  const auto water_flags = Constants(water_rays.data(), 16);
  const auto shared_jitter = Texture(64, 64, DXGI_FORMAT_R32G32B32A32_FLOAT, jitter.data());
  const auto shared_terrain = Texture(64, 64, DXGI_FORMAT_R32G32B32A32_FLOAT, terrain.data());
  constexpr auto FLOATS = DXGI_FORMAT_R32G32B32A32_FLOAT;
  constexpr auto UINTS = DXGI_FORMAT_R32G32B32A32_UINT;
  // The view's textures at 100% and on display-size ones (50%), the light buffer also black.
  const auto view_textures = [&](bool display, const std::vector<float>& light) {
    const UINT w = display ? WIDTH * 2 : WIDTH;
    const UINT h = display ? HEIGHT * 2 : HEIGHT;
    const auto put = [&](const std::vector<float>& texels) { return Texture(w, h, FLOATS, display ? Display(texels).data() : texels.data()); };
    return std::array<ComPtr<ID3D11ShaderResourceView>, 6>{
        put(scene.normals), put(scene.channel2), put(scene.channel3), put(scene.depth), put(light),
        Texture(w, h, UINTS, display ? Display(scene.stencil).data() : scene.stencil.data())};
  };
  auto at_100 = view_textures(false, scene.light);
  // Part R needs neither (the display-size textures are most of this test's memory).
  std::array<ComPtr<ID3D11ShaderResourceView>, 6> at_100_black, at_50;
  if (whole_folder.empty()) {
    at_100_black = view_textures(false, black);
    if (!multisampled_alone) {
      at_50 = view_textures(true, scene.light);
    }
  }
  const auto bindings = [&](const std::array<ComPtr<ID3D11ShaderResourceView>, 6>& view) {
    return std::array<ID3D11ShaderResourceView*, 10>{view[0].Get(), view[1].Get(), view[2].Get(), view[3].Get(), environment.Get(),
                                                     shared_terrain.Get(), view[4].Get(), shared_ssao.Get(), view[5].Get(), shared_jitter.Get()};
  };
  const auto camera_100 = camera_for(WIDTH, HEIGHT);
  const auto camera_50 = camera_for(WIDTH * 2, HEIGHT * 2);

  // The add-on's settings (b13): SSR Quality 1, Effects at Output Resolution's share 1 (the game's look), the specular
  // occlusion whole (as the add-on writes it but under Path-Traced Reflection Occlusion), or SSR Quality 2.
  const auto settings_for = [&](float quality, float sharp = 0.f, float occlusion = 1.f) {
    std::vector<float> values(256 * 4, 0.f);
    values[ssr_quality] = quality;
    values[effects_share] = 1.f;
    values[sharp_reflections] = sharp;
    values[reflection_occlusion] = occlusion;
    return Constants(values.data(), static_cast<UINT>(values.size() * 4));
  };
  const auto settings = settings_for(1.f);
  const auto settings_2 = settings_for(2.f);
  const auto settings_sharp = settings_for(1.f, 1.f);
  const auto settings_half_occlusion = settings_for(1.f, 0.f, 0.5f);
  // Part H's measure: the game's reflections blur_x and its parameters (g_min_normal_dot 0.9, g_buffers_scale 1).
  ComPtr<ID3D11PixelShader> blur_x;
  if (const auto blur_code = ReadFile(game_folder + "\\0xAEA114D4.ps_4_0.cso"); !blur_code.empty()) {
    device->CreatePixelShader(blur_code.data(), blur_code.size(), nullptr, blur_x.GetAddressOf());
  }
  const std::array<float, 4> blur_values = {0.f, 0.9f, 0.f, 1.f};
  const auto blur_parameters = Constants(blur_values.data(), 16);
  // ssr00 / ssr01's blur step (o1.x) through effects_share 1: a few ulp off the game's.
  constexpr float BLUR_STEP = 1e-6f;

  if (!whole_folder.empty()) {
    const auto shader_at = [&](const std::string& path) {
      const auto code = ReadFile(path);
      ComPtr<ID3D11PixelShader> shader;
      if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) {
        std::printf("FAIL: shader not loaded: %s\n", path.c_str());
        std::exit(1);
      }
      return shader;
    };
    // The dull scene: roughness 0.9, a colour a pixel, water a quarter of the 16 x 16 tiles, everything drawn; t47: a quarter
    // of the tiles cut, a quarter without the mark (their light must not show), the rest traced.
    std::vector<float> normals = scene.normals, colours(WIDTH * HEIGHT * 4), marked(WIDTH * HEIGHT * 4);
    std::vector<uint32_t> drawn(WIDTH * HEIGHT * 4, 1u);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t at = (static_cast<size_t>(y) * WIDTH + x) * 4;
        const float kind = Hash(x / 16, y / 16, 20);
        for (UINT channel = 0; channel < 3; ++channel) {
          colours[at + channel] = 0.2f + 0.8f * Hash(x, y, 21 + channel);
          marked[at + channel] = (kind < 0.25f) ? 0.f : 0.05f + 4.f * Hash(x, y, 24 + channel);
        }
        normals[at + 3] = 0.1f;
        colours[at + 3] = (Hash(x / 16, y / 16, 27) < 0.25f) ? 4.f / 255.f : 0.f;
        marked[at + 3] = (kind >= 0.25f && kind < 0.5f) ? 0.f : 1.f;
      }
    }
    const std::vector<float> grey(WIDTH / 2 * HEIGHT / 2 * 4, 0.5f);
    const auto dull_normals = Texture(WIDTH, HEIGHT, FLOATS, normals.data());
    const auto dull_colours = Texture(WIDTH, HEIGHT, FLOATS, colours.data());
    const auto dull_stencil = Texture(WIDTH, HEIGHT, UINTS, drawn.data());
    const auto half_ssao = Texture(WIDTH / 2, HEIGHT / 2, FLOATS, grey.data());
    const auto whole_reflection = Texture(WIDTH, HEIGHT, FLOATS, marked.data());
    // R7's: the same with the mark 2 off the water, and on it too, as it is and black at the marks; R8's: a gloss byte every 15 pixels,
    // and rays' light everywhere.
    std::vector<float> with_material = marked;
    std::vector<float> over_ground = marked;
    std::vector<float> black_ground = marked;
    std::vector<float> glosses = normals;
    for (size_t at = 0; at < with_material.size(); at += 4) {
      if (marked[at + 3] > 0.5f && colours[at + 3] == 0.f) with_material[at + 3] = 2.f;
      glosses[at + 3] = static_cast<float>((at / 4 % WIDTH) / 15) / 255.f;
      if (marked[at + 3] <= 0.5f) continue;
      over_ground[at + 3] = black_ground[at + 3] = 2.f;
      std::fill_n(&black_ground[at], 3, 0.f);
    }
    const auto over_ground_reflection = Texture(WIDTH, HEIGHT, FLOATS, over_ground.data());
    const auto black_ground_reflection = Texture(WIDTH, HEIGHT, FLOATS, black_ground.data());
    const auto material_reflection = Texture(WIDTH, HEIGHT, FLOATS, with_material.data());
    const auto gloss_normals = Texture(WIDTH, HEIGHT, FLOATS, glosses.data());
    const std::vector<float> flat(4, 1.f);
    const auto flat_reflection = Texture(1, 1, FLOATS, flat.data());
    const auto dull_bindings = [&](ID3D11ShaderResourceView* ao) {
      return std::array<ID3D11ShaderResourceView*, 10>{dull_normals.Get(), at_100[1].Get(), dull_colours.Get(), at_100[3].Get(), environment.Get(),
                                                       shared_terrain.Get(), at_100[4].Get(), ao, dull_stencil.Get(), shared_jitter.Get()};
    };
    const auto rays_flags = [&](uint32_t water, uint32_t whole) {
      const std::array<uint32_t, 4> words = {water, whole, 0u, 0u};
      return Constants(words.data(), 16);
    };
    const auto same = [](const float* a, const float* b, size_t bytes) { return std::memcmp(a, b, bytes) == 0; };
    const auto game_x = shader_at(game_folder + "\\0xAEA114D4.ps_4_0.cso");
    const auto ours_x = shader_at(whole_folder + "\\x.cso");
    const auto camera_half = camera_for(WIDTH, HEIGHT, WIDTH / 2, HEIGHT / 2);

    struct Size {
      const char* name;
      const char* game;
      const char* pass;
      const char* game_y;
      const char* ours_y;
      UINT step;      // render pixels per pixel of the reflection pass
      bool all;       // R4 and the controls too
      UINT view = 1;  // the textures' size over the view's (R6: 2)
    };
    constexpr const char* GAME_Y = "\\0xEAF8F13B.ps_4_0.cso";
    constexpr const char* GAME_Y_HALF = "\\0x81D33CEF.ps_4_0.cso";
    for (const Size& size : {Size{"full size", "\\0x47D75349.ps_5_0.cso", "\\ssr01", GAME_Y, "\\y", 1u, true},
                             Size{"half size", "\\0x66006BEA.ps_5_0.cso", "\\ssr00", GAME_Y_HALF, "\\y_half", 2u, true},
                             Size{"full size 4.1", "\\0x0AC579F6.ps_4_1.cso", "\\ssr03", GAME_Y, "\\y", 1u, false},
                             Size{"half size 4.1", "\\0x485F33D7.ps_4_1.cso", "\\ssr02", GAME_Y_HALF, "\\y_half", 2u, false},
                             Size{"full size 4.0", "\\0xC8BD2B2F.ps_4_0.cso", "\\ssr05", GAME_Y, "\\y", 1u, false},
                             Size{"half size 4.0", "\\0x8E734BAA.ps_4_0.cso", "\\ssr04", GAME_Y_HALF, "\\y_half", 2u, false},
                             Size{"full size at 50%", "\\0x47D75349.ps_5_0.cso", "\\ssr01", GAME_Y, "\\y", 1u, false, 2u},
                             Size{"half size at 50%", "\\0x66006BEA.ps_5_0.cso", "\\ssr00", GAME_Y_HALF, "\\y_half", 2u, false, 2u}}) {
      const UINT width = WIDTH / size.step;
      const UINT height = HEIGHT / size.step;
      const UINT view_width = width / size.view;
      const UINT view_height = height / size.view;
      ID3D11Buffer* const camera = (size.view == 1u) ? camera_100.Get() : camera_half.Get();
      const float scale = 1.f / static_cast<float>(size.step);
      const auto game = shader_at(game_folder + size.game);
      const auto game_y = shader_at(game_folder + size.game_y);
      const auto ours_y = shader_at(whole_folder + size.ours_y + ".cso");
      const auto pass = [&](ID3D11PixelShader* shader, ID3D11ShaderResourceView* ao, float samples, int flags, ID3D11Buffer* rays,
                            ID3D11ShaderResourceView* reflection = nullptr) {
        const auto parameters = parameters_for(scale, samples, flags);
        if (reflection == nullptr && rays != nullptr) reflection = whole_reflection.Get();
        return Draw(shader, width, height, view_width, view_height, dull_bindings(ao), {camera, lighting_buffer.Get(), parameters.Get()},
                    (size.view == 1u) ? nullptr : render_scale.Get(), settings.Get(), nullptr, reflection, rays);
      };
      const std::array<float, 4> blur_words = {0.f, 0.9f, 0.f, scale};
      const auto blur_buffer = Constants(blur_words.data(), 16);
      // A picture of the pass (its view) on a texture of the pass's size, `rest` past the view (0: the game's clear).
      const auto on_texture = [&](const std::vector<float>& picture, float rest = 0.f) {
        if (size.view == 1u) return Texture(width, height, FLOATS, picture.data());
        std::vector<float> texels(static_cast<size_t>(width) * height * 4, rest);
        for (size_t y = 0; y < view_height; ++y) std::memcpy(&texels[y * width * 4], &picture[y * view_width * 4], view_width * 16);
        return Texture(width, height, FLOATS, texels.data());
      };
      // The two blurs: X over a reflection and its steps at the pass's size, Y over X's picture at full size.
      const auto first_blur = [&](ID3D11PixelShader* shader, const Targets& reflection, ID3D11Buffer* rays, ID3D11ShaderResourceView* traced = nullptr) {
        if (traced == nullptr && rays != nullptr) traced = whole_reflection.Get();
        const auto light = on_texture(reflection.o0);
        const auto steps = on_texture(reflection.o1);
        return Draw(shader, width, height, view_width, view_height, {dull_normals.Get(), light.Get(), steps.Get()}, {camera, blur_buffer.Get(), nullptr},
                    nullptr, settings.Get(), nullptr, traced, rays, (rays != nullptr) ? dull_colours.Get() : nullptr);
      };
      const auto second_blur = [&](ID3D11PixelShader* shader, ID3D11ShaderResourceView* light, const Targets& reflection, ID3D11Buffer* rays,
                                   float steps_rest = 0.f, ID3D11ShaderResourceView* traced = nullptr) {
        if (traced == nullptr && rays != nullptr) traced = whole_reflection.Get();
        const auto steps = on_texture(reflection.o1, steps_rest);
        std::array<ID3D11ShaderResourceView*, 10> textures = {dull_normals.Get(), dull_colours.Get(), light, steps.Get()};
        if (size.step == 2u) textures = {dull_normals.Get(), at_100[1].Get(), dull_colours.Get(), at_100[3].Get(), light, steps.Get()};
        return Draw(shader, WIDTH, HEIGHT, WIDTH / size.view, HEIGHT / size.view, textures, {camera, blur_buffer.Get(), nullptr}, nullptr,
                    settings.Get(), nullptr, traced, rays);
      };
      // The render pixel behind a pixel.
      const auto behind = [&](size_t pixel, UINT step) {
        const size_t row = pixel / (WIDTH / step / size.view);
        const size_t column = pixel % (WIDTH / step / size.view);
        const auto [x, y] = RenderPixel(column, row, step);
        return (y * WIDTH + x) * 4;
      };

      // The game's picture; at half size its full-size one with the half-size pass's samples (the game takes g_buffers_scale of
      // them) at the pixels the texels stand for.
      const auto games_pass = [&](ID3D11ShaderResourceView* ao, float samples, int flags) {
        if (size.step == 1u) return pass(game.Get(), ao, samples, flags, nullptr);
        const auto parameters = parameters_for(1.f, samples * scale, flags);
        return AtHalfSize(Draw(game.Get(), WIDTH, HEIGHT, WIDTH / size.view, HEIGHT / size.view, dull_bindings(ao),
                               {camera, lighting_buffer.Get(), parameters.Get()}, (size.view == 1u) ? nullptr : render_scale.Get(), settings.Get()),
                          WIDTH / size.view, HEIGHT / size.view);
      };
      const Targets games = games_pass(half_ssao.Get(), 24.f, 0);
      const Targets games_still = games_pass(half_ssao.Get(), 0.f, 0);
      const Targets games_white = games_pass(white_ssao.Get(), 0.f, 0);
      UINT marched = 0;
      for (size_t at = 0; at < games.o0.size(); at += 4) marched += same(&games.o0[at], &games_still.o0[at], 12) ? 0u : 1u;
      CHECK(marched > 0 || size.view != 1u, "%s: the game's march shows nowhere, R1's rows for it say nothing", size.name);

      // R1: pixels of `ours` off the bar; `ratio` the mean of o1.y over the right one at the marked pixels.
      const auto pass_errors = [&](const Targets& ours, bool water, double* ratio) {
        UINT errors = 0;
        double sum = 0.0;
        UINT count = 0;
        for (size_t pixel = 0; pixel < ours.o0.size() / 4; ++pixel) {
          const size_t at = pixel * 4;
          const size_t render = behind(pixel, size.step);
          const bool taken = water || colours[render + 3] == 0.f;
          const bool traced = taken && marked[render + 3] > 0.5f;
          const float* light = games.o0.data() + at;
          if (traced) {
            light = &marked[render];
          } else if (taken) {
            light = &games_still.o0[at];
          }
          const float factor = (traced ? games_white : games).o1[at + 1];
          const bool right = same(&ours.o0[at], light, 12) && same(&ours.o1[at + 1], &factor, 4) && std::fabs(ours.o1[at] - games.o1[at]) <= BLUR_STEP;
          errors += right ? 0u : 1u;
          if (traced && colours[render + 3] == 0.f && factor > 0.f) {
            sum += ours.o1[at + 1] / factor;
            ++count;
          }
        }
        *ratio = sum / std::max(count, 1u);
        return errors;
      };
      // R2: pixels of the two blurs off the bar, the reflection pass's picture and factor being `ours`.
      struct BlurErrors {
        UINT first, traced, cut, others;
        UINT shore;      // the water, both blurs
        UINT met;        // of it, where the second blur's taps give the cut pixels more than a tenth
        double largest;  // the largest relative gap at a traced pixel
      };
      // The lit pixels of a picture as 1, the others 0; and its brightest value.
      const auto lit_pixels = [](const Targets& picture, float* brightest) {
        Targets lit = {.o0 = picture.o0};
        *brightest = 0.f;
        for (size_t at = 0; at < lit.o0.size(); at += 4) {
          const float value = std::max({picture.o0[at], picture.o0[at + 1], picture.o0[at + 2]});
          *brightest = std::max(*brightest, value);
          std::fill_n(&lit.o0[at], 3, (value != 0.f) ? 1.f : 0.f);
        }
        return lit;
      };
      const auto blur_errors = [&](ID3D11PixelShader* x, ID3D11PixelShader* y, const Targets& ours, const Targets& right, ID3D11Buffer* rays) {
        BlurErrors errors = {};
        const Targets first = first_blur(x, ours, rays);
        const Targets games_first = first_blur(game_x.Get(), ours, nullptr);
        // The water's bar: ours x the lit pixels' share against the game's result with the cut ones in (R2 above). The share comes
        // from the game's own shader on the lit pixels as 1, `whole` the same with no cut pixel.
        const auto shore_off = [](const float* picture, const float* games, const float* share, const float* whole, float brightest) {
          bool off = false;
          for (size_t channel = 0; channel < 3; ++channel) {
            const double part = (whole[channel] > 0.f) ? static_cast<double>(share[channel]) / whole[channel] : 1.0;
            off = off || !(std::fabs(picture[channel] * part - games[channel]) <= whole[channel] * brightest / 64.0);
          }
          return off;
        };
        float brightest = 0.f;
        {
          const Targets lit = lit_pixels(ours, &brightest);
          const Targets share = first_blur(game_x.Get(), {.o0 = lit.o0, .o1 = ours.o1}, nullptr);
          constexpr std::array<float, 3> WHOLE = {1.f, 1.f, 1.f};
          for (size_t pixel = 0; pixel < first.o0.size() / 4; ++pixel) {
            const size_t at = pixel * 4;
            if (colours[behind(pixel, size.step) + 3] == 0.f) continue;
            errors.shore += shore_off(&first.o0[at], &games_first.o0[at], &share.o0[at], WHOLE.data(), brightest) ? 1u : 0u;
          }
        }
        for (size_t pixel = 0; pixel < first.o0.size() / 4; ++pixel) {
          const size_t render = behind(pixel, size.step);
          if (colours[render + 3] != 0.f) continue;
          errors.first += same(&first.o0[pixel * 4], (marked[render + 3] > 0.5f) ? &marked[render] : &games_first.o0[pixel * 4], 12) ? 0u : 1u;
        }
        const auto light = on_texture(first.o0);
        const Targets second = second_blur(y, light.Get(), ours, rays);
        const Targets games_second = second_blur(game_y.Get(), light.Get(), ours, nullptr);
        {
          const Targets lit = lit_pixels(first, &brightest);
          const Targets share = second_blur(game_y.Get(), on_texture(lit.o0).Get(), ours, nullptr);
          const Targets whole = second_blur(game_y.Get(), flat_reflection.Get(), ours, nullptr);
          for (size_t at = 0; at < second.o0.size(); at += 4) {
            if (colours[behind(at / 4, 1u) + 3] == 0.f) continue;
            errors.shore += shore_off(&second.o0[at], &games_second.o0[at], &share.o0[at], &whole.o0[at], brightest) ? 1u : 0u;
            errors.met += (share.o0[at + 1] < 0.9f * whole.o0[at + 1]) ? 1u : 0u;
          }
        }
        // Half size: the rays' light takes no occlusion, so none of a neighbour's between the texels, nor of what is past the view.
        Targets open = {.o1 = right.o1};
        for (size_t at = 1; size.step == 2u && at < open.o1.size(); at += 4) open.o1[at] = 1.f;
        const Targets factor = second_blur(game_y.Get(), flat_reflection.Get(), open, nullptr, 1.f);
        for (size_t pixel = 0; pixel < second.o0.size() / 4; ++pixel) {
          const size_t at = pixel * 4;
          const size_t render = behind(pixel, 1u);
          if (colours[render + 3] != 0.f) continue;
          if (marked[render + 3] <= 0.5f) {
            errors.others += same(&second.o0[at], &games_second.o0[at], 12) ? 0u : 1u;
            continue;
          }
          bool off = false;
          for (size_t channel = 0; channel < 3; ++channel) {
            const double expected = static_cast<double>(marked[render + channel]) * factor.o0[at + channel];
            const double gap = std::fabs(second.o0[at + channel] - expected);
            if (expected > 0.0) errors.largest = std::max(errors.largest, gap / expected);
            off = off || !(gap <= expected / 1024.0);
          }
          const bool is_cut = marked[render] == 0.f;
          errors.cut += (is_cut && off) ? 1u : 0u;
          errors.traced += (!is_cut && off) ? 1u : 0u;
        }
        return errors;
      };

      const auto ours_pass = shader_at(whole_folder + size.pass + ".cso");
      double ratio = 0.0;
      for (const bool water : {true, false}) {
        if (!water && size.view != 1u) continue;
        const auto rays = rays_flags(water ? 1u : 0u, 1u);
        const Targets ours = pass(ours_pass.Get(), half_ssao.Get(), 24.f, 0, rays.Get());
        const UINT errors = pass_errors(ours, water, &ratio);
        std::printf("R %s, the water's rays %s: R1 %u of %zu pixels off, o1.y x %.4f of the white AO's at the traced pixels\n", size.name,
                    water ? "on" : "off", errors, ours.o0.size() / 4, ratio);
        CHECK(errors == 0, "%s: the reflection pass is off its bar", size.name);
        const BlurErrors blurs = blur_errors(ours_x.Get(), ours_y.Get(), ours, ours, rays.Get());
        std::printf("R %s, the water's rays %s: R2 off: first blur %u, second: traced %u (largest gap %.6f), cut %u, others %u; "
                    "the game's water %u (its taps meet cut pixels at %u)\n",
                    size.name, water ? "on" : "off", blurs.first, blurs.traced, blurs.largest, blurs.cut, blurs.others, blurs.shore, blurs.met);
        CHECK(blurs.first + blurs.traced + blurs.cut + blurs.others + blurs.shore == 0, "%s: the blurs are off their bar", size.name);
        if (size.view != 1u) {
          const BlurErrors share_blurs = blur_errors(shader_at(whole_folder + "\\x.share.cso").Get(), shader_at(whole_folder + size.ours_y + ".share.cso").Get(),
                                                     ours, ours, rays.Get());
          std::printf("R %s CONTROL, t47 read at twice the place: R2 first blur %u, second: traced %u off\n", size.name, share_blurs.first, share_blurs.traced);
          CHECK(share_blurs.first > 0 && share_blurs.traced > 0, "%s: t47 at twice the place is not caught", size.name);
        }
        if (!size.all) continue;
        if (!water) {
          CHECK(blurs.met >= 1000, "%s: the water's taps meet too few cut pixels", size.name);
          const BlurErrors empty = blur_errors(shader_at(whole_folder + "\\x.empty.cso").Get(), shader_at(whole_folder + size.ours_y + ".empty.cso").Get(), ours,
                                               ours, rays.Get());
          std::printf("R %s CONTROL, the cut pixels left in the water's taps: R2 the game's water %u off\n", size.name, empty.shore);
          CHECK(empty.shore > 0, "%s: the cut pixels in the water's taps are not caught", size.name);
          continue;
        }
        if (size.step == 2u) {
          const BlurErrors occluded = blur_errors(ours_x.Get(), shader_at(whole_folder + size.ours_y + ".occlusion.cso").Get(), ours, ours, rays.Get());
          std::printf("R %s CONTROL, the occlusion on the rays' light: R2 traced %u off (largest gap %.4f)\n", size.name, occluded.traced, occluded.largest);
          CHECK(occluded.traced > 0, "%s: the occlusion on the rays' light is not caught", size.name);
        }

        const auto limit = shader_at(whole_folder + size.pass + ".limit.cso");
        const Targets limited = pass(limit.Get(), half_ssao.Get(), 24.f, 0, rays.Get());
        const UINT limit_errors = pass_errors(limited, water, &ratio);
        const BlurErrors limit_blurs = blur_errors(ours_x.Get(), ours_y.Get(), limited, ours, rays.Get());
        std::printf("R %s CONTROL, the 0.75 test left in: R1 %u off, o1.y x %.4f; R2 traced %u off (largest gap %.4f)\n", size.name, limit_errors, ratio,
                    limit_blurs.traced, limit_blurs.largest);
        // At half size the second blur takes no occlusion on the rays' light: the fault shows in o1.y alone.
        CHECK(limit_errors > 0 && std::fabs(ratio - 0.5) < 1e-3 && (limit_blurs.traced > 0) == (size.step == 1u), "%s: the 0.75 test left in is not caught",
              size.name);
        const BlurErrors stock_blurs = blur_errors(game_x.Get(), game_y.Get(), ours, ours, rays.Get());
        std::printf("R %s CONTROL, the game's 9 taps: R2 first blur %u, second: traced %u, cut %u off\n", size.name, stock_blurs.first,
                    stock_blurs.traced, stock_blurs.cut);
        CHECK(stock_blurs.first > 0 && stock_blurs.traced > 0 && stock_blurs.cut > 0, "%s: the game's 9 taps are not caught", size.name);
        const auto mark = shader_at(whole_folder + size.pass + ".mark.cso");
        const UINT mark_errors = pass_errors(pass(mark.Get(), half_ssao.Get(), 24.f, 0, rays.Get()), water, &ratio);
        std::printf("R %s CONTROL, the mark ignored: R1 %u off\n", size.name, mark_errors);
        CHECK(mark_errors > 0, "%s: the ignored mark is not caught", size.name);
      }

      if (size.view != 1u) continue;

      // R3.
      const auto rays = rays_flags(1u, 1u);
      for (const int flags : {4, 8, 16}) {
        const Targets stock = games_pass(half_ssao.Get(), 24.f, flags);
        const UINT errors = Differ(pass(ours_pass.Get(), half_ssao.Get(), 24.f, flags, rays.Get()), stock, BLUR_STEP);
        std::printf("R %s, g_flags %d: R3 %u pixels off the game's\n", size.name, flags, errors);
        CHECK(errors == 0, "%s: g_flags %d does not give the game's bytes", size.name, flags);
        if (!size.all) continue;
        const UINT caught = Differ(pass(shader_at(whole_folder + size.pass + ".flags.cso").Get(), half_ssao.Get(), 24.f, flags, rays.Get()), stock, BLUR_STEP);
        std::printf("R %s, g_flags %d CONTROL, g_flags ignored: %u\n", size.name, flags, caught);
        CHECK(caught > 0, "%s: g_flags ignored is not caught", size.name);
      }

      // R5.
      const auto today = shader_at(whole_folder + size.pass + ".today.cso");
      {
        const Targets unbound = pass(ours_pass.Get(), half_ssao.Get(), 24.f, 0, nullptr);
        const UINT today_errors = Differ(unbound, pass(today.Get(), half_ssao.Get(), 24.f, 0, nullptr));
        const UINT game_errors = Differ(unbound, games, BLUR_STEP);
        if (size.step == 2u) {
          const UINT corner = Differ(unbound, pass(game.Get(), half_ssao.Get(), 24.f, 0, nullptr), BLUR_STEP);
          std::printf("R %s CONTROL, the game's own half-size pass, on the corner of 4 pixels: %u off\n", size.name, corner);
          CHECK(corner > 0, "%s: the corner of 4 pixels is not caught", size.name);
        }
        const Targets first = first_blur(ours_x.Get(), games, nullptr);
        const UINT first_errors = Differ(first, first_blur(game_x.Get(), games, nullptr));
        const auto light = on_texture(first.o0);
        const UINT second_errors = Differ(second_blur(ours_y.Get(), light.Get(), games, nullptr), second_blur(game_y.Get(), light.Get(), games, nullptr));
        std::printf("R %s, nothing bound: R5 the pass %u pixels off today's, %u off the game's; the blurs %u and %u off the game's\n", size.name, today_errors,
                    game_errors, first_errors, second_errors);
        CHECK(today_errors + game_errors + first_errors + second_errors == 0, "%s: the rays off are not the game's picture", size.name);
      }
      if (!size.all) continue;

      // R7.
      {
        const auto flags = rays_flags(1u, 3u);
        Targets right = pass(ours_pass.Get(), half_ssao.Get(), 24.f, 0, flags.Get());
        for (size_t pixel = 0; pixel < right.o0.size() / 4; ++pixel) {
          if (with_material[behind(pixel, size.step) + 3] == 2.f) std::fill_n(&right.o0[pixel * 4], 3, 0.f);
        }
        const UINT errors = Differ(pass(ours_pass.Get(), half_ssao.Get(), 24.f, 0, flags.Get(), material_reflection.Get()), right);
        const auto share = shader_at(whole_folder + size.pass + ".material.cso");
        const UINT caught = Differ(pass(share.Get(), half_ssao.Get(), 24.f, 0, flags.Get(), material_reflection.Get()), right);
        std::printf("R %s, the mark 2: R7 %u pixels off the mark 1's without the marked light; CONTROL, taken for a share: %u\n", size.name, errors, caught);
        CHECK(errors == 0, "%s: the mark 2 changes the reflection pass", size.name);
        CHECK(caught > 0, "%s: the mark 2 taken for a share is not caught", size.name);

        const auto water_off = rays_flags(0u, 3u);
        const auto water_changed = [&](ID3D11PixelShader* pass_shader, ID3D11PixelShader* x, ID3D11PixelShader* y) {
          const auto picture = [&](ID3D11ShaderResourceView* traced) {
            const Targets reflection = pass(pass_shader, half_ssao.Get(), 24.f, 0, water_off.Get(), traced);
            const Targets first = first_blur(x, reflection, water_off.Get(), traced);
            return second_blur(y, on_texture(first.o0).Get(), reflection, water_off.Get(), 0.f, traced);
          };
          const Targets lit = picture(over_ground_reflection.Get());
          const Targets black = picture(black_ground_reflection.Get());
          UINT changed = 0;
          for (size_t at = 0; at < lit.o0.size(); at += 4) {
            changed += (colours[at + 3] != 0.f && !same(&lit.o0[at], &black.o0[at], 12)) ? 1u : 0u;
          }
          return changed;
        };
        const auto ground_y = shader_at(whole_folder + size.ours_y + ".ground.cso");
        const UINT reached = water_changed(ours_pass.Get(), ours_x.Get(), ours_y.Get());
        const UINT from_pass = water_changed(share.Get(), ours_x.Get(), ours_y.Get());
        const UINT from_blur = water_changed(ours_pass.Get(), shader_at(whole_folder + "\\x.material.cso").Get(), ours_y.Get());
        const UINT from_mark = water_changed(ours_pass.Get(), ours_x.Get(), ground_y.Get());
        std::printf("R %s, the water's own reflection beside and over the mark 2: R7 %u pixels changed by the marked light; CONTROL, it left in the pass %u, in the "
                    "first blur %u, the mark taken on the water by the second blur %u\n",
                    size.name, reached, from_pass, from_blur, from_mark);
        CHECK(reached == 0, "%s: the marked light reaches the water's own reflection", size.name);
        CHECK(from_pass > 0 && from_blur > 0 && from_mark > 0, "%s: marked light in the water's own reflection is not caught", size.name);
      }

      // R8.
      {
        const auto parameters = parameters_for(scale);
        const auto factors = [&](const char* variant, ID3D11ShaderResourceView* ao, ID3D11Buffer* flags) {
          auto textures = dull_bindings(ao);
          textures[0] = gloss_normals.Get();
          return Draw(shader_at(whole_folder + size.pass + variant).Get(), width, height, width, height, textures,
                      {camera_100.Get(), lighting_buffer.Get(), parameters.Get()}, nullptr, settings.Get(), nullptr,
                      (flags != nullptr) ? whole_reflection.Get() : nullptr, flags);
        };
        const auto flags = rays_flags(0u, 2u);
        const Targets grey_ao = factors(".today.cso", half_ssao.Get(), nullptr);
        const Targets white_ao = factors(".today.cso", white_ssao.Get(), nullptr);
        const auto wrong_bytes = [&](const char* variant, std::array<UINT, 2>* seen) {
          const Targets split = factors(variant, half_ssao.Get(), flags.Get());
          std::array<bool, 256> wrong = {};
          for (size_t pixel = 0; pixel < split.o1.size() / 4; ++pixel) {
            const size_t at = pixel * 4 + 1;
            const size_t render = behind(pixel, size.step);
            if (colours[render + 3] != 0.f || !(white_ao.o1[at] > grey_ao.o1[at])) continue;
            const size_t byte = render / 4 % WIDTH / 15;
            const double gloss = static_cast<double>(byte) / 255.0;
            const double roughness = 1.0 - ((gloss <= 0.0031308) ? (12.92 * gloss) : (1.055 * std::pow(gloss, 1.0 / 2.4) - 0.055));
            const double lobe = (roughness < 0.05) ? 0.0 : std::max(roughness, 0.08);  // the guide's, the narrowest lobe 0.0064
            const bool traced = std::round(lobe * 255.0) / 255.0 <= 0.75;
            wrong[byte] = wrong[byte] || split.o1[at] != (traced ? white_ao : grey_ao).o1[at];
            ++(*seen)[traced ? 1 : 0];
          }
          return static_cast<UINT>(std::ranges::count(wrong, true));
        };
        std::array<UINT, 2> seen = {};
        const UINT errors = wrong_bytes(".cso", &seen);
        std::array<UINT, 2> control_seen = {};
        const UINT caught = wrong_bytes(".gloss.cso", &control_seen);
        std::printf("R %s, the split behind Squared Lobe: R8 %u of 256 gloss bytes off the helper's choice (%u pixels traced, %u not); CONTROL, the "
                    "game's own roughness: %u\n", size.name, errors, seen[1], seen[0], caught);
        CHECK(errors == 0 && seen[0] >= 10000 && seen[1] >= 10000, "%s: the picture and the helper split at another gloss", size.name);
        CHECK(caught == 51, "%s: the game's own roughness against the limit: %u bytes, not the 51 from 13 to 63", size.name, caught);
      }

      // R4.
      const auto unwhole = shader_at(whole_folder + size.pass + ".unwhole.cso");
      const auto split_parameters = parameters_for(scale);
      UINT caught = 0;
      for (const bool dull : {true, false}) {
        for (const bool occluded : {true, false}) {
          for (const uint32_t water : {1u, 0u}) {
            const auto flags = rays_flags(water, 0u);
            const auto split = [&](ID3D11PixelShader* shader) {
              return Draw(shader, width, height, width, height, dull ? dull_bindings(half_ssao.Get()) : bindings(at_100),
                          {camera_100.Get(), lighting_buffer.Get(), split_parameters.Get()}, nullptr, settings.Get(),
                          occluded ? specular_occlusion.Get() : nullptr, rays_reflection.Get(), flags.Get());
            };
            const Targets before = split(today.Get());
            const UINT errors = Differ(split(ours_pass.Get()), before);
            caught += Differ(split(unwhole.Get()), before);
            std::printf("R %s, b10.y 0, %s, t46 %s, the water's rays %s: R4 %u pixels off today's\n", size.name, dull ? "roughness 0.9" : "0 to 0.4",
                        occluded ? "bound" : "unbound", water != 0u ? "on" : "off", errors);
            CHECK(errors == 0, "%s: b10.y 0 is not today's picture", size.name);
          }
        }
      }
      std::printf("R %s CONTROL, b10.y ignored: R4 %u pixels off\n", size.name, caught);
      CHECK(caught > 0, "%s: b10.y ignored is not caught", size.name);
    }
    std::printf("peak private bytes %.2f GB\n%s (part R)\n", tw_test::PrivateGb(true), failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
  }

  struct Pair {
    const char* name;
    const char* game;
    const char* replacement;
    bool multisampled;
    bool occlusion;  // reads Ray-Traced Specular Occlusion (t46): part F
  };
  constexpr std::array<Pair, 10> PAIRS = {{
      {"ssr00 sm_5_0 standard", "0x66006BEA.ps_5_0.cso", "0x66006BEA.cso", false, true},
      {"ssr01 sm_5_0 full_res", "0x47D75349.ps_5_0.cso", "0x47D75349.cso", false, true},
      {"ssr02 sm_4_1 standard", "0x485F33D7.ps_4_1.cso", "0x485F33D7.cso", false, false},
      {"ssr03 sm_4_1 full_res", "0x0AC579F6.ps_4_1.cso", "0x0AC579F6.cso", false, false},
      {"ssr04 sm_4_0 standard", "0x8E734BAA.ps_4_0.cso", "0x8E734BAA.cso", false, false},
      {"ssr05 sm_4_0 full_res", "0xC8BD2B2F.ps_4_0.cso", "0xC8BD2B2F.cso", false, false},
      {"ssr06 sm_5_0 standard MSAA", "0x5724C43A.ps_5_0.cso", "0x5724C43A.cso", true, false},
      {"ssr06 sm_4_1 standard MSAA", "0x1469E169.ps_4_1.cso", "0x1469E169.cso", true, false},
      {"ssr07 sm_5_0 full_res MSAA", "0x42F48C08.ps_5_0.cso", "0x42F48C08.cso", true, false},
      {"ssr07 sm_4_1 full_res MSAA", "0x97F6C9FC.ps_4_1.cso", "0x97F6C9FC.cso", true, false},
  }};
  // The game's MSAA: the view's G-buffer, light buffer and stencil multisampled (t3-t8 of its builds), made at the first
  // MSAA pair; the single-sampled views go then (the MSAA pairs come last), so both sets are never held at 4K at once.
  static_assert(std::ranges::is_partitioned(PAIRS, [](const Pair& pair) { return !pair.multisampled; }));
  const auto multisampled = [&](const std::array<ComPtr<ID3D11ShaderResourceView>, 6>& view) {
    std::array<ComPtr<ID3D11ShaderResourceView>, 6> copies;
    for (size_t index = 0; index < 6; ++index) copies[index] = Multisampled(view[index].Get(), index == 5 ? UINTS : FLOATS);
    return copies;
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, 6> ms_100, ms_100_black;
  const auto ms_bindings = [&](const std::array<ComPtr<ID3D11ShaderResourceView>, 6>& view) {
    return std::array<ID3D11ShaderResourceView*, 10>{environment.Get(), shared_terrain.Get(), shared_ssao.Get(), view[0].Get(), view[1].Get(),
                                                     view[2].Get(), view[3].Get(), view[4].Get(), view[5].Get(), shared_jitter.Get()};
  };
  // B's GPU control of missed discards: a view-size stencil of all 1 (nothing discarded; the Load stays in the view at
  // both scales).
  ComPtr<ID3D11ShaderResourceView> all_drawn_stencil;
  {
    std::vector<uint32_t> ones(WIDTH * HEIGHT * 4, 0u);
    for (size_t texel = 0; texel < WIDTH * HEIGHT; ++texel) ones[texel * 4 + 1] = 1u;
    all_drawn_stencil = Texture(WIDTH, HEIGHT, UINTS, ones.data());
  }
  // Part M's: the AO (random, and 1 everywhere) at the render pixels, no environment and no terrain.
  constexpr UINT RANDOM_AO_SALT = 28;
  ComPtr<ID3D11ShaderResourceView> random_ao, open_ao, black_environment, black_terrain;
  // B's rows on the GPU, and those passed on the smoke bar alone (B's pixels apart).
  int b_rows = 0;
  int smoke_only = 0;
  for (const Pair& pair : PAIRS) {
    if (multisampled_alone && !pair.multisampled) continue;
    std::printf("  memory before %s: peak private bytes %.2f GB\n", pair.name, tw_test::PrivateGb(true));
    if (pair.multisampled && !ms_100[0]) {
      at_50 = {};
      context->Flush();
      ms_100 = multisampled(at_100);
      at_100 = {};
      context->Flush();
      ms_100_black = multisampled(at_100_black);
      at_100_black = {};
      context->Flush();
    }
    const auto game_code = ReadFile(game_folder + "\\" + pair.game);
    const auto replacement_code = ReadFile(built_folder + "\\" + pair.replacement);
    ComPtr<ID3D11PixelShader> game;
    ComPtr<ID3D11PixelShader> replacement;
    if (game_code.empty() || replacement_code.empty()
        || FAILED(device->CreatePixelShader(game_code.data(), game_code.size(), nullptr, game.GetAddressOf()))
        || FAILED(device->CreatePixelShader(replacement_code.data(), replacement_code.size(), nullptr, replacement.GetAddressOf()))) {
      std::printf("FAIL %s: shaders not loaded (%s, %s)\n", pair.name, pair.game, pair.replacement);
      ++failures;
      continue;
    }
    for (const float buffers_scale : {1.f, 0.5f}) {
      if (whole_pixel && buffers_scale != 1.f && std::string_view(pair.name).ends_with(" standard")) {
        const auto full_parameters = parameters_for(1.f, 12.f);
        const auto half_parameters = parameters_for(0.5f);
        const std::array<ID3D11Buffer*, 3> full = {camera_100.Get(), lighting_buffer.Get(), full_parameters.Get()};
        const std::array<ID3D11Buffer*, 3> half_size = {camera_100.Get(), lighting_buffer.Get(), half_parameters.Get()};
        const Targets right = AtHalfSize(Draw(game.Get(), WIDTH, HEIGHT, WIDTH, HEIGHT, bindings(at_100), full, nullptr, settings.Get()), WIDTH, HEIGHT);
        const Targets ours = Draw(replacement.Get(), WIDTH / 2, HEIGHT / 2, WIDTH / 2, HEIGHT / 2, bindings(at_100), half_size, nullptr, settings.Get());
        const Targets corner = Draw(game.Get(), WIDTH / 2, HEIGHT / 2, WIDTH / 2, HEIGHT / 2, bindings(at_100), half_size, nullptr, settings.Get());
        const UINT off = Differ(right, ours, BLUR_STEP);
        const UINT caught = Differ(corner, ours, BLUR_STEP);
        std::printf("%s, half size, a texel a whole pixel: A' %u off the game's full-size picture there; CONTROL its own half-size pass: %u\n", pair.name, off, caught);
        CHECK(off == 0, "%s: half size is not the game's full-size picture at its pixels", pair.name);
        CHECK(caught > 0, "%s: the corner of 4 pixels is not caught", pair.name);
        continue;
      }
      const auto parameters = parameters_for(buffers_scale);
      const std::array<ID3D11Buffer*, 3> buffers_100 = {camera_100.Get(), lighting_buffer.Get(), parameters.Get()};
      const std::array<ID3D11Buffer*, 3> buffers_50 = {camera_50.Get(), lighting_buffer.Get(), parameters.Get()};
      const auto view_w = static_cast<UINT>(WIDTH * buffers_scale);
      const auto view_h = static_cast<UINT>(HEIGHT * buffers_scale);
      const auto scene_100 = pair.multisampled ? ms_bindings(ms_100) : bindings(at_100);
      const auto scene_black = pair.multisampled ? ms_bindings(ms_100_black) : bindings(at_100_black);
      const Targets game_100 = Draw(game.Get(), view_w, view_h, view_w, view_h, scene_100, buffers_100, nullptr, settings.Get());
      const Targets ours_100 = Draw(replacement.Get(), view_w, view_h, view_w, view_h, scene_100, buffers_100, nullptr, settings.Get());
      const Targets ours_quality_2 = Draw(replacement.Get(), view_w, view_h, view_w, view_h, scene_100, buffers_100, nullptr, settings_2.Get());
      const Targets game_black = Draw(game.Get(), view_w, view_h, view_w, view_h, scene_black, buffers_100, nullptr, settings.Get());
      UINT written = 0;
      for (size_t pixel = 0; pixel < game_100.o0.size() / 4; ++pixel) written += (game_100.o1[pixel * 4] != SENTINEL) ? 1u : 0u;
      const UINT reflecting = Differ(game_100, game_black);
      const UINT a = Differ(game_100, ours_100, pair.multisampled ? 0.f : BLUR_STEP);
      const UINT d = Differ(ours_100, ours_quality_2);
      CHECK(written > view_w * view_h / 2 && reflecting > written / 20, "%s: the scene exercises too little", pair.name);
      CHECK(a == 0, "%s: 100%% not the game's", pair.name);
      CHECK(d > 0, "%s: control D (SSR Quality 2) does not fail", pair.name);
      if (pair.multisampled) {
        std::printf("%s, g_buffers_scale %.1f: %u x %u pixels, %u drawn, %u reflect the light buffer; E 100%%: %u differ; CONTROL SSR "
                    "Quality 2: %u differ\n", pair.name, buffers_scale, view_w, view_h, written, reflecting, a, d);
        if (!whole_pixel) continue;
        // M.
        if (!random_ao) {
          std::vector<float> texels(WIDTH * HEIGHT * 4);
          for (UINT y = 0; y < HEIGHT; ++y) {
            for (UINT x = 0; x < WIDTH; ++x) texels[(static_cast<size_t>(y) * WIDTH + x) * 4] = Hash(x, y, RANDOM_AO_SALT);
          }
          random_ao = Texture(WIDTH, HEIGHT, FLOATS, texels.data());
          texels.assign(texels.size(), 1.f);
          open_ao = Texture(WIDTH, HEIGHT, FLOATS, texels.data());
          constexpr std::array<uint32_t, 4> BLACK = {};
          black_terrain = Texture(1, 1, FLOATS, BLACK.data());
          D3D11_TEXTURE2D_DESC black_desc = cube_desc;
          black_desc.Width = 1;
          black_desc.Height = 1;
          std::array<D3D11_SUBRESOURCE_DATA, 6> black_faces;
          black_faces.fill({.pSysMem = BLACK.data(), .SysMemPitch = 4});
          ComPtr<ID3D11Texture2D> black_cube;
          device->CreateTexture2D(&black_desc, black_faces.data(), black_cube.GetAddressOf());
          device->CreateShaderResourceView(black_cube.Get(), nullptr, black_environment.GetAddressOf());
          if (!random_ao || !open_ao || !black_terrain || !black_environment) {
            std::printf("FAIL setup: part M's textures\n");
            return 1;
          }
        }
        const auto occluded = [&](const std::array<ID3D11ShaderResourceView*, 10>& textures, ID3D11ShaderResourceView* ao) {
          return Draw(replacement.Get(), view_w, view_h, view_w, view_h, textures, buffers_100, nullptr, settings.Get(), ao);
        };
        // The drawn pixels, on the water or off it, where `test` (the pixel's place in the targets, t46 there) holds.
        const auto count = [&](bool water, const auto& test) {
          UINT pixels = 0;
          for (UINT y = 0; y < view_h; ++y) {
            for (UINT x = 0; x < view_w; ++x) {
              const size_t at = (static_cast<size_t>(y) * view_w + x) * 4;
              const auto texel_x = static_cast<UINT>((x + 0.5f) / buffers_scale);
              const auto texel_y = static_cast<UINT>((y + 0.5f) / buffers_scale);
              if (game_100.o1[at] == SENTINEL || (scene.channel3[(static_cast<size_t>(texel_y) * WIDTH + texel_x) * 4 + 3] != 0.f) != water) continue;
              pixels += test(at, Hash(texel_x, texel_y, RANDOM_AO_SALT)) ? 1u : 0u;
            }
          }
          return pixels;
        };
        const auto everywhere = [&](const auto& test) { return count(false, test) + count(true, test); };
        const UINT land = count(false, [](size_t, float) { return true; });
        const UINT lake = count(true, [](size_t, float) { return true; });
        UINT m_a = 0;
        UINT m_scene = 0;
        const Targets random_full = occluded(scene_100, random_ao.Get());
        {
          const Targets random_black = occluded(scene_black, random_ao.Get());
          const Targets open_black = occluded(scene_black, open_ao.Get());
          m_a = count(false, [&](size_t at, float ao) {
            for (size_t channel = at; channel < at + 3; ++channel) {
              const double expected = static_cast<double>(open_black.o0[channel]) * ao;
              if (!(std::fabs(random_black.o0[channel] - expected) <= std::fabs(expected) / 65536.0)) return true;
            }
            return false;
          });
          m_scene = count(false, [&](size_t at, float) { return std::memcmp(&random_black.o0[at], &random_full.o0[at], 12) != 0; });
        }
        UINT m_b = 0;
        {
          auto scene_dark = scene_100;
          scene_dark[0] = black_environment.Get();
          scene_dark[1] = black_terrain.Get();
          const Targets random_dark = occluded(scene_dark, random_ao.Get());
          const Targets open_dark = occluded(scene_dark, open_ao.Get());
          m_b = everywhere([&](size_t at, float) { return std::memcmp(&random_dark.o0[at], &open_dark.o0[at], 12) != 0; });
        }
        const UINT m_c = count(true, [&](size_t at, float) {
          return std::memcmp(&random_full.o0[at], &ours_100.o0[at], 12) != 0 || std::memcmp(&random_full.o1[at], &ours_100.o1[at], 8) != 0;
        });
        auto scene_white = scene_100;
        scene_white[2] = white_ssao.Get();
        const Targets white = occluded(scene_white, nullptr);
        const UINT m_e = everywhere([&](size_t at, float) { return std::memcmp(&random_full.o1[at + 1], &white.o1[at + 1], 4) != 0; });
        std::printf("%s, g_buffers_scale %.1f: M our AO at t46: off the water (a) %u, (b) %u, (c) %u of %u water pixels, (e) %u differ; the light "
                    "buffer shows in %u of %u pixels off the water\n", pair.name, buffers_scale, m_a, m_b, m_c, lake, m_e, m_scene, land);
        CHECK(m_a == 0, "%s, g_buffers_scale %.1f: M (a) the environment is not dimmed by the AO at its pixel", pair.name, buffers_scale);
        CHECK(m_b == 0, "%s, g_buffers_scale %.1f: M (b) the AO dims what the reflection met", pair.name, buffers_scale);
        CHECK(lake > 0 && m_c == 0, "%s, g_buffers_scale %.1f: M (c) the AO reaches the water", pair.name, buffers_scale);
        CHECK(m_e == 0, "%s, g_buffers_scale %.1f: M (e) the game's AO is still on the reflection", pair.name, buffers_scale);
        CHECK(m_scene >= land / 20 && land > 0, "%s, g_buffers_scale %.1f: M the scene exercises too little", pair.name, buffers_scale);
        continue;
      }
      const Targets ours_50 = Draw(replacement.Get(), view_w * 2, view_h * 2, view_w, view_h, bindings(at_50), buffers_50, render_scale.Get(), settings.Get());
      const Targets game_50 = Draw(game.Get(), view_w * 2, view_h * 2, view_w, view_h, bindings(at_50), buffers_50, render_scale.Get(), settings.Get());
      const UINT b = Differ(ours_100, ours_50);
      const UINT c = Differ(game_100, game_50);
      std::printf("%s, g_buffers_scale %.1f: %u x %u pixels, %u drawn, %u reflect the light buffer; A 100%%: %u differ; B 50%%: %u "
                  "differ; CONTROL C the game's at 50%%: %u differ; CONTROL D SSR Quality 2: %u differ\n",
                  pair.name, buffers_scale, view_w, view_h, written, reflecting, a, b, c, d);
      {
        // The written components (o0 xyz, o1 xy) not finite at 50% where 100%'s are; the pixels drawn (o1.x not the clear)
        // at one scale alone: a discard missed or added.
        UINT not_finite = 0;
        for (size_t pixel = 0; pixel < ours_100.o0.size() / 4; ++pixel) {
          for (size_t channel = 0; channel < 3; ++channel) {
            const size_t i = pixel * 4 + channel;
            not_finite += (!std::isfinite(ours_50.o0[i]) && std::isfinite(ours_100.o0[i])) ? 1u : 0u;
            not_finite += (channel < 2 && !std::isfinite(ours_50.o1[i]) && std::isfinite(ours_100.o1[i])) ? 1u : 0u;
          }
        }
        const auto discards_apart = [&](const Targets& at_50_targets) {
          UINT count = 0;
          for (size_t pixel = 0; pixel < ours_100.o1.size() / 4; ++pixel) {
            count += ((at_50_targets.o1[pixel * 4] == SENTINEL) != (ours_100.o1[pixel * 4] == SENTINEL)) ? 1u : 0u;
          }
          return count;
        };
        const UINT discards = discards_apart(ours_50);
        // CONTROLS: ours at 50% with the stencil t8 unbound (every pixel discarded) and all 1 (none discarded).
        const auto with_stencil = [&](ID3D11ShaderResourceView* stencil) {
          auto textures = bindings(at_50);
          textures[8] = stencil;
          return discards_apart(Draw(replacement.Get(), view_w * 2, view_h * 2, view_w, view_h, textures, buffers_50,
                                     render_scale.Get(), settings.Get()));
        };
        const UINT unbound_discards = with_stencil(nullptr);
        const UINT missed_discards = with_stencil(all_drawn_stencil.Get());
        std::printf("  B on the GPU: %u pixels differ (information), %u values not finite, %u pixels "
                    "drawn at one scale alone; CONTROLS t8 unbound: %u (%u drawn at 100%%), t8 all 1: %u (%u discarded)\n", b,
                    not_finite, discards, unbound_discards, written, missed_discards, view_w * view_h - written);
        CHECK(not_finite == 0, "%s: 50%% not finite where 100%% is (GPU smoke)", pair.name);
        CHECK(discards == 0, "%s: 50%% draws other pixels than 100%% (GPU smoke)", pair.name);
        CHECK(unbound_discards == written, "%s: CONTROL t8 unbound at 50%% not caught at the pixels 100%% draws", pair.name);
        CHECK(missed_discards == view_w * view_h - written, "%s: CONTROL t8 all 1 at 50%% not caught at the pixels 100%% "
              "discards", pair.name);
        b_rows += 1;
        smoke_only += (b != 0 && not_finite == 0 && discards == 0) ? 1 : 0;
      }
      CHECK(c > 0, "%s: control C does not fail", pair.name);
      if (!pair.occlusion) continue;
      // F: the AO's reflections under the specular occlusion.
      ComPtr<ID3D11PixelShader> older;
      if (const auto older_code = older_folder.empty() ? std::vector<char>() : ReadFile(older_folder + "\\" + pair.replacement);
          !older_code.empty()) {
        device->CreatePixelShader(older_code.data(), older_code.size(), nullptr, older.GetAddressOf());
      }
      auto scene_white = scene_100;
      scene_white[7] = white_ssao.Get();
      const Targets ours_occluded = Draw(replacement.Get(), view_w, view_h, view_w, view_h, scene_100, buffers_100, nullptr, settings.Get(),
                                         specular_occlusion.Get());
      const Targets ours_white = Draw(replacement.Get(), view_w, view_h, view_w, view_h, scene_white, buffers_100, nullptr, settings.Get());
      const Targets control_occluded = Draw(older ? older.Get() : game.Get(), view_w, view_h, view_w, view_h, scene_100, buffers_100, nullptr,
                                            settings.Get(), specular_occlusion.Get());
      const auto ao_differ = [](const Targets& x, const Targets& y) {
        UINT count = 0;
        for (size_t pixel = 0; pixel < x.o1.size() / 4; ++pixel) count += (std::memcmp(&x.o1[pixel * 4 + 1], &y.o1[pixel * 4 + 1], 4) != 0) ? 1u : 0u;
        return count;
      };
      const auto colour_differ = [](const Targets& x, const Targets& y) {
        UINT count = 0;
        for (size_t pixel = 0; pixel < x.o0.size() / 4; ++pixel) count += (std::memcmp(&x.o0[pixel * 4], &y.o0[pixel * 4], 12) != 0) ? 1u : 0u;
        return count;
      };
      const UINT f = ao_differ(ours_occluded, ours_white);
      const UINT dimmed = colour_differ(ours_occluded, ours_100);
      const UINT f_control = ao_differ(control_occluded, ours_white);
      std::printf("%s, g_buffers_scale %.1f: F specular occlusion: o1.y %u differ from the white AO's, o0 %u dimmed; CONTROL %s with "
                  "it: o1.y %u differ\n", pair.name, buffers_scale, f, dimmed, older ? "the older build" : "the game's", f_control);
      CHECK(f == 0, "%s: the AO still multiplies the reflection under the specular occlusion", pair.name);
      CHECK(dimmed > 0, "%s: the specular occlusion does not reach the environment", pair.name);
      CHECK(f_control > 0, "%s: control F does not fail", pair.name);
      // G: the rays' reflections in place of the march.
      const auto rays = [&](const std::array<ID3D11ShaderResourceView*, 10>& textures, ID3D11ShaderResourceView* reflection,
                            ID3D11Buffer* flags) {
        return Draw(replacement.Get(), view_w, view_h, view_w, view_h, textures, buffers_100, nullptr, settings.Get(), nullptr,
                    reflection, flags);
      };
      const UINT g = colour_differ(rays(scene_100, rays_reflection.Get(), water_flags.Get()),
                                   rays(scene_black, rays_reflection.Get(), water_flags.Get()));
      const UINT g_water = colour_differ(rays(scene_100, rays_reflection.Get(), nullptr), rays(scene_black, rays_reflection.Get(), nullptr));
      const UINT g_control = colour_differ(ours_100, Draw(replacement.Get(), view_w, view_h, view_w, view_h, scene_black, buffers_100,
                                                          nullptr, settings.Get()));
      UINT water = 0;
      for (UINT y = 0; y < view_h; ++y) {
        for (UINT x = 0; x < view_w; ++x) {
          const UINT at = (static_cast<UINT>(y / buffers_scale) * WIDTH + static_cast<UINT>(x / buffers_scale)) * 4;
          water += (scene.channel3[at + 3] != 0.f && scene.stencil[at + 1] == 1u) ? 1u : 0u;
        }
      }
      std::printf("%s, g_buffers_scale %.1f: G the rays' reflections: o0 %u differ with the light buffer black (the water's rays on); "
                  "%u without the water's (of %u water pixels); CONTROL without the rays: %u differ\n",
                  pair.name, buffers_scale, g, g_water, water, g_control);
      CHECK(g == 0, "%s: the march still reaches the picture under the rays' reflections", pair.name);
      CHECK(g_water <= water, "%s: more than the water keeps the march without the water's rays", pair.name);
      CHECK(g_control > 0, "%s: control G does not fail", pair.name);
      // H: Sharp Ray-Traced Reflections, against the build before the row.
      ComPtr<ID3D11PixelShader> reference;
      if (const auto reference_code = reference_folder.empty() ? std::vector<char>() : ReadFile(reference_folder + "\\" + pair.replacement);
          !reference_code.empty()) {
        device->CreatePixelShader(reference_code.data(), reference_code.size(), nullptr, reference.GetAddressOf());
      }
      const auto sharp_draw = [&](ID3D11PixelShader* shader, ID3D11Buffer* b13, ID3D11ShaderResourceView* reflection) {
        return Draw(shader, view_w, view_h, view_w, view_h, scene_100, buffers_100, nullptr, b13, nullptr, reflection, water_flags.Get());
      };
      const Targets off = sharp_draw(replacement.Get(), settings.Get(), rays_reflection.Get());
      const Targets on = sharp_draw(replacement.Get(), settings_sharp.Get(), rays_reflection.Get());
      const Targets off_no_rays = sharp_draw(replacement.Get(), settings.Get(), nullptr);
      const UINT h_off = reference ? Differ(off, sharp_draw(reference.Get(), settings.Get(), rays_reflection.Get())) : UINT_MAX;
      const UINT h_off_no_rays = reference ? Differ(off_no_rays, sharp_draw(reference.Get(), settings.Get(), nullptr)) : UINT_MAX;
      const UINT h_no_rays = Differ(sharp_draw(replacement.Get(), settings_sharp.Get(), nullptr), off_no_rays);
      UINT drawn = 0;
      UINT stepped = 0;
      UINT kept = 0;
      double before_sum = 0.0;
      double before_max = 0.0;
      double after_max = 0.0;
      for (size_t pixel = 0; pixel < off.o0.size() / 4; ++pixel) {
        if (off.o1[pixel * 4] == SENTINEL) continue;
        ++drawn;
        kept += (std::memcmp(&off.o0[pixel * 4], &on.o0[pixel * 4], 12) != 0 || off.o1[pixel * 4 + 1] != on.o1[pixel * 4 + 1]) ? 1u : 0u;
        if (off.o1[pixel * 4] == on.o1[pixel * 4]) continue;
        ++stepped;
        before_sum += off.o1[pixel * 4] * 1.9 + 0.1;
        before_max = std::max(before_max, off.o1[pixel * 4] * 1.9 + 0.1);
        after_max = std::max(after_max, on.o1[pixel * 4] * 1.9 + 0.1);
      }
      // The game's blur_x with each o1 over the board (100% only: its normals at the view's size), on the pixels whose step
      // changed.
      double blur_off = -1.0;
      double blur_on = -1.0;
      if (blur_x && buffers_scale == 1.f && stepped > 0) {
        std::vector<float> board(off.o0.size());
        for (UINT y = 0; y < view_h; ++y) {
          for (UINT x = 0; x < view_w; ++x) {
            for (UINT channel = 0; channel < 4; ++channel) board[(static_cast<size_t>(y) * view_w + x) * 4 + channel] = static_cast<float>((x / 8 + y / 8) % 2);
          }
        }
        const auto reflection = Texture(view_w, view_h, FLOATS, board.data());
        const auto blurred = [&](const Targets& targets) {
          const auto parameters_texture = Texture(view_w, view_h, FLOATS, targets.o1.data());
          const std::array<ID3D11ShaderResourceView*, 10> blur_textures = {at_100[0].Get(), reflection.Get(), parameters_texture.Get()};
          const std::array<ID3D11Buffer*, 3> blur_buffers = {camera_100.Get(), blur_parameters.Get(), nullptr};
          const Targets out = Draw(blur_x.Get(), view_w, view_h, view_w, view_h, blur_textures, blur_buffers, nullptr, nullptr);
          double sum = 0.0;
          for (size_t pixel = 0; pixel < off.o0.size() / 4; ++pixel) {
            if (off.o1[pixel * 4] == SENTINEL || off.o1[pixel * 4] == on.o1[pixel * 4]) continue;
            for (size_t channel = 0; channel < 3; ++channel) sum += std::fabs(out.o0[pixel * 4 + channel] - board[pixel * 4 + channel]);
          }
          return sum / (3.0 * stepped);
        };
        blur_off = blurred(off);
        blur_on = blurred(on);
      }
      const double before_mean = stepped > 0 ? before_sum / stepped : 0.0;
      std::printf("%s, g_buffers_scale %.1f: H Sharp Ray-Traced Reflections: off vs the build before it: %u differ with the rays, %u without; "
                  "on: the step changed in %u of %u drawn pixels (mean %.3f, max %.3f texels -> at most %.3f; the taps' reach +-%.2f, max "
                  "+-%.2f -> +-%.2f texels), o0 / o1.y changed in %u, without the rays %u differ; the game's blur_x over a checkerboard: "
                  "mean |blur - board| %.4f off, %.4f on\n",
                  pair.name, buffers_scale, h_off, h_off_no_rays, stepped, drawn, before_mean, before_max, after_max, 4.0 * before_mean + 0.5,
                  4.0 * before_max + 0.5, 4.0 * after_max + 0.5, kept, h_no_rays, blur_off, blur_on);
      CHECK(h_off == 0 && h_off_no_rays == 0, "%s: Sharp Ray-Traced Reflections off is not the build before it (or none given)", pair.name);
      CHECK(stepped > 0, "%s: control H (on) does not differ", pair.name);
      CHECK(kept == 0 && h_no_rays == 0, "%s: Sharp Ray-Traced Reflections changes more than the step where the rays reflect", pair.name);
      CHECK(blur_off < 0.0 || blur_on < blur_off, "%s: the blur is not narrower with Sharp Ray-Traced Reflections", pair.name);
      // I: Path-Traced Reflection Occlusion, against the build before it.
      ComPtr<ID3D11PixelShader> today;
      if (const auto today_code = today_folder.empty() ? std::vector<char>() : ReadFile(today_folder + "\\" + pair.replacement);
          !today_code.empty()) {
        device->CreatePixelShader(today_code.data(), today_code.size(), nullptr, today.GetAddressOf());
      }
      auto scene_path = scene_black;
      scene_path[7] = white_ssao.Get();
      const auto occlusion_draw = [&](ID3D11PixelShader* shader, const std::array<ID3D11ShaderResourceView*, 10>& textures, ID3D11Buffer* b13,
                                      ID3D11ShaderResourceView* occlusion) {
        return Draw(shader, view_w, view_h, view_w, view_h, textures, buffers_100, nullptr, b13, occlusion);
      };
      // The scene's and Path-Traced Ambient's, each with t46 unbound and bound.
      std::array<UINT, 4> i_today = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
      size_t draw = 0;
      for (const auto* textures : std::array<const std::array<ID3D11ShaderResourceView*, 10>*, 2>{&scene_100, &scene_path}) {
        for (ID3D11ShaderResourceView* occlusion : {static_cast<ID3D11ShaderResourceView*>(nullptr), specular_occlusion.Get()}) {
          if (today) i_today[draw] = Differ(occlusion_draw(replacement.Get(), *textures, settings.Get(), occlusion), occlusion_draw(today.Get(), *textures, settings.Get(), occlusion));
          ++draw;
        }
      }
      const Targets path_open = occlusion_draw(replacement.Get(), scene_path, settings.Get(), nullptr);
      const Targets path_whole = occlusion_draw(replacement.Get(), scene_path, settings.Get(), specular_occlusion.Get());
      const Targets path_half = occlusion_draw(replacement.Get(), scene_path, settings_half_occlusion.Get(), specular_occlusion.Get());
      const UINT i_control = Differ(path_half, path_whole);
      UINT measured = 0;
      UINT o1y_changed = 0;
      double power_sum = 0.0;
      double power_min = 1e9;
      double power_max = -1e9;
      double half_error = 0.0;
      double open_luminance = 0.0;
      double whole_luminance = 0.0;
      for (UINT y = 0; y < view_h; ++y) {
        for (UINT x = 0; x < view_w; ++x) {
          const size_t pixel = static_cast<size_t>(y) * view_w + x;
          if (path_open.o1[pixel * 4] == SENTINEL) continue;
          o1y_changed += (std::memcmp(&path_open.o1[pixel * 4 + 1], &path_whole.o1[pixel * 4 + 1], 4) != 0) ? 1u : 0u;
          // t46 at the render pixel the shader loads (v0 / g_buffers_scale); the water (drawn after the G-buffer the rays left
          // from, no water rays here) keeps the game's AO: left out.
          const auto texel_x = static_cast<UINT>((x + 0.5f) / buffers_scale);
          const auto texel_y = static_cast<UINT>((y + 0.5f) / buffers_scale);
          const size_t texel = (static_cast<size_t>(texel_y) * WIDTH + texel_x) * 4;
          if (scene.channel3[texel + 3] != 0.f && scene.stencil[texel + 1] == 1u) continue;
          const double t = open[texel];
          double reflection_open = 0.0;
          double reflection_whole = 0.0;
          double reflection_half = 0.0;
          for (size_t channel = 0; channel < 3; ++channel) {
            reflection_open += path_open.o0[pixel * 4 + channel] * path_open.o1[pixel * 4 + 1];
            reflection_whole += path_whole.o0[pixel * 4 + channel] * path_whole.o1[pixel * 4 + 1];
            reflection_half += path_half.o0[pixel * 4 + channel] * path_half.o1[pixel * 4 + 1];
          }
          open_luminance += reflection_open;
          whole_luminance += reflection_whole;
          if (reflection_open < 1e-4 || t > 0.95) continue;
          ++measured;
          const double power = std::log(reflection_whole / reflection_open) / std::log(t);
          power_sum += power;
          power_min = std::min(power_min, power);
          power_max = std::max(power_max, power);
          half_error = std::max(half_error, std::fabs(reflection_half / reflection_open - (0.5 + 0.5 * t)));
        }
      }
      std::printf("%s, g_buffers_scale %.1f: I Path-Traced Reflection Occlusion: at 1 vs the build before it: %u / %u differ (the scene's, "
                  "t46 unbound / bound), %u / %u (Path-Traced Ambient's); CONTROL 0.5: %u differ; under Path-Traced Ambient with t46: "
                  "the reflection = without x t46^%.4f (mean; %.4f - %.4f, %u pixels off the water), at 0.5 at most %.2e from 0.5 + "
                  "0.5 x t46, o1.y changed in %u; the reflections' sum %.1f -> %.1f\n",
                  pair.name, buffers_scale, i_today[0], i_today[1], i_today[2], i_today[3], i_control, measured > 0 ? power_sum / measured : 0.0,
                  power_min, power_max, measured, half_error, o1y_changed, open_luminance, whole_luminance);
      CHECK(i_today == (std::array<UINT, 4>{}), "%s: Path-Traced Reflection Occlusion at 1 is not the build before it (or none given)", pair.name);
      CHECK(i_control > 0, "%s: control I (0.5) does not differ", pair.name);
      CHECK(measured > 0 && std::fabs(power_sum / measured - 1.0) < 1e-3 && power_min > 0.99 && power_max < 1.01,
            "%s: the occlusion is not applied once", pair.name);
      CHECK(half_error < 1e-4 && o1y_changed == 0, "%s: the strength does not scale the occlusion alone", pair.name);
    }
  }
  std::printf("peak private bytes %.2f GB\n", tw_test::PrivateGb(true));
  std::printf("%s (B a smoke bar, %d of %d rows passed on it alone)\n", failures == 0 ? "PASS" : "FAIL", smoke_only, b_rows);
  return failures == 0 ? 0 : 1;
}
