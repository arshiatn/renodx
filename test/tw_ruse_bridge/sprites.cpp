// R.U.S.E.'s sprites under the rays' light (ray_tracing.hpp OnSpriteDraw, the generator's 13 shaders) on a D3D9 device with
// the game's flags (a pure one). argv[1] the census cso folder, argv[2] the folder of the generator's planted faults.
// The atlas as the game's trace draws it (2048 x 2048 of a surface cleared to 0.784, 0.275, 0.275, its 0x5734E57E and the
// copies after each layer, textures with the driver's levels, the recorded lights): a stiff copy, the same turned 120
// degrees (its view rows with it, so it stands the same), a batched one, leaves seen from behind, turned leaves, one that
// touches the right border, one with alpha 1, 0.8 and 0.6 in stripes. Then the whole atlas on one card (0x3232ADF9 /
// 0x160B4220) over a flat ground at 1, 1/3 and 1/11 of its size.
// The copies are drawn with the game's depth states: nearer or nothing, the blended ones without a write.
// The references are the GAME's shaders alone, same draws, same samplers: C0 the atlas without its ambient, A0 the atlas
// with ambient 1 and no other light (the card shows the albedo).
// A bar is an interval: the wanted value with every input at both ends of its rounding. Half an 8-bit step for each time a
// texel was rounded on its way (the layer's write, 0x5734E57E where alpha is below 1, each level); where ours reads another
// texture than the reference (s13), D3D9's 8-bit filter weights too: 1 / 256 of the texels' spread for each of u, v and the
// level. No percent. The guides are 32-bit floats, so the albedo ours read is known too: every copy is also judged exactly, the game's
// own card less (1 - x) x ambient x that albedo, plus its light, within the shaders' floats. The leaves are judged by that alone
// (their interval is printed): the game's own two blended atlases lie up to 2.2 steps from each other's sum there.
// s1. The light's texel neutral, with and without the layers: the game's pixels, equal bits.
// s2. x 0, light D: dec(ours) = dec(C0) + dec(A0) x D. The stripes (size 1): the same sum with the test's own colour for A0, which
//     this model's draw does not weigh by its alpha (A0 itself has the atlas's clear colour taken off there).
// s3. x 0.5, no light: the card of an atlas with half the ambient.
// s4. The guides at the card: the albedo as s2's; the normal within asin(sqrt(3) x roundings / 255 / coverage) of the mesh's,
//     by the transposed turn, then toward the viewer (1 + coverage for the leaves: the card rounds the shader's colour before the
//     blend too).
// s5. Water before and after the cards reads the reflection's texel (the recorded order: water first).
// s6. An atlas of 2 samples has no layers: the game's bits (the light's texel is neutral then, as the game's own anti-aliasing
//     leaves it), the guides under the card the ground's. The game's scissor stands after every layer's first draw.
// s7. The layers refused after a frame that had them: the game's bits, the guides under the card the ground's.
// s8. Path-Traced in a frame without rays (ShadeGround, no helper): s2 with the texel it made.
// Then a device reset and s2 again, and each planted fault, which must fail its own letters and none it can't reach.
#include "test/tw_ruse_bridge/scene.hpp"

#include <format>
#include <map>
#include <numbers>
#include <random>
#include <set>

namespace rays = ruse::ray_tracing;

using Colour = std::array<float, 3>;
using Four = std::array<float, 4>;
using Direction = std::array<double, 3>;

constexpr UINT ATLAS = 2048;  // the layer's viewport, the sprites' texture and here the frame
constexpr UINT SURFACE_WIDTH = 3840;
constexpr UINT SURFACE_HEIGHT = 2160;
constexpr float HDR_SCALE = 0.25f;  // HDRParam.y at the cards
constexpr float SHADOWED = 96.f / 255.f;  // the cards' share of layer 1
constexpr double KILLED = 0.1;  // 0x160B4220 leaves out a pixel covered less
constexpr Colour AMBIENT = {0.2f, 0.17f, 0.14f};
constexpr Colour SUN = {1.3f, 1.2787f, 1.1668f};
constexpr Colour SUN_DIRECTION = {-0.75f, -0.433f, -0.5f};
constexpr Colour BACK_LIGHT_1 = {0.25f, 0.1975f, 0.1451f};
constexpr Colour BACK_LIGHT_1_DIRECTION = {0.8365f, 0.2241f, -0.5f};
constexpr Colour BACK_LIGHT_2 = {0.f, 0.0667f, 0.1f};
constexpr Colour BACK_LIGHT_2_DIRECTION = {0.1105f, -0.0349f, -0.9933f};
constexpr Colour HAZE = {0.6f, 0.6f, 0.6f};
constexpr Colour BOUNCE = {0.25f, 0.2f, 0.15f};
constexpr Four CLEAR = {200.f / 255.f, 70.f / 255.f, 70.f / 255.f, 1.f};
constexpr D3DCOLOR GROUND_COLOUR = D3DCOLOR_ARGB(255, 51, 102, 25);
constexpr D3DCOLOR GROUND_ALBEDO = D3DCOLOR_ARGB(255, 102, 76, 51);
constexpr D3DCOLOR GROUND_NORMAL = D3DCOLOR_ARGB(255, 0, 0, 255);
constexpr D3DCOLOR REFLECTION = D3DCOLOR_ARGB(255, 40, 80, 160);
constexpr uint32_t CARD_SHADER = 0x160B4220;
constexpr uint32_t WATER_SHADER = 0x1;  // none of the add-on's tables holds it

struct Lights {
  Colour ambient = AMBIENT;
  float others = 1.f;  // the sun's and the back lights' share
};

struct Vertex {
  std::array<float, 3> position;
  std::array<float, 3> normal;
  std::array<float, 4> bones;
  std::array<float, 2> texel;
  std::array<float, 4> tile;
};

struct CardVertex {
  std::array<float, 3> position;
  std::array<float, 4> texel;
  std::array<float, 4> corner;
};

enum Copy : uint8_t { STIFF, TURNED, BATCHED, BEHIND, TURNED_LEAF, BORDER, STRIPES, COPIES };
constexpr std::array<const char*, COPIES> COPY_NAMES = {"stiff", "turned", "batched", "leaves from behind", "turned leaves", "border", "stripes"};
constexpr UINT TILE = 384;
struct Place {
  UINT x;
  UINT y;
};
constexpr std::array<Place, COPIES> PLACES = {{{40, 40}, {480, 40}, {920, 40}, {1360, 40}, {40, 500}, {ATLAS - TILE, 900}, {480, 500}}};
constexpr std::array<float, 3> STRIPE_ALPHAS = {1.f, 204.f / 255.f, 153.f / 255.f};
constexpr std::array<std::array<uint32_t, 3>, 3> STRIPE_COLOURS = {{{130, 100, 60}, {60, 140, 90}, {110, 80, 140}}};
constexpr std::array<uint32_t, 3> BORDER_COLOUR = {51, 128, 77};

struct CopyShaders {
  uint32_t first_vertex;  // layer 1's
  uint32_t first_pixel;
  uint32_t vertex;  // layer 2's
  uint32_t pixel;
  bool turned;
  bool batched;
  bool leaves;  // blended
};
constexpr CopyShaders STIFF_SHADERS = {0x2F82E03F, 0x4279957A, 0xCFCD91F6, 0xA5F4F8C5, false, false, false};
constexpr std::array<CopyShaders, COPIES> COPY_SHADERS = {{
    STIFF_SHADERS,
    {0x2F82E03F, 0x4279957A, 0xCFCD91F6, 0xA5F4F8C5, true, false, false},
    {0x310FD382, 0x4279957A, 0x1992D6A0, 0xA5F4F8C5, false, true, false},
    {0x36741B0B, 0x2B895C27, 0x5A32B9FA, 0x03D5EC61, false, true, true},
    {0x62F73109, 0x2B895C27, 0x71E62E26, 0x03D5EC61, true, false, true},
    STIFF_SHADERS,
    STIFF_SHADERS,
}};

// The atlas's camera: right, up and toward the viewer in the world, unit.
constexpr double HALF_ROOT = 0.70710678118654752;
constexpr std::array<Direction, 3> VIEW = {{{HALF_ROOT, -HALF_ROOT, 0}, {0.5 * HALF_ROOT, 0.5 * HALF_ROOT, 0.8660254037844386}, {-0.6123724356957945, -0.6123724356957945, 0.5}}};
// 120 degrees about the world's up: the rows of the game's c4 to c6.
constexpr std::array<Direction, 3> TURN = {{{-0.5, 0.8660254037844386, 0}, {-0.8660254037844386, -0.5, 0}, {0, 0, 1}}};

static double Dot(const Direction& a, const Direction& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
static Direction ByRows(const std::array<Direction, 3>& rows, const Direction& v) { return {Dot(rows[0], v), Dot(rows[1], v), Dot(rows[2], v)}; }
static Direction ByColumns(const std::array<Direction, 3>& rows, const Direction& v) {
  Direction result = {};
  for (size_t row = 0; row < 3; ++row) {
    for (size_t axis = 0; axis < 3; ++axis) result[axis] += rows[row][axis] * v[row];
  }
  return result;
}
// The mesh's world normal of a copy (flat): toward the viewer but for the leaves seen from behind.
static Direction MeshNormal(size_t copy) {
  const Direction seen = {0.36, 0.48, (copy == BEHIND) ? -0.8 : 0.8};  // right, up, toward the viewer
  return ByColumns(VIEW, seen);
}

static double Decode(double value) { return std::pow(std::max(value, 0.0), 2.2); }
static double Encode(double value) { return std::pow(std::max(value, 0.0), 1.0 / 2.2); }

// One picture of a card: its pixels alone.
struct Card {
  UINT size = 0;
  std::vector<Four> colour;  // as in the target; w: 1 - coverage
  std::vector<Four> albedo;
  std::vector<Four> normal;
};

struct Look {
  UINT size = ATLAS;
  bool anisotropic = false;
  float bias = -0.5f;
  float haze = 0.f;
  bool operator<(const Look& other) const { return std::tie(size, anisotropic, bias, haze) < std::tie(other.size, other.anisotropic, other.bias, other.haze); }
};

using Shaders = std::map<uint32_t, ComPtr<IUnknown>>;

// A planted fault that is a value (no build of its own).
enum class ValueFault : uint8_t { NONE, AMBIENT_LEFT, NO_BIAS };

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  REQUIRE(argc > 2);
  const std::string census = argv[1];
  const std::string faults = argv[2];
  const Devices devices = MakeDevices(D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE | D3DCREATE_FPU_PRESERVE);
  auto* host = devices.host.Get();
  mock::Device proxy_device;
  proxy_device.native = devices.proxy;
  renodx::utils::device_proxy::proxy_device_reshade = &proxy_device;
  struct HostDevice : mock::Device {
    IDirect3DDevice9Ex* host = nullptr;
    uint64_t get_native() const override { return reinterpret_cast<uint64_t>(host); }
    reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d9; }
  } host_device;
  host_device.host = host;
  GameList command_list;
  command_list.owner = &host_device;
  REQUIRE(SUCCEEDED(devices.d3d9->CheckDeviceFormat(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_POSTPIXELSHADER_BLENDING,
                                                    D3DRTYPE_TEXTURE, D3DFMT_A32B32G32R32F)));

  // Textures.
  const auto texture_of = [&](UINT width, UINT height, const std::vector<uint32_t>& pixels) {
    ComPtr<IDirect3DTexture9> upload;
    ComPtr<IDirect3DTexture9> texture;
    REQUIRE(SUCCEEDED(host->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, upload.GetAddressOf(), nullptr))
            && SUCCEEDED(host->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, texture.GetAddressOf(), nullptr)));
    D3DLOCKED_RECT locked = {};
    REQUIRE(SUCCEEDED(upload->LockRect(0, &locked, nullptr, 0)));
    for (UINT y = 0; y < height; ++y) {
      std::memcpy(static_cast<uint8_t*>(locked.pBits) + (y * locked.Pitch), pixels.data() + (size_t{y} * width), width * 4);
    }
    upload->UnlockRect(0);
    REQUIRE(SUCCEEDED(host->UpdateTexture(upload.Get(), texture.Get())));
    return texture;
  };
  // Albedo 0.1 to 0.55 in blocks of 8 texels, smooth between 0.2 and 0.5 in the right half; the leaves' alpha in blocks too.
  const auto pattern = [&](bool leaves) {
    std::mt19937 random(leaves ? 11 : 7);
    std::vector<uint32_t> blocks(48 * 48);
    for (uint32_t& block : blocks) {
      const auto channel = [&random] { return 26u + static_cast<uint32_t>(random() % 115u); };
      block = (channel() << 16) | (channel() << 8) | channel() | ((leaves ? 90u + static_cast<uint32_t>(random() % 166u) : 255u) << 24);
    }
    std::vector<uint32_t> pixels(size_t{TILE} * TILE);
    for (UINT y = 0; y < TILE; ++y) {
      for (UINT x = 0; x < TILE; ++x) {
        uint32_t& pixel = pixels[(size_t{y} * TILE) + x];
        pixel = blocks[(size_t{y / 8} * 48) + (x / 8)];
        if (x >= TILE / 2) {
          const auto wave = [](double at) { return static_cast<uint32_t>(std::lround(255.0 * (0.35 + (0.15 * std::sin(at))))); };
          pixel = (pixel & 0xFF000000u) | (wave(x * 0.05) << 16) | (wave(y * 0.04) << 8) | wave((x + y) * 0.03);
        }
      }
    }
    return texture_of(TILE, TILE, pixels);
  };
  std::vector<uint32_t> stripes(size_t{TILE} * TILE);
  for (size_t index = 0; index < stripes.size(); ++index) {
    const size_t stripe = (index % TILE) / (TILE / 3);
    const auto& colour = STRIPE_COLOURS[stripe];
    stripes[index] = (static_cast<uint32_t>(std::lround(255.f * STRIPE_ALPHAS[stripe])) << 24) | (colour[0] << 16) | (colour[1] << 8) | colour[2];
  }
  const auto one_colour = [&](uint32_t argb) { return texture_of(1, 1, {argb}); };
  const ComPtr<IDirect3DTexture9> white = one_colour(0xFFFFFFFFu);
  const ComPtr<IDirect3DTexture9> shadow_map = one_colour(D3DCOLOR_ARGB(255, 96, 0, 0));
  const ComPtr<IDirect3DTexture9> solid = pattern(false);
  const ComPtr<IDirect3DTexture9> leafy = pattern(true);
  const ComPtr<IDirect3DTexture9> border = texture_of(TILE, TILE, std::vector<uint32_t>(size_t{TILE} * TILE, D3DCOLOR_ARGB(255, BORDER_COLOUR[0], BORDER_COLOUR[1], BORDER_COLOUR[2])));
  const ComPtr<IDirect3DTexture9> striped = texture_of(TILE, TILE, stripes);
  const std::array<IDirect3DTexture9*, COPIES> copy_textures = {solid.Get(), solid.Get(), solid.Get(), leafy.Get(), leafy.Get(), border.Get(), striped.Get()};
  const auto light_texel = [&](const Four& texel) {
    ComPtr<IDirect3DTexture9> upload;
    ComPtr<IDirect3DTexture9> texture;
    REQUIRE(SUCCEEDED(host->CreateTexture(1, 1, 1, 0, D3DFMT_A32B32G32R32F, D3DPOOL_SYSTEMMEM, upload.GetAddressOf(), nullptr))
            && SUCCEEDED(host->CreateTexture(1, 1, 1, 0, D3DFMT_A32B32G32R32F, D3DPOOL_DEFAULT, texture.GetAddressOf(), nullptr)));
    D3DLOCKED_RECT locked = {};
    REQUIRE(SUCCEEDED(upload->LockRect(0, &locked, nullptr, 0)));
    std::memcpy(locked.pBits, texel.data(), sizeof(texel));
    upload->UnlockRect(0);
    REQUIRE(SUCCEEDED(host->UpdateTexture(upload.Get(), texture.Get())));
    return texture;
  };

  // Shaders: the game's by their hash, ours over them.
  const auto vertex_shader = [&](const void* code) {
    ComPtr<IDirect3DVertexShader9> shader;
    REQUIRE(code != nullptr && SUCCEEDED(host->CreateVertexShader(static_cast<const DWORD*>(code), shader.GetAddressOf())));
    return shader;
  };
  const auto pixel_shader = [&](const void* code) {
    ComPtr<IDirect3DPixelShader9> shader;
    REQUIRE(code != nullptr && SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(code), shader.GetAddressOf())));
    return shader;
  };
  const auto file_of = [&](const std::string& path) {
    std::vector<uint8_t> code = ReadFile(path);
    if (code.empty()) std::printf("no %s\n", path.c_str());
    REQUIRE(!code.empty());
    return code;
  };
  Shaders game;
  for (const uint32_t hash : {0x2F82E03Fu, 0x310FD382u, 0x36741B0Bu, 0x62F73109u, 0xCFCD91F6u, 0x1992D6A0u, 0x5A32B9FAu, 0x71E62E26u, 0x3232ADF9u, 0xF3556541u}) {
    game[hash] = vertex_shader(file_of(census + std::format("\\0x{:08X}.vs_3_0.cso", hash)).data());
  }
  for (const uint32_t hash : {0x4279957Au, 0x2B895C27u, 0xA5F4F8C5u, 0x03D5EC61u, 0x5734E57Eu, CARD_SHADER}) {
    game[hash] = pixel_shader(file_of(census + std::format("\\0x{:08X}.ps_3_0.cso", hash)).data());
  }
  Shaders shipped = game;
  for (const auto& [hash, code] : rays::UNIT_NORMAL_SHADERS) {
    if (game.contains(hash)) shipped[hash] = vertex_shader(code.data());
  }
  for (const std::span<const rays::PatchedShader> table : {std::span<const rays::PatchedShader>(rays::SPRITE_ATLAS_SHADERS), std::span<const rays::PatchedShader>(rays::SPRITE_LIGHT_SHADERS)}) {
    for (const auto& [hash, code] : table) shipped[hash] = pixel_shader(code.data());
  }
  constexpr char WATER_PS[] = R"(
sampler2D reflection : register(s13);
float4 main() : COLOR0 { return tex2Dlod(reflection, float4(0.5, 0.5, 0, 0)); })";
  const ComPtr<IDirect3DPixelShader9> water = pixel_shader(Compile(WATER_PS, "ps_3_0")->GetBufferPointer());
  const auto bind_shaders = [&](const Shaders& shaders, uint32_t vertex_hash, uint32_t pixel_hash) {
    host->SetVertexShader(static_cast<IDirect3DVertexShader9*>(shaders.at(vertex_hash).Get()));
    host->SetPixelShader(static_cast<IDirect3DPixelShader9*>(shaders.at(pixel_hash).Get()));
    command_list.Bind(vertex_hash, pixel_hash);
  };
  constexpr std::array<D3DVERTEXELEMENT9, 6> LAYOUT = {{
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
      {0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
      {0, 24, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDINDICES, 0},
      {0, 40, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
      {0, 48, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
      D3DDECL_END(),
  }};
  constexpr std::array<D3DVERTEXELEMENT9, 4> CARD_LAYOUT = {{
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
      {0, 12, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
      {0, 28, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 1},
      D3DDECL_END(),
  }};
  ComPtr<IDirect3DVertexDeclaration9> layout;
  ComPtr<IDirect3DVertexDeclaration9> card_layout;
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(LAYOUT.data(), layout.GetAddressOf()))
          && SUCCEEDED(host->CreateVertexDeclaration(CARD_LAYOUT.data(), card_layout.GetAddressOf())));

  // The game's targets, and what it calls of the add-on (addon.cpp's callbacks).
  const auto surface_of = [&](UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples) {
    ComPtr<IDirect3DSurface9> surface;
    host->CreateRenderTarget(width, height, format, samples, 0, FALSE, surface.GetAddressOf(), nullptr);
    return surface;
  };
  const ComPtr<IDirect3DSurface9> atlas_surface = surface_of(SURFACE_WIDTH, SURFACE_HEIGHT, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE);
  const ComPtr<IDirect3DSurface9> atlas_surface_2 = surface_of(SURFACE_WIDTH, SURFACE_HEIGHT, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_2_SAMPLES);
  const auto depth_of = [&](D3DMULTISAMPLE_TYPE samples) {
    ComPtr<IDirect3DSurface9> surface;
    host->CreateDepthStencilSurface(SURFACE_WIDTH, SURFACE_HEIGHT, D3DFMT_D24S8, samples, 0, FALSE, surface.GetAddressOf(), nullptr);
    return surface;
  };
  const ComPtr<IDirect3DSurface9> atlas_depth = depth_of(D3DMULTISAMPLE_NONE);
  const ComPtr<IDirect3DSurface9> atlas_depth_2 = depth_of(D3DMULTISAMPLE_2_SAMPLES);
  const ComPtr<IDirect3DTexture9> resolved = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, SURFACE_WIDTH, SURFACE_HEIGHT);
  const ComPtr<IDirect3DSurface9> finished = surface_of(SURFACE_WIDTH, SURFACE_HEIGHT, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE);
  const ComPtr<IDirect3DSurface9> scene = surface_of(ATLAS, ATLAS, D3DFMT_A32B32G32R32F, D3DMULTISAMPLE_NONE);
  // The guides without a rounding of their own (the add-on's are 8-bit and half).
  const std::array<ComPtr<IDirect3DSurface9>, 3> guides = {surface_of(ATLAS, ATLAS, D3DFMT_A32B32G32R32F, D3DMULTISAMPLE_NONE), surface_of(ATLAS, ATLAS, D3DFMT_A32B32G32R32F, D3DMULTISAMPLE_NONE),
                                                           surface_of(ATLAS, ATLAS, D3DFMT_A32B32G32R32F, D3DMULTISAMPLE_NONE)};
  REQUIRE(atlas_surface != nullptr && atlas_depth != nullptr && (atlas_surface_2 == nullptr || atlas_depth_2 != nullptr) && resolved != nullptr && finished != nullptr && scene != nullptr && guides[0] != nullptr && guides[1] != nullptr && guides[2] != nullptr);
  const auto bind_target = [&](IDirect3DSurface9* target, UINT width, UINT height) {
    const auto handle = reinterpret_cast<uint64_t>(target);
    if (handle != bridge::state.render_target) rays::CloseSpriteLayers(host);
    bridge::NoteTargets(handle, 0);
    host->SetRenderTarget(0, target);
    const D3DVIEWPORT9 viewport = {.X = 0, .Y = 0, .Width = width, .Height = height, .MinZ = 0.f, .MaxZ = 1.f};
    host->SetViewport(&viewport);
    bridge::NoteViewport(0.f, 0.f, static_cast<float>(width), static_cast<float>(height));
  };
  const auto vertex_constants = [&](UINT first, const auto& values) {
    host->SetVertexShaderConstantF(first, values.data(), static_cast<UINT>(values.size() / 4));
    bridge::OnPushConstants(2, first * 4, static_cast<uint32_t>(values.size()), values.data());
  };
  const auto draw = [&](const auto& corners) {
    rays::BindUntraced(host);
    if (rays::state.guides) rays::OnGuideDraw(&command_list);
    rays::OnSpriteDraw(&command_list);
    REQUIRE(SUCCEEDED(host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners.data(), sizeof(corners[0]))));
  };
  const auto states = [&](std::initializer_list<std::pair<D3DRENDERSTATETYPE, DWORD>> values) {
    for (const auto& [state, value] : values) host->SetRenderState(state, value);
  };
  const auto sampler = [&](DWORD index, IDirect3DTexture9* texture, DWORD filter, DWORD levels) {
    host->SetTexture(index, texture);
    for (const auto& [state, value] : std::initializer_list<std::pair<D3DSAMPLERSTATETYPE, DWORD>>{
             {D3DSAMP_MINFILTER, filter}, {D3DSAMP_MAGFILTER, filter}, {D3DSAMP_MIPFILTER, levels}, {D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP},
             {D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP}, {D3DSAMP_MIPMAPLODBIAS, 0}, {D3DSAMP_SRGBTEXTURE, FALSE}}) {
      host->SetSamplerState(index, state, value);
    }
  };
  // The leaves' draws blend their alpha apart, as the game's; its cards don't (recorded: separate alpha off), without effect here:
  // nothing reads the scene's or the guides' alpha.
  const auto blended = [&](DWORD source) {
    states({{D3DRS_ALPHABLENDENABLE, TRUE}, {D3DRS_SRCBLEND, source}, {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRS_BLENDOP, D3DBLENDOP_ADD},
            {D3DRS_SEPARATEALPHABLENDENABLE, TRUE}, {D3DRS_SRCBLENDALPHA, D3DBLEND_ZERO}, {D3DRS_DESTBLENDALPHA, D3DBLEND_INVSRCALPHA}, {D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD}});
  };

  struct Atlas {
    std::array<ComPtr<IDirect3DTexture9>, 2> layers;
  };
  std::array<size_t, 2> scissors = {};  // read, and those not the game's
  const auto draw_atlas = [&](const Shaders& shaders, const Lights& lights, IDirect3DSurface9* surface) {
    Atlas atlas;
    host->BeginScene();
    states({{D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_COLORWRITEENABLE, 0xF}, {D3DRS_SCISSORTESTENABLE, FALSE}});
    for (size_t layer = 0; layer < 2; ++layer) {
      bind_target(surface, ATLAS, ATLAS);
      host->SetDepthStencilSurface(surface == atlas_surface_2.Get() ? atlas_depth_2.Get() : atlas_depth.Get());
      host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_ARGB(255, 200, 70, 70), 1.f, 0);
      // The game may cut its draws; the add-on's clear of its own targets must not end that.
      constexpr RECT CUT = {.left = 0, .top = 0, .right = ATLAS, .bottom = ATLAS - 8};
      host->SetScissorRect(&CUT);
      states({{D3DRS_SCISSORTESTENABLE, TRUE}, {D3DRS_ZENABLE, TRUE}, {D3DRS_ZFUNC, D3DCMP_LESS}});
      for (size_t copy = 0; copy < COPIES; ++copy) {
        const CopyShaders& drawn = COPY_SHADERS[copy];
        bind_shaders(shaders, layer == 0 ? drawn.first_vertex : drawn.vertex, layer == 0 ? drawn.first_pixel : drawn.pixel);
        std::array<Direction, 3> rows = VIEW;
        if (drawn.turned) {
          for (Direction& row : rows) row = ByRows(TURN, row);
        }
        const auto row_of = [&](size_t index) {
          return Four{static_cast<float>(rows[index][0]), static_cast<float>(rows[index][1]), static_cast<float>(rows[index][2]), 0.f};
        };
        constexpr std::array<float, 16> PROJECTION = {2.f / ATLAS, 0, 0, -1.f - (1.f / ATLAS), 0, -2.f / ATLAS, 0, 1.f + (1.f / ATLAS), 0, 0, -0.1f, 0.5f, 0, 0, 0, 1};
        std::vector<float> constants;
        const auto add = [&constants](const auto& values, float share = 1.f) {
          for (const float value : values) constants.push_back(value * share);
          while (constants.size() % 4 != 0) constants.push_back(0.f);
        };
        if (drawn.batched) {
          for (size_t row = 0; row < 3; ++row) add(row_of(row));
          add(std::array<float, 12>{});  // the sun's view: every place at (0, 0, 0)
          vertex_constants(0, constants);
          constants.clear();
          add(PROJECTION);
        } else {
          add(PROJECTION);
          for (size_t row = 0; row < 3; ++row) {
            const Direction& turn = TURN[row];
            add(drawn.turned ? Four{static_cast<float>(turn[0]), static_cast<float>(turn[1]), static_cast<float>(turn[2]), 0.f}
                             : Four{(row == 0) ? 1.f : 0.f, (row == 1) ? 1.f : 0.f, (row == 2) ? 1.f : 0.f, 0.f});
          }
          for (size_t row = 0; row < 3; ++row) add(row_of(row));
          add(std::array<float, 12>{});
        }
        add(Four{1.f / TILE, 1.f / TILE, static_cast<float>(TILE), static_cast<float>(TILE)});
        add(BACK_LIGHT_1_DIRECTION);
        add(BACK_LIGHT_2_DIRECTION);
        if (layer == 0) add(SUN_DIRECTION);
        add(lights.ambient);
        if (layer == 0) add(SUN, lights.others);
        add(BACK_LIGHT_1, lights.others);
        add(BACK_LIGHT_2, lights.others);
        vertex_constants(drawn.batched ? 192 : 0, constants);
        host->SetPixelShaderConstantF(0, Four{1.f, 1.f, 0.f, 0.f}.data(), 1);
        sampler(0, copy_textures[copy], D3DTEXF_LINEAR, D3DTEXF_NONE);
        sampler(1, white.Get(), D3DTEXF_POINT, D3DTEXF_NONE);
        states({{D3DRS_ZWRITEENABLE, (drawn.leaves ? FALSE : TRUE)}});
        if (drawn.leaves) {
          blended(D3DBLEND_SRCALPHA);
          states({{D3DRS_ALPHATESTENABLE, FALSE}});
        } else {
          states({{D3DRS_ALPHABLENDENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, TRUE}, {D3DRS_ALPHAREF, 128}, {D3DRS_ALPHAFUNC, D3DCMP_LESSEQUAL}});
        }
        host->SetVertexDeclaration(layout.Get());
        Direction normal = MeshNormal(copy);
        if (drawn.turned) normal = ByRows(TURN, normal);
        std::array<Vertex, 4> corners = {};
        for (size_t corner = 0; corner < 4; ++corner) {
          const auto right = static_cast<double>(corner & 1);
          const auto down = static_cast<double>(corner >> 1);
          Direction place = ByColumns(VIEW, {PLACES[copy].x + (right * TILE), PLACES[copy].y + (down * TILE), 0});
          if (drawn.turned) place = ByRows(TURN, place);
          for (size_t axis = 0; axis < 3; ++axis) {
            corners[corner].position[axis] = static_cast<float>(place[axis]);
            corners[corner].normal[axis] = static_cast<float>((normal[axis] * 0.5) + 0.5);
          }
          corners[corner].bones = {0.f, 0.f, 1.f, 0.f};
          corners[corner].texel = {static_cast<float>(right), static_cast<float>(down - 1.0)};  // the shader adds (-0.5, 0.5)
          corners[corner].tile = {0.f, 0.f, 1.f, 1.f};
        }
        draw(corners);
        RECT stands = {};
        if (layer == 1 && copy == 0 && SUCCEEDED(host->GetScissorRect(&stands))) {
          ++scissors[0];
          scissors[1] += (std::memcmp(&stands, &CUT, sizeof(CUT)) == 0) ? 0 : 1;
        }
      }
      // The layer resolved, its clear colour taken out, copied into the sprites' texture.
      states({{D3DRS_SCISSORTESTENABLE, FALSE}, {D3DRS_ALPHABLENDENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, FALSE}, {D3DRS_SEPARATEALPHABLENDENABLE, FALSE},
              {D3DRS_ZENABLE, FALSE}, {D3DRS_ZWRITEENABLE, FALSE}});
      host->SetDepthStencilSurface(nullptr);
      host->EndScene();
      REQUIRE(SUCCEEDED(host->StretchRect(surface, nullptr, Level(resolved.Get()).Get(), nullptr, D3DTEXF_NONE)));
      host->BeginScene();
      bind_target(finished.Get(), ATLAS, ATLAS);
      bind_shaders(shaders, 0xF3556541, 0x5734E57E);
      vertex_constants(0, Four{-1.f / ATLAS, 1.f / ATLAS, 0.f, 0.f});
      host->SetPixelShaderConstantF(0, CLEAR.data(), 1);
      sampler(0, resolved.Get(), D3DTEXF_POINT, D3DTEXF_NONE);
      host->SetVertexDeclaration(layout.Get());
      std::array<Vertex, 4> screen = {};
      for (size_t corner = 0; corner < 4; ++corner) {
        const auto right = static_cast<float>(corner & 1);
        const auto down = static_cast<float>(corner >> 1);
        screen[corner].position = {(2.f * right) - 1.f, 1.f - (2.f * down), 0.f};
        screen[corner].texel = {right * ATLAS / SURFACE_WIDTH, down * ATLAS / SURFACE_HEIGHT};
      }
      draw(screen);
      host->EndScene();
      auto& texture = atlas.layers[layer];
      REQUIRE(SUCCEEDED(host->CreateTexture(ATLAS, ATLAS, 0, D3DUSAGE_RENDERTARGET | D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, texture.GetAddressOf(), nullptr)));
      constexpr RECT PART = {.left = 0, .top = 0, .right = ATLAS, .bottom = ATLAS};
      REQUIRE(SUCCEEDED(host->StretchRect(finished.Get(), &PART, Level(texture.Get()).Get(), nullptr, D3DTEXF_NONE)));
      texture->GenerateMipSubLevels();
      host->BeginScene();
      host->EndScene();
    }
    return atlas;
  };

  // The frame's cards: the whole atlas on one card at the target's top left. `texel`: the light's (null: the add-on's own binding).
  ValueFault value_fault = ValueFault::NONE;
  const auto set_card = [&](const Atlas& atlas, const Look& look) {
    bridge::state.pixel_texture_0 = reinterpret_cast<uint64_t>(atlas.layers[0].Get());
    const DWORD filter = look.anisotropic ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR;
    const std::array<DWORD, bridge::SAMPLER_0_STATES.size()> sampler_0 = {filter, D3DTEXF_LINEAR, D3DTEXF_LINEAR, (look.anisotropic ? 8u : 1u), 0u, D3DTADDRESS_CLAMP};
    for (DWORD index = 0; index < 2; ++index) {
      sampler(index, atlas.layers[index].Get(), filter, D3DTEXF_LINEAR);
      for (size_t state = 0; state < sampler_0.size(); ++state) {
        host->SetSamplerState(index, bridge::SAMPLER_0_STATES[state], sampler_0[state]);
        if (index == 0) bridge::NoteSampler0(bridge::SAMPLER_0_STATES[state], sampler_0[state]);
      }
      host->SetSamplerState(index, D3DSAMP_MIPMAPLODBIAS, std::bit_cast<DWORD>(look.bias));
    }
    // The game's own bias -0.5; ours on top of it.
    bridge::state.game_sampler_bias[0] = std::bit_cast<DWORD>(-0.5f);
    bridge::state.samplers_biased = look.bias != -0.5f;
    bridge::state.texture_bias = look.bias + 0.5f;
    sampler(2, shadow_map.Get(), D3DTEXF_POINT, D3DTEXF_NONE);
  };
  const auto draw_card = [&](const Shaders& shaders, const Atlas& atlas, const Look& look, IDirect3DTexture9* texel, bool ours) {
    host->BeginScene();
    bind_target(scene.Get(), ATLAS, ATLAS);
    if (ours) {
      rays::BindGuides(host, false);
      const std::array<D3DCOLOR, 3> fills = {GROUND_ALBEDO, GROUND_NORMAL, 0};
      for (size_t index = 0; index < 3; ++index) REQUIRE(SUCCEEDED(host->ColorFill(guides[index].Get(), nullptr, fills[index])));
      rays::state.guides_frame = bridge::state.frame;
      rays::state.guides_closed = false;
    }
    REQUIRE(SUCCEEDED(host->ColorFill(scene.Get(), nullptr, GROUND_COLOUR)));
    set_card(atlas, look);
    bind_shaders(shaders, 0x3232ADF9, CARD_SHADER);
    blended(D3DBLEND_ONE);
    states({{D3DRS_ALPHATESTENABLE, FALSE}, {D3DRS_ZENABLE, FALSE}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_COLORWRITEENABLE, 0xF}, {D3DRS_SCISSORTESTENABLE, FALSE}});
    // Clip space as the positions are; no sun view; an eye so far that the haze is one number.
    constexpr float EYE_DISTANCE = 1e6f;
    const double thickness = -std::log2(1.0 - look.haze) / (1.44269502 * (std::exp2(1.44269502) - 1.0) * EYE_DISTANCE);
    const std::array<float, 48> constants = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.5f, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
                                             1, 1, 1, 0, 0, 0, 0, 0, 0, -EYE_DISTANCE, 0, 0, 0.001f, static_cast<float>(thickness), 0, 0};
    vertex_constants(0, constants);
    host->SetPixelShaderConstantF(0, Four{1.f / HDR_SCALE, HDR_SCALE, 0.f, 0.f}.data(), 1);
    host->SetPixelShaderConstantF(1, Four{HAZE[0], HAZE[1], HAZE[2], 1.f}.data(), 1);
    host->SetPixelShaderConstantF(210, Four{1.f / ATLAS, 1.f / ATLAS, 0.5f / ATLAS, 0.5f / ATLAS}.data(), 1);
    host->SetVertexDeclaration(card_layout.Get());
    std::array<CardVertex, 4> corners = {};
    for (size_t corner = 0; corner < 4; ++corner) {
      const auto right = static_cast<float>(corner & 1);
      const auto down = static_cast<float>(corner >> 1);
      corners[corner] = {
          .position = {(((2.f * right * static_cast<float>(look.size)) - 1.f) / ATLAS) - 1.f, 1.f - (((2.f * down * static_cast<float>(look.size)) - 1.f) / ATLAS), 0.f},
          .texel = {1.f / 512.f, 1.f / 512.f, 1.f, 1.f},
          .corner = {0.f, 0.f, right, down},
      };
    }
    rays::BindUntraced(host);
    if (texel != nullptr) rays::BindTexel(host, 14, texel);
    if (rays::state.guides) rays::OnGuideDraw(&command_list);
    rays::OnSpriteDraw(&command_list);
    if (ours && value_fault == ValueFault::AMBIENT_LEFT) {
      host->SetPixelShaderConstantF(213, Four{0.f, 0.f, 0.f, 0.5f / ATLAS}.data(), 1);
    } else if (ours && value_fault == ValueFault::NO_BIAS) {
      host->SetSamplerState(13, D3DSAMP_MIPMAPLODBIAS, 0);
    }
    REQUIRE(SUCCEEDED(host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners.data(), sizeof(corners[0]))));
    host->EndScene();
    Card card = {.size = look.size};
    const auto read = [&](IDirect3DSurface9* surface, std::vector<Four>* pixels) {
      const std::vector<uint8_t> bytes = ReadHost(host, surface, 16);
      pixels->resize(size_t{look.size} * look.size);
      for (UINT y = 0; y < look.size; ++y) {
        std::memcpy(pixels->data() + (size_t{y} * look.size), bytes.data() + (size_t{y} * ATLAS * 16), size_t{look.size} * 16);
      }
    };
    read(scene.Get(), &card.colour);
    if (ours) {
      read(guides[0].Get(), &card.albedo);
      read(guides[1].Get(), &card.normal);
    }
    return card;
  };
  // The game's own card: no hook of ours in the way.
  const auto game_card = [&](const Atlas& atlas, const Look& look) {
    rays::CloseSpriteLayers(host);
    rays::BindGuides(host, false);
    rays::State kept = std::exchange(rays::state, rays::State{});
    const Card card = draw_card(game, atlas, look, nullptr, false);
    rays::state = std::move(kept);
    return card;
  };
  const auto game_atlas = [&](const Lights& lights, IDirect3DSurface9* surface) {
    rays::CloseSpriteLayers(host);
    rays::BindGuides(host, false);
    rays::State kept = std::exchange(rays::state, rays::State{});
    const Atlas atlas = draw_atlas(game, lights, surface);
    rays::state = std::move(kept);
    return atlas;
  };

  // The spread of the texels a filter may weigh for one pixel of a card, from the game's albedo at size 1: within the
  // coarsest level's texel to each side.
  const auto coarsest = [](const Look& look) { return static_cast<int>(std::ceil(std::max(std::log2(static_cast<double>(ATLAS) / look.size) + look.bias, 0.0))); };
  struct References {
    std::map<Look, Card> whole;    // the game's own card
    std::map<Look, Card> without;  // C0
    std::map<Look, Card> albedo;   // A0
    std::map<Look, Card> half;     // half the ambient
  };
  const auto references_of = [&](IDirect3DSurface9* surface, const std::vector<Look>& looks) {
    References references;
    const Atlas whole = game_atlas({}, surface);
    const Atlas without = game_atlas({.ambient = {}}, surface);
    const Atlas albedo = game_atlas({.ambient = {1.f, 1.f, 1.f}, .others = 0.f}, surface);
    const Atlas half = game_atlas({.ambient = {0.5f * AMBIENT[0], 0.5f * AMBIENT[1], 0.5f * AMBIENT[2]}}, surface);
    size_t full = 0;
    size_t texels = 0;
    for (const auto& layer : whole.layers) {
      const std::vector<uint8_t> bytes = ReadHost(host, Level(layer.Get()).Get(), 4);
      for (size_t copy = 0; copy < COPIES; ++copy) {
        for (UINT y = 0; y < TILE; ++y) {
          for (UINT x = 0; x < TILE; ++x) {
            const size_t at = (((size_t{PLACES[copy].y + y} * ATLAS) + PLACES[copy].x + x) * 4);
            ++texels;
            full += (bytes[at] == 255 || bytes[at + 1] == 255 || bytes[at + 2] == 255) ? 1 : 0;
          }
        }
      }
    }
    std::printf("the game's layers: %zu of %zu texels at the format's end\n", full, texels);
    CHECK(full == 0);
    for (const Look& look : looks) {
      references.whole[look] = game_card(whole, look);
      references.without[look] = game_card(without, look);
      references.albedo[look] = game_card(albedo, look);
      references.half[look] = game_card(half, look);
    }
    return references;
  };

  // Begins a frame of ours: Path-Traced's or Ray-Traced's rows on, the rays asked (no helper: none answers).
  uint32_t frame = 5;
  const auto start_frame = [&](bool fresh) {
    // First: a released state forgets which targets are bound (the game's draws after the bloom have closed them by then).
    rays::CloseSpriteLayers(host);
    rays::BindGuides(host, false);
    if (fresh) {
      rays::ReleaseHost();
      rays::state = rays::State{};
      bridge::state = bridge::State{};
    }
    auto& state = bridge::state;
    state.display_width = state.width = ATLAS;
    state.display_height = state.height = ATLAS;
    state.frame = ++frame;
    rays::state.ground = true;
    rays::state.bounce = true;
    rays::state.traced_bounce = 2;
    rays::state.guides = true;
    rays::state.guide_albedo.host_surface = guides[0];
    rays::state.guide_normal.host_surface = guides[1];
    rays::state.guide_water.host_surface = guides[2];
  };

  struct Build {
    Shaders shaders = {};
    ValueFault value = ValueFault::NONE;
  };
  const std::vector<Look> all_looks = [&] {
    std::vector<Look> looks;
    for (const UINT size : {ATLAS, (ATLAS + 1) / 3, (ATLAS + 5) / 11}) {
      for (const bool anisotropic : {false, true}) {
        for (const float bias : {-0.5f, -1.f}) {
          for (const float haze : {0.f, 0.5f}) looks.push_back({.size = size, .anisotropic = anisotropic, .bias = bias, .haze = haze});
        }
      }
    }
    return looks;
  }();
  // The planted faults: every size, linear, our bias, no haze.
  std::vector<Look> few_looks;
  std::ranges::copy_if(all_looks, std::back_inserter(few_looks), [](const Look& look) { return !look.anisotropic && look.bias == -1.f && look.haze == 0.f; });

  std::set<std::string> failed;
  // `worst` in 8-bit steps past the interval's end (or the count, for bits).
  const auto judge = [&failed](const std::string& letter, const std::string& what, size_t looked, size_t outside, double worst) {
    const bool holds = looked > 0 && outside == 0;
    std::printf("  %s %s: %zu of %zu outside, worst %.3g%s\n", letter.c_str(), what.c_str(), outside, looked, worst, holds ? "" : "  RED");
    if (!holds) failed.insert(letter);
  };
  const auto ground_of = [](D3DCOLOR colour, size_t channel) { return static_cast<double>((colour >> (16 - (8 * channel))) & 255u) / 255.0; };
  const auto coverage_of = [](const Card& card, size_t index) { return 1.0 - card.colour[index][3]; };
  // The card's own colour: the ground's share, the haze and HDRParam.y taken off.
  const auto own_colour = [&](const Card& card, size_t index, size_t channel, float haze) {
    const double covered = coverage_of(card, index);
    const double drawn = (card.colour[index][channel] - (ground_of(GROUND_COLOUR, channel) * (1.0 - covered))) / HDR_SCALE;
    return (drawn - (HAZE[channel] * covered * haze)) / (1.0 - haze);
  };
  // Every pixel of `copy` on a card of `look` whose filter stays inside the copy: `each` (pixel index, atlas texel x, y).
  const auto over = [&](const Look& look, size_t copy, const auto& each) {
    const double scale = static_cast<double>(ATLAS) / look.size;
    const double margin = (2.0 * std::exp2(std::max(coarsest(look), static_cast<int>(std::ceil(std::log2(scale)))))) + 2.0;
    const double left = PLACES[copy].x + margin;
    const double right = PLACES[copy].x + TILE - (copy == BORDER ? 0.0 : margin);
    const double top = PLACES[copy].y + margin;
    const double bottom = PLACES[copy].y + TILE - margin;
    for (UINT y = 0; y < look.size; ++y) {
      const double texel_y = (y + 0.5) * scale;
      if (texel_y < top || texel_y > bottom) continue;
      for (UINT x = 0; x < look.size; ++x) {
        const double texel_x = (x + 0.5) * scale;
        if (texel_x >= left && texel_x <= right) each((size_t{y} * look.size) + x, texel_x, texel_y);
      }
    }
  };
  // The spread of A0's texels (size 1) around a place, `reach` texels to each side.
  const auto spread_of = [&](const Card& finest, double texel_x, double texel_y, int reach, size_t channel) {
    double least = 1e9;
    double most = -1e9;
    const auto centre_x = static_cast<int>(texel_x);
    const auto centre_y = static_cast<int>(texel_y);
    const int step = std::max(reach / 4, 1);
    for (int y = centre_y - reach; y <= centre_y + reach; y += step) {
      for (int x = centre_x - reach; x <= centre_x + reach; x += step) {
        const size_t at = (static_cast<size_t>(std::clamp(y, 0, static_cast<int>(ATLAS) - 1)) * ATLAS) + static_cast<size_t>(std::clamp(x, 0, static_cast<int>(ATLAS) - 1));
        const double value = own_colour(finest, at, channel, 0.f);
        least = std::min(least, value);
        most = std::max(most, value);
      }
    }
    return most - least;
  };
  constexpr double HALF_STEP = 0.5 / 255.0;
  constexpr double ARITHMETIC = 2e-5;  // the shaders' 32-bit floats and the target's, through a 2.2 power and back

  // s2, s3 and s8: the sum of the design's section 2 against the game's own references, for `x` and light(pixel, channel).
  const auto judge_sum = [&](const std::string& letter, const References& references, const Look& look, const Card& ours, double x, const auto& light) {
    const Card& base = (x == 0.0 ? references.without : references.half).at(look);
    const Card& albedo = references.albedo.at(look);
    const Card& finest = references.albedo.at({.size = ATLAS, .bias = look.bias});
    const int levels = coarsest(look);
    const int reach = (look.size == ATLAS) ? 1 : (1 << (levels + 1));
    for (size_t copy = 0; copy < STRIPES; ++copy) {
      const double game_step = HALF_STEP * (1 + (COPY_SHADERS[copy].leaves ? 1 : 0) + levels);
      const double our_step = HALF_STEP * (1 + levels);
      size_t looked = 0;
      size_t outside = 0;
      double worst = 0;
      size_t inexact = 0;
      double worst_inexact = 0;
      over(look, copy, [&](size_t index, double texel_x, double texel_y) {
        const double covered = coverage_of(ours, index);
        if (covered < KILLED + 0.02) return;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double weights = 3.0 / 256.0 * spread_of(finest, texel_x, texel_y, reach, channel);
          const double base_off = (2.0 * game_step) + ((1.0 - x) * AMBIENT[channel] * (our_step + weights)) + ARITHMETIC;
          const double albedo_off = game_step + our_step + weights + ARITHMETIC;
          const double wanted_base = own_colour(base, index, channel, look.haze);
          const double wanted_albedo = own_colour(albedo, index, channel, look.haze);
          const double added = light(index, channel);
          const double low = Encode(Decode(wanted_base - base_off) + (Decode(wanted_albedo - albedo_off) * added)) - ARITHMETIC;
          const double high = Encode(Decode(wanted_base + base_off) + (Decode(wanted_albedo + albedo_off) * added)) + ARITHMETIC;
          const double value = own_colour(ours, index, channel, look.haze);
          ++looked;
          const double layer = ours.albedo[index][channel] - (ground_of(GROUND_ALBEDO, channel) * (1.0 - covered));
          const double exact = Encode(Decode(own_colour(references.whole.at(look), index, channel, look.haze) - ((1.0 - x) * AMBIENT[channel] * layer)) + (Decode(layer) * added));
          if (!(std::abs(value - exact) <= ARITHMETIC)) {  // a NaN is outside
            ++inexact;
            worst_inexact = std::max(worst_inexact, (std::abs(value - exact) - ARITHMETIC) * 255.0);
          }
          if (value >= low && value <= high) continue;  // a NaN is outside
          ++outside;
          worst = std::max(worst, std::max(low - value, value - high) * 255.0);
        }
      });
      const std::string name = letter + " " + COPY_NAMES[copy];
      const std::string what = std::format("size {}, {}, bias {:.1f}, haze {:.1f}", look.size, look.anisotropic ? "anisotropic" : "linear", look.bias, look.haze);
      judge(name, what + ", exact", looked, inexact, worst_inexact);
      if (COPY_SHADERS[copy].leaves) {
        std::printf("  %s %s, the game's two atlases: %zu of %zu outside, worst %.3g (not judged)\n", name.c_str(), what.c_str(), outside, looked, worst);
      } else {
        judge(name, what, looked, outside, worst);
      }
    }
  };

  // The stripes at size 1 (x 0, light D): C0 the game's own card, a = the test's colour. And their guides.
  const auto judge_stripes = [&](const References& references, const Look& look, const Card& ours) {
    size_t looked = 0;
    size_t outside = 0;
    double worst = 0;
    size_t guides_outside = 0;
    double guides_worst = 0;
    over(look, STRIPES, [&](size_t index, double texel_x, double) {
      const double along = (texel_x - PLACES[STRIPES].x) / (TILE / 3);
      const auto stripe = static_cast<size_t>(along);
      const double within = (along - static_cast<double>(stripe)) * (TILE / 3);
      if (within < 4 || within > (TILE / 3) - 4) return;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double albedo = static_cast<double>(STRIPE_COLOURS[stripe][channel]) / 255.0;
        const double without = own_colour(references.without.at(look), index, channel, look.haze);
        // Either atlas is rounded twice (the draw, 0x5734E57E), the ambient taken out once.
        const double base_off = ((4.0 + AMBIENT[channel]) * HALF_STEP) + ARITHMETIC;
        const double off = HALF_STEP + ARITHMETIC;
        const double low = Encode(Decode(without - base_off) + (Decode(albedo - off) * BOUNCE[channel])) - ARITHMETIC;
        const double high = Encode(Decode(without + base_off) + (Decode(albedo + off) * BOUNCE[channel])) + ARITHMETIC;
        const double value = own_colour(ours, index, channel, look.haze);
        ++looked;
        if (!(value >= low && value <= high)) {
          ++outside;
          worst = std::max(worst, std::max(low - value, value - high) * 255.0);
        }
        const double guide = ours.albedo[index][channel] - (ground_of(GROUND_ALBEDO, channel) * (1.0 - coverage_of(ours, index)));
        if (!(std::abs(guide - albedo) <= off)) {
          ++guides_outside;
          guides_worst = std::max(guides_worst, (std::abs(guide - albedo) - off) * 255.0);
        }
      }
    });
    judge("s2 stripes", std::format("haze {:.1f}", look.haze), looked, outside, worst);
    judge("s4 stripes", "albedo", looked, guides_outside, guides_worst);
  };

  // s4: the albedo guide against A0, the normal against the mesh's.
  const auto judge_guides = [&](const std::string& letter, const References& references, const Look& look, const Card& ours) {
    const Card& finest = references.albedo.at({.size = ATLAS, .bias = look.bias});
    const int levels = coarsest(look);
    const int reach = (look.size == ATLAS) ? 1 : (1 << (levels + 1));
    for (size_t copy = 0; copy < COPIES; ++copy) {
      if (copy == STRIPES && look.size != ATLAS) continue;
      Direction wanted = MeshNormal(copy);
      if (Dot(wanted, VIEW[2]) < 0) {
        for (double& axis : wanted) axis = -axis;
      }
      const double albedo_off = (HALF_STEP * ((COPY_SHADERS[copy].leaves ? 3 : 2) + (2 * levels))) + ARITHMETIC;
      size_t looked = 0;
      size_t outside = 0;
      double worst = 0;
      size_t turned = 0;
      double worst_angle = 0;
      over(look, copy, [&](size_t index, double texel_x, double texel_y) {
        const double covered = coverage_of(ours, index);
        if (covered < KILLED + 0.02) return;
        ++looked;
        Direction normal = {};
        for (size_t channel = 0; channel < 3; ++channel) {
          normal[channel] = (ours.normal[index][channel] - (ground_of(GROUND_NORMAL, channel) * (1.0 - covered))) / covered;
          if (copy == STRIPES) continue;
          const double guide = ours.albedo[index][channel] - (ground_of(GROUND_ALBEDO, channel) * (1.0 - covered));
          const double off = std::abs(guide - own_colour(references.albedo.at(look), index, channel, look.haze));
          const double allowed = albedo_off + (3.0 / 256.0 * spread_of(finest, texel_x, texel_y, reach, channel));
          if (off <= allowed) continue;
          ++outside;
          worst = std::max(worst, (off - allowed) * 255.0);
        }
        const double length = std::sqrt(Dot(normal, normal));
        const double angle = std::acos(std::clamp(Dot(normal, wanted) / length, -1.0, 1.0));
        // A step a rounding (2 n - coverage). Where the game blends, the card rounds the shader's colour to 8 bits before the blend and
        // the product after it: 1 + coverage steps (its alpha, rounded there too, scales the normal and the coverage alike: no turn).
        // Each level rounds the normal (1) and the coverage (0.5).
        const double steps = COPY_SHADERS[copy].leaves ? 1.0 + covered + (1.5 * levels) : 1.0 + levels;
        const double sine = (std::numbers::sqrt3 * steps / 255.0 / covered) + ARITHMETIC;
        const double allowed = (sine < 1) ? std::asin(sine) : std::numbers::pi;
        worst_angle = std::max(worst_angle, angle * 180.0 / std::numbers::pi);
        turned += (angle <= allowed) ? 0 : 1;  // a NaN is outside
      });
      const std::string name = letter + " " + COPY_NAMES[copy];
      if (copy != STRIPES) judge(name, std::format("albedo, size {}", look.size), looked * 3, outside, worst);
      judge(name, std::format("normal, size {} (worst angle in degrees)", look.size), looked, turned, worst_angle);
    }
  };
  const auto bits_apart = [](const std::vector<Four>& a, const std::vector<Four>& b) {
    size_t apart = 0;
    for (size_t index = 0; index < a.size(); ++index) apart += (std::memcmp(a[index].data(), b[index].data(), sizeof(Four)) == 0 ? 0 : 1);
    return apart;
  };
  const auto constant_light = [](const Colour& light) {
    return [light](size_t, size_t channel) { return static_cast<double>(light[channel]); };
  };

  const ComPtr<IDirect3DTexture9> neutral = light_texel({1.f, 0.f, 0.f, 0.f});
  const ComPtr<IDirect3DTexture9> bounce = light_texel({0.f, BOUNCE[0], BOUNCE[1], BOUNCE[2]});
  const ComPtr<IDirect3DTexture9> dimmed = light_texel({0.5f, 0.f, 0.f, 0.f});
  const References references = references_of(atlas_surface.Get(), all_looks);
  References references_2;
  if (atlas_surface_2 != nullptr) references_2 = references_of(atlas_surface_2.Get(), {{.size = ATLAS, .bias = -1.f}});

  // The pre-pass's depth and the trace camera for s8 (bounce_sum.cpp h's, without the plateau's occlusion bar).
  const std::array<float, 16> inverse_float = ToFloat(Inverse(ToDouble(VIEW_PROJECTION)));
  const Ground ground = MakeGround(ToDouble(inverse_float));
  GroundDraw ground_draw;
  ground_draw.shader = vertex_shader(file_of(census + R"(\0xF01502EA.vs_3_0.cso)").data());
  constexpr std::array<D3DVERTEXELEMENT9, 2> GROUND_LAYOUT = {{{0, 0, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(GROUND_LAYOUT.data(), ground_draw.layout.GetAddressOf())));
  const ComPtr<IDirect3DPixelShader9> flat_ps = pixel_shader(Compile(FLAT_PS, "ps_3_0")->GetBufferPointer());
  const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, ATLAS, ATLAS);
  const ComPtr<IDirect3DTexture9> pre_pass = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, ATLAS, ATLAS);
  const ComPtr<IDirect3DTexture9> mask = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, ATLAS, ATLAS);
  REQUIRE(depth != nullptr && pre_pass != nullptr && mask != nullptr);
  const ComPtr<IDirect3DSurface9> depth_surface = Level(depth.Get());

  // One build's shaders through the letters; `whole`: every look and the letters no planted shader reaches.
  const auto run = [&](const Build& build, bool whole) {
    failed.clear();
    value_fault = build.value;
    const Shaders& shaders = build.shaders;
    start_frame(true);
    const Atlas atlas = draw_atlas(shaders, {}, atlas_surface.Get());
    CHECK(rays::state.sprites.good && rays::state.sprites.layer_frame == bridge::state.frame);
    for (const Look& look : (whole ? all_looks : few_looks)) {
      const std::string what = std::format("size {}, {}, bias {:.1f}, haze {:.1f}", look.size, look.anisotropic ? "anisotropic" : "linear", look.bias, look.haze);
      const Card& game_picture = references.whole.at(look);
      if (value_fault == ValueFault::NONE) {
        judge("s1", what, game_picture.colour.size(), bits_apart(draw_card(shaders, atlas, look, neutral.Get(), true).colour, game_picture.colour), 0);
      }
      const Card lit = draw_card(shaders, atlas, look, bounce.Get(), true);
      judge_sum("s2", references, look, lit, 0.0, constant_light(BOUNCE));
      if (look.size == ATLAS && !look.anisotropic) judge_stripes(references, look, lit);
      if (look.haze == 0.f) judge_guides("s4", references, look, lit);
      judge_sum("s3", references, look, draw_card(shaders, atlas, look, dimmed.Get(), true), 0.5, constant_light({}));
    }
    if (!whole) return failed;

    // s5: water, cards, water; the cards' other draws leave s13 alone.
    {
      start_frame(false);
      const Atlas again = draw_atlas(shaders, {}, atlas_surface.Get());
      ComPtr<IDirect3DTexture9> reflection = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, 1, 1);
      REQUIRE(reflection != nullptr && SUCCEEDED(host->ColorFill(Level(reflection.Get()).Get(), nullptr, REFLECTION)));
      rays::state.reflections = true;
      rays::state.reflection.host = reflection;
      rays::state.reflection_frame = bridge::state.frame;
      rays::BindUntraced(host);
      rays::BindTraced(host, true);
      size_t wrong = 0;
      const auto water_reads = [&] {
        host->BeginScene();
        bind_target(scene.Get(), ATLAS, ATLAS);
        states({{D3DRS_ALPHABLENDENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, FALSE}});
        host->SetVertexShader(static_cast<IDirect3DVertexShader9*>(game.at(0xF3556541).Get()));
        host->SetPixelShader(water.Get());
        command_list.Bind(0xF3556541, WATER_SHADER);
        host->SetVertexShaderConstantF(0, Four{}.data(), 1);
        host->SetVertexDeclaration(layout.Get());
        std::array<Vertex, 4> corners = {};
        for (size_t corner = 0; corner < 4; ++corner) corners[corner].position = {(2.f * static_cast<float>(corner & 1)) - 1.f, 1.f - (2.f * static_cast<float>(corner >> 1)), 0.f};
        draw(corners);
        host->EndScene();
        const std::vector<uint8_t> bytes = ReadHost(host, scene.Get(), 16);
        const size_t middle = ((size_t{ATLAS / 2} * ATLAS) + (ATLAS / 2)) * 4;
        for (size_t channel = 0; channel < 3; ++channel) wrong += (std::abs(Float(bytes, middle + channel) - ground_of(REFLECTION, channel)) < 1e-6) ? 0 : 1;
      };
      water_reads();
      draw_card(shaders, again, few_looks[1], bounce.Get(), true);
      CHECK(rays::state.sprites.bound);
      water_reads();
      judge("s5", "water before and after the cards", 6, wrong, 0);
    }

    // The game's card: `kept` where no layers are.
    const auto judge_kept = [&](const char* letter, const Card& kept, const Card& game_card) {
      judge(letter, "pixels unlike the game's", kept.colour.size(), bits_apart(kept.colour, game_card.colour), 0);
      size_t written = 0;
      for (size_t index = 0; index < kept.albedo.size(); ++index) {
        for (size_t channel = 0; channel < 3; ++channel) {
          written += (std::abs(kept.albedo[index][channel] - ground_of(GROUND_ALBEDO, channel)) < 1e-6 && std::abs(kept.normal[index][channel] - ground_of(GROUND_NORMAL, channel)) < 1e-6) ? 0 : 1;
        }
      }
      judge(letter, "guides unlike the ground's", kept.albedo.size() * 3, written, 0);
    };

    // s6: two samples, and the game's scissor.
    if (atlas_surface_2 != nullptr) {
      start_frame(true);
      const Look look = {.size = ATLAS, .bias = -1.f};
      const Atlas atlas_2 = draw_atlas(shaders, {}, atlas_surface_2.Get());
      CHECK(!rays::state.sprites.good && !rays::state.sprites.failed && !rays::state.sprites.open);
      judge_kept("s6", draw_card(shaders, atlas_2, look, neutral.Get(), true), references_2.whole.at(look));
    } else {
      std::printf("  s6: the device makes no surface of that size with 2 samples\n");
    }
    judge("s6 scissor", "the game's rectangle after the first draw of layer 2", scissors[0], scissors[1], 0);

    // s7: a frame with layers, then one whose targets D3D9 refuses (wider than it can make).
    {
      const Look look = few_looks[0];
      start_frame(true);
      draw_atlas(shaders, {}, atlas_surface.Get());
      CHECK(rays::state.sprites.good);
      start_frame(false);
      rays::state.sprites.albedo.Reset();
      rays::state.sprites.normal.Reset();
      const auto refuse = std::exchange(bridge::state.render_target_desc, D3DSURFACE_DESC{.Width = 1u << 20, .Height = 1u << 20});
      command_list.Bind(0xCFCD91F6, 0xA5F4F8C5);
      rays::OnSpriteDraw(&command_list);  // the layer's first draw
      bridge::state.render_target_desc = refuse;
      CHECK(rays::state.sprites.failed && !rays::state.sprites.good && !rays::state.sprites.open);
      const Atlas without = draw_atlas(shaders, {}, atlas_surface.Get());
      judge_kept("s7", draw_card(shaders, without, look, neutral.Get(), true), references.whole.at(look));
    }

    // s8: Path-Traced with no rays this frame (their retry), GT-VBGI's march in their place.
    {
      start_frame(true);
      auto& state = bridge::state;
      std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
      std::ranges::copy(inverse_float, state.camera.begin() + 16);
      state.camera_valid = true;
      bridge::OnInitDepthView(&host_device, {}, reshade::api::resource_usage::depth_stencil,
                              reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                              {reinterpret_cast<uint64_t>(depth_surface.Get())});
      rays::state.ground = false;
      rays::state.vbao = true;
      rays::state.ambient_colour = AMBIENT;
      rays::state.ambient_frame = state.frame - 1;
      rays::state.prepass_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
      rays::state.ground_mask = reinterpret_cast<uint64_t>(mask.Get());
      const Atlas untraced = draw_atlas(shaders, {}, atlas_surface.Get());
      host->SetRenderTarget(0, Level(pre_pass.Get()).Get());
      host->SetDepthStencilSurface(depth_surface.Get());
      states({{D3DRS_ZENABLE, TRUE}, {D3DRS_ZWRITEENABLE, TRUE}, {D3DRS_ZFUNC, D3DCMP_LESSEQUAL}, {D3DRS_ALPHATESTENABLE, FALSE}});
      host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0);
      DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
      host->SetDepthStencilSurface(nullptr);
      host->BeginScene();
      const bool shaded = rays::ShadeGround(&command_list);
      host->EndScene();
      REQUIRE(shaded && rays::state.bounce_frame == state.frame && rays::state.ground_light.host != nullptr);
      rays::BindUntraced(host);
      rays::BindTraced(host, true);
      const std::vector<uint8_t> texels = ReadHost(host, rays::state.ground_light.host_surface.Get(), 8);
      // The add-on made its own guide targets with the shared textures.
      rays::state.guide_albedo.host_surface = guides[0];
      rays::state.guide_normal.host_surface = guides[1];
      rays::state.guide_water.host_surface = guides[2];
      for (const Look& look : few_looks) {
        const Card shaded_card = draw_card(shaders, untraced, look, nullptr, true);
        size_t ambient_left = 0;
        const auto light = [&](size_t index, size_t channel) {
          const size_t texel = ((((index / look.size) * ATLAS) + (index % look.size)) * 4);
          if (channel == 0 && Half(texels, texel) != 0.f) ++ambient_left;
          return static_cast<double>(Half(texels, texel + 1 + channel));
        };
        judge_sum("s8", references, look, shaded_card, 0.0, light);
        CHECK(ambient_left == 0);
      }
    }
    return failed;
  };

  std::printf("as shipped:\n");
  CHECK(run({.shaders = shipped}, true).empty());

  // A device reset (its objects gone as addon.cpp OnDestroyGameSwapchain lets them go), then s2 again.
  // As a present leaves them: ResetEx keeps what is bound, and the released state forgets it.
  rays::CloseSpriteLayers(host);
  rays::BindGuides(host, false);
  rays::ReleaseHost();
  D3DPRESENT_PARAMETERS parameters = {.BackBufferWidth = DISPLAY_WIDTH, .BackBufferHeight = DISPLAY_HEIGHT, .BackBufferFormat = D3DFMT_A8R8G8B8, .BackBufferCount = 1,
                                      .SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = devices.window, .Windowed = TRUE};
  REQUIRE(SUCCEEDED(host->ResetEx(&parameters, nullptr)));
  std::printf("after a reset:\n");
  CHECK(run({.shaders = shipped}, false).empty());

  // The planted faults of the shaders and the values: every letter of `red` fails, none of `green`.
  const auto planted = [&](const char* name, const Build& broken, const std::set<std::string>& red, const std::set<std::string>& green) {
    std::printf("planted: %s\n", name);
    const std::set<std::string> seen = run(broken, false);
    const bool caught = std::ranges::includes(seen, red) && std::ranges::none_of(green, [&seen](const std::string& letter) { return seen.contains(letter); });
    std::printf("%s: planted fault %s\n", caught ? "SEEN" : "FAIL", name);
    CHECK(caught);
  };
  const auto broken_with = [&](const char* fault, std::initializer_list<std::pair<uint32_t, const char*>> files) {
    Build broken = {.shaders = shipped};
    for (const auto& [hash, prefix] : files) {
      const std::vector<uint8_t> code = file_of(faults + std::format("\\fault_{}\\{}_{:08X}.cso", fault, prefix, hash));
      if (std::string_view(prefix) == "unit_normal") {
        broken.shaders[hash] = vertex_shader(code.data());
      } else {
        broken.shaders[hash] = pixel_shader(code.data());
      }
    }
    return broken;
  };
  planted("formula: the albedo not decoded", broken_with("albedo", {{CARD_SHADER, "sprite_light"}}), {"s2 stiff"}, {"s1", "s3 stiff", "s4 stiff"});
  planted("formula: the stiff copies' alpha on their colour, not on their normal", broken_with("alpha", {{0xA5F4F8C5, "sprite_atlas"}}), {"s2 stripes", "s4 stripes"}, {"s1", "s2 stiff", "s4 stiff"});
  planted("wiring: the albedo from the normals' half", broken_with("half", {{CARD_SHADER, "sprite_light"}}), {"s2 stiff"}, {"s1"});
  planted("wiring: the normal turned by the rows", broken_with("rows", {{0xCFCD91F6, "unit_normal"}, {0x71E62E26, "unit_normal"}}), {"s4 turned", "s4 turned leaves"},
          {"s1", "s2 turned", "s4 stiff", "s4 batched"});
  planted("wiring: the normal not turned to the viewer", broken_with("side", {{0xA5F4F8C5, "sprite_atlas"}, {0x03D5EC61, "sprite_atlas"}}), {"s4 leaves from behind"},
          {"s1", "s2 leaves from behind", "s4 stiff", "s4 turned"});
  planted("wiring: the ambient left beside the light", {.shaders = shipped, .value = ValueFault::AMBIENT_LEFT}, {"s2 stiff", "s3 stiff"}, {"s4 stiff"});
  planted("wiring: the sprites' bias not on their second texture", {.shaders = shipped, .value = ValueFault::NO_BIAS}, {"s2 stiff"}, {"s2 border"});

  rays::ReleaseHost();
  rays::state = rays::State{};
  renodx::utils::device_proxy::proxy_device_reshade = nullptr;
  std::printf("%s: sprites, %d failed checks\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
