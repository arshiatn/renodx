// R.U.S.E.'s ground light as light (src/games/ruse/rt_texels.cs_5_0.hlsl, ground_texel.hlsli, ru_scene_patches.py patch_ground_light) on the
// graphics card: a known bounce, occlusion and ambient through the add-on's texel pass on D3D11 into s14 (RGBA16F, as
// shipped), then a full-screen quad with the game's own pixel shader and with ours on D3D9, 256 x 144, constants of the
// recorded frame (u1_trace_200820), read back from 32-bit float targets (in 16-bit floats the difference of two pixels
// is off by more than the limits). argv: the census cso folder, the folder with the planted faults' shaders
// (ru_scene_patches.py --fault: fault_albedo, fault_haze).
// Shaders: 0x02D5FDC4 (terrain: the haze reads the colour, highlight on), 0x0653874F (terrain: the haze reads albedo and
// light again), 0x2A6BD488 (a team-coloured piece whose print shows unlit). dec = the colour before the haze, to the 2.2;
// A = the surface's colour (oC1), to the 2.2. Limits, written before the first run:
// a. a bounce of 2 % and 10 % of the sunlit ground's light, sun on and off: dec(ours) - dec(game's) = A x bounce, 1 %;
//    with half occlusion too, against the game's shader at half its ambient. The set without guides: the same bits.
// b. haze 0.5: ours - the game's = half of a's step in gamma, 1 %.
// c. no bounce: the game's bits.
// d. Path-Traced (NVIDIA's form): dec(ours) - dec(the game's without its ambient) = A x light, 1 %.
// e. Path-Traced, a pixel no path answered for: dec(ours) - dec(the game's without its ambient) = A x the ambient's light,
//    1 %; with Keep the Game's Flat Light the game's bits.
// f. Path-Traced with Keep the Game's Flat Light: paths that bring the game's ambient give the game's pixel, 0.2 %; half
//    of it: darker by A x half the ambient's light, 1 %.
// g. Half occlusion with Keep the Game's Flat Light: dec(ours) - dec(game's) = A x (bounce - half the ambient's light), 1 %.
// h. The add-on's own pass at the trace point (ShadeGround: GT-VBAO alone, and in GT-VBGI's march) over the census ground
//    with a plateau floating over its middle (tests.cpp 6; GT-VBGI finds nothing on flat ground):
//    with Keep the Game's Flat Light its texel is 1 and the ambient's light times what it kept without, less that light.
//    Path-Traced without the paths (GT-VBGI's march in their place): x 0, the ambient's light times what it kept; with Keep
//    the Game's Flat Light the row's own texel there too.
//    The ambient the add-on reads as each of the ground light shaders draws (OnSceneDraw): its register's, for every one.
// i. Path-Traced before the paths' sky, half occlusion: dec(ours) - dec(the game's without its ambient) = A x (bounce + half
//    the ambient's light), 1 %.
// The texel the add-on makes is the one its shaders read (s14).
// The team piece: its print (alpha 0.5) the game's bits, else the bounce times its lit share.
// Then each planted fault alone, which must fail its own letters and no letter it can't reach.
#include "test/tw_ruse_bridge/scene.hpp"

#include <format>
#include <functional>
#include <map>
#include <random>
#include <set>

namespace rays = ruse::ray_tracing;

constexpr UINT TEST_WIDTH = 256;
constexpr UINT TEST_HEIGHT = 144;
constexpr size_t TEST_PIXELS = size_t{TEST_WIDTH} * TEST_HEIGHT;
using Colour = std::array<float, 3>;
using Pixels = std::vector<std::array<float, 4>>;

constexpr Colour AMBIENT = {0.2f, 0.17f, 0.14f};
constexpr Colour SUN = {1.3f, 1.2787f, 1.1668f};
constexpr Colour SUN_DIRECTION = {-0.75f, -0.433f, -0.5f};
constexpr Colour BACK_LIGHT_1 = {0.25f, 0.1975f, 0.1451f};
constexpr Colour BACK_LIGHT_1_DIRECTION = {0.8365f, 0.2241f, -0.5f};
constexpr Colour BACK_LIGHT_2 = {0.f, 0.0667f, 0.1f};
constexpr Colour BACK_LIGHT_2_DIRECTION = {0.1105f, -0.0349f, -0.9933f};
constexpr Colour HAZE = {0.6f, 0.6f, 0.6f};
constexpr float HDR_SCALE = 0.25f;  // HDRParam.y: the colour's factor in the target
constexpr Colour EYE = {-75.f, -43.3f, 50.f};  // toward the sun's mirror direction: the highlight on
// Sunlit flat ground's light in the recorded frame, decoded.
constexpr Colour SUNLIT = {0.946f, 0.944f, 0.784f};

constexpr char QUAD_VS[] = R"(
float4 values[8] : register(c0);
struct Output {
  float4 position : POSITION;
  float4 t0 : TEXCOORD0; float4 t1 : TEXCOORD1; float4 t2 : TEXCOORD2; float4 t3 : TEXCOORD3; float4 t4 : TEXCOORD4; float4 t6 : TEXCOORD6;
  float4 colour : COLOR0;
};
Output main(float2 corner : POSITION) {
  Output output;
  output.position = float4(corner, 0, 1);
  output.t0 = float4(corner * float2(0.5, -0.5) + 0.5, values[0].zw);
  output.t1 = values[1]; output.t2 = values[2]; output.t3 = values[3]; output.t4 = values[4]; output.t6 = values[6];
  output.colour = values[7];
  return output;
})";

enum Kind { GROUND_HIGHLIGHT, GROUND_PLAIN, TEAM_PIECE };
struct Tested {
  uint32_t hash;
  Kind kind;
};
constexpr std::array<Tested, 3> TESTED = {{{0x02D5FDC4, GROUND_HIGHLIGHT}, {0x0653874F, GROUND_PLAIN}, {0x2A6BD488, TEAM_PIECE}}};

struct Scene {
  bool sun = true;
  float haze = 0.f;
  float ambient_share = 1.f;
  uint32_t print = 255;  // the surface texture's alpha
};

struct Texel {
  Colour light = {};  // at the picture's middle column: x 0.5 at its left edge, x 1.5 at its right
  float occlusion = 1.f;
  bool paths = false;     // Path-Traced, before its paths bring the sky
  bool replaced = false;  // Path-Traced Ambient
  bool flat = false;      // Keep the Game's Flat Light
  bool answered = true;   // a path answered for the pixel
};

static float Ramp(size_t index) { return 0.5f + (static_cast<float>(index % TEST_WIDTH) / TEST_WIDTH); }
static float Decode(float value) { return std::pow(std::max(value, 0.f), 2.2f); }

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  REQUIRE(argc > 2);
  const std::string census = argv[1];
  const std::string faults = argv[2];
  const Devices devices = MakeDevices();
  auto* host = devices.host.Get();
  auto* context = devices.context.Get();

  // D3D11: the texel pass's inputs and its output.
  const auto texture_11 = [&](DXGI_FORMAT format, UINT bind, const void* data, UINT pixel_bytes) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = TEST_WIDTH, .Height = TEST_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = TEST_WIDTH * pixel_bytes};
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(devices.proxy->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), texture.GetAddressOf())));
    return texture;
  };
  const auto view_of = [&](ID3D11Texture2D* texture) {
    ComPtr<ID3D11ShaderResourceView> view;
    REQUIRE(SUCCEEDED(devices.proxy->CreateShaderResourceView(texture, nullptr, view.GetAddressOf())));
    return view;
  };
  const ComPtr<ID3D11Texture2D> texel_output = texture_11(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS, nullptr, 8);
  ComPtr<ID3D11UnorderedAccessView> texel_view;
  REQUIRE(SUCCEEDED(devices.proxy->CreateUnorderedAccessView(texel_output.Get(), nullptr, texel_view.GetAddressOf())));
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 32 * sizeof(float), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants;
  REQUIRE(SUCCEEDED(devices.proxy->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf())));

  // D3D9: a texture from pixels in memory.
  const auto texture_9 = [&](UINT width, UINT height, D3DFORMAT format, const void* data, UINT pixel_bytes) {
    ComPtr<IDirect3DTexture9> upload;
    ComPtr<IDirect3DTexture9> texture;
    REQUIRE(SUCCEEDED(host->CreateTexture(width, height, 1, 0, format, D3DPOOL_SYSTEMMEM, upload.GetAddressOf(), nullptr))
            && SUCCEEDED(host->CreateTexture(width, height, 1, 0, format, D3DPOOL_DEFAULT, texture.GetAddressOf(), nullptr)));
    D3DLOCKED_RECT locked = {};
    REQUIRE(SUCCEEDED(upload->LockRect(0, &locked, nullptr, 0)));
    for (UINT y = 0; y < height; ++y) {
      std::memcpy(static_cast<uint8_t*>(locked.pBits) + (y * locked.Pitch), static_cast<const uint8_t*>(data) + (size_t{y} * width * pixel_bytes), width * pixel_bytes);
    }
    upload->UnlockRect(0);
    REQUIRE(SUCCEEDED(host->UpdateTexture(upload.Get(), texture.Get())));
    return texture;
  };
  const auto one_colour = [&](uint32_t argb) { return texture_9(1, 1, D3DFMT_A8R8G8B8, &argb, 4); };
  const ComPtr<IDirect3DTexture9> white = one_colour(0xFFFFFFFFu);
  const ComPtr<IDirect3DTexture9> black = one_colour(0x00000000u);
  const ComPtr<IDirect3DTexture9> grey = one_colour(0xFF808080u);
  const ComPtr<IDirect3DTexture9> flat_normal = one_colour(0xFF8080FFu);
  const ComPtr<IDirect3DTexture9> diversity = one_colour(0x80808000u);
  const ComPtr<IDirect3DTexture9> maps_alone = one_colour(0xFF000000u);  // s15: the game's shadow map
  std::map<uint32_t, ComPtr<IDirect3DTexture9>> surfaces;  // by alpha: random colours of 0.3 to 0.9
  for (const uint32_t alpha : {255u, 236u, 200u, 127u}) {
    std::mt19937 random(7);
    std::vector<uint32_t> pixels(64 * 64);
    for (uint32_t& pixel : pixels) {
      const auto channel = [&random] { return 77u + static_cast<uint32_t>(random() % 153u); };
      pixel = (alpha << 24) | (channel() << 16) | (channel() << 8) | channel();
    }
    surfaces[alpha] = texture_9(64, 64, D3DFMT_A8R8G8B8, pixels.data(), 4);
  }
  std::array<ComPtr<IDirect3DTexture9>, 2> targets;
  for (auto& target : targets) {
    target = MakeTarget(host, D3DFMT_A32B32G32R32F, D3DUSAGE_RENDERTARGET, TEST_WIDTH, TEST_HEIGHT);
    REQUIRE(target != nullptr);
  }
  ComPtr<IDirect3DVertexShader9> quad;
  REQUIRE(SUCCEEDED(host->CreateVertexShader(static_cast<const DWORD*>(Compile(QUAD_VS, "vs_3_0")->GetBufferPointer()), quad.GetAddressOf())));
  constexpr std::array<D3DVERTEXELEMENT9, 2> ELEMENTS = {{{0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  ComPtr<IDirect3DVertexDeclaration9> layout;
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(ELEMENTS.data(), layout.GetAddressOf())));

  const auto pixel_shader = [&](const void* code) {
    ComPtr<IDirect3DPixelShader9> shader;
    REQUIRE(code != nullptr && SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(code), shader.GetAddressOf())));
    return shader;
  };
  const auto from_file = [&](const std::string& path) {
    const std::vector<uint8_t> code = ReadFile(path);
    if (code.empty()) std::printf("no %s\n", path.c_str());
    REQUIRE(!code.empty());
    return pixel_shader(code.data());
  };
  const auto listed = [&](std::span<const rays::PatchedShader> shaders, uint32_t hash) {
    const auto found = std::ranges::find(shaders, hash, &rays::PatchedShader::hash);
    REQUIRE(found != shaders.end());
    return pixel_shader(found->code.data());
  };
  struct Shaders {
    ComPtr<IDirect3DPixelShader9> game;
    ComPtr<IDirect3DPixelShader9> ours;
    ComPtr<IDirect3DPixelShader9> plain;  // without the guides (Screen-Space's set)
  };
  std::map<uint32_t, Shaders> shipped;
  for (const auto& [hash, kind] : TESTED) {
    Shaders& shaders = shipped[hash];
    shaders.game = from_file(census + std::format("\\0x{:08X}.ps_3_0.cso", hash));
    if (kind == TEAM_PIECE) {
      shaders.ours = listed(rays::OBJECT_LIGHT_SHADERS, hash);
    } else {
      shaders.ours = listed(rays::GROUND_LIGHT_GUIDE_SHADERS, hash);
      shaders.plain = listed(rays::GROUND_LIGHT_SHADERS, hash);
    }
  }

  // The s14 texture `pass` makes of `texel`.
  const auto make_texel = [&](ID3D11ComputeShader* pass, const Texel& texel) {
    Pixels bounce(TEST_PIXELS);
    Pixels positions(TEST_PIXELS);
    for (size_t index = 0; index < TEST_PIXELS; ++index) {
      const float distance = 100.f + static_cast<float>(index % 7);
      bounce[index] = {texel.light[0] * Ramp(index), texel.light[1] * Ramp(index), texel.light[2] * Ramp(index), (texel.answered ? distance : 0.f)};
      positions[index] = {0.f, 0.f, 0.f, distance};
    }
    const std::vector<float> occlusions(TEST_PIXELS, texel.occlusion);
    const std::array<ComPtr<ID3D11ShaderResourceView>, 3> views = {
        view_of(texture_11(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, bounce.data(), 16).Get()),
        view_of(texture_11(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, positions.data(), 16).Get()),
        view_of(texture_11(DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, occlusions.data(), 4).Get())};
    std::array<float, 32> values = {rays::BOUNCE_STRENGTH};
    const std::array<UINT, 8> counts = {TEST_WIDTH, TEST_HEIGHT, 1u, TEST_WIDTH, (texel.replaced ? 1u : 0u), 1u, TEST_HEIGHT, (texel.flat ? 1u : ((texel.paths || texel.replaced) ? 2u : 0u))};
    std::memcpy(values.data() + 4, counts.data(), sizeof(counts));
    std::ranges::copy(AMBIENT, values.begin() + 12);
    context->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);
    const std::array<ID3D11ShaderResourceView*, 3> inputs = {views[0].Get(), views[1].Get(), views[2].Get()};
    context->CSSetShader(pass, nullptr, 0);
    context->CSSetUnorderedAccessViews(0, 1, texel_view.GetAddressOf(), nullptr);
    context->CSSetShaderResources(0, 3, inputs.data());
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->Dispatch((TEST_WIDTH + 7) / 8, (TEST_HEIGHT + 7) / 8, 1);
    ID3D11UnorderedAccessView* no_output = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
    return texture_9(TEST_WIDTH, TEST_HEIGHT, D3DFMT_A16B16G16R16F, ReadProxy(devices, texel_output.Get(), 8).data(), 8);
  };

  struct Drawn {
    Pixels colour;  // oC0 over HDRParam.y
    Pixels albedo;  // oC1 (the shaders with guides)
  };
  const auto draw = [&](IDirect3DPixelShader9* shader, Kind kind, const Scene& scene, IDirect3DTexture9* texel) {
    std::array<std::array<float, 4>, 18> registers = {};
    const auto set = [&registers](size_t index, const Colour& value, float scale = 1.f) {
      registers[index] = {value[0] * scale, value[1] * scale, value[2] * scale, 0.f};
    };
    constexpr std::array<float, 4> PIXEL = {1.f / TEST_WIDTH, 1.f / TEST_HEIGHT, TEST_WIDTH, TEST_HEIGHT};
    constexpr std::array<float, 4> HDR_PARAM = {1.f / HDR_SCALE, HDR_SCALE, 0.f, 0.f};
    std::array<std::array<float, 4>, 8> interpolated = {};
    interpolated[0] = {0.f, 0.f, scene.haze, 0.f};
    interpolated[7] = {1.f, 1.f, 1.f, 1.f};
    std::vector<IDirect3DTexture9*> textures(16, nullptr);
    textures[0] = surfaces.at(scene.print).Get();
    textures[1] = (scene.sun ? white : black).Get();
    textures[14] = texel;
    textures[15] = maps_alone.Get();
    size_t lights = 0;  // the first of ambient, sun direction, sun, back light 1's direction and colour, back light 2's
    switch (kind) {
      case GROUND_HIGHLIGHT:
        registers[0] = HDR_PARAM;
        registers[1][0] = 0.5f;  // the detail normals' and the detail colours' share, the highlight, the tiles
        registers[2][0] = 0.5f;
        registers[3][0] = 1.f;
        registers[4][0] = 4.f;
        registers[5][0] = 4.f;
        lights = 6;
        set(13, HAZE);
        set(14, EYE);
        registers[15][0] = 1.f;
        registers[16][0] = 1.f;
        registers[17] = PIXEL;
        textures[2] = textures[3] = textures[4] = flat_normal.Get();
        textures[5] = textures[6] = textures[7] = grey.Get();
        textures[8] = diversity.Get();
        interpolated[4] = {1.f, 0.f, 0.f, 0.f};
        break;
      case GROUND_PLAIN:
        registers[0] = HDR_PARAM;
        lights = 1;
        set(8, HAZE);
        registers[9][0] = 1.f;
        registers[10] = PIXEL;
        textures[2] = diversity.Get();
        break;
      case TEAM_PIECE:
        set(0, SUN);
        set(1, SUN_DIRECTION);
        set(2, AMBIENT, scene.ambient_share);
        set(3, BACK_LIGHT_1_DIRECTION);
        set(4, BACK_LIGHT_2_DIRECTION);
        set(5, BACK_LIGHT_1);
        set(6, BACK_LIGHT_2);
        registers[7] = HDR_PARAM;
        registers[10] = {0.2f, 0.3f, 0.6f, 0.f};
        registers[11][0] = 8.f;
        set(12, HAZE);
        set(13, EYE);
        break;
    }
    if (kind == TEAM_PIECE) {
      interpolated[1] = {0.f, 0.f, 0.f, 1.f};           // the shadow map's place
      interpolated[2] = {0.f, 0.f, 1.f, scene.haze};    // the normal, the haze
    } else {
      interpolated[1] = {0.f, 0.f, 1.f, 0.f};
      set(lights, AMBIENT, scene.ambient_share);
      set(lights + 1, SUN_DIRECTION);
      set(lights + 2, SUN);
      set(lights + 3, BACK_LIGHT_1_DIRECTION);
      set(lights + 4, BACK_LIGHT_1);
      set(lights + 5, BACK_LIGHT_2_DIRECTION);
      set(lights + 6, BACK_LIGHT_2);
    }
    constexpr std::array<float, 4> TEXEL_SIZE = {1.f / TEST_WIDTH, 1.f / TEST_HEIGHT, 0.5f / TEST_WIDTH, 0.5f / TEST_HEIGHT};
    host->SetDepthStencilSurface(nullptr);
    for (DWORD index = 0; index < targets.size(); ++index) {
      REQUIRE(SUCCEEDED(host->SetRenderTarget(index, Level(targets[index].Get()).Get())));
    }
    REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0)));
    for (const auto& [state, value] : std::initializer_list<std::pair<D3DRENDERSTATETYPE, DWORD>>{
             {D3DRS_ZENABLE, FALSE}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_ALPHABLENDENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, FALSE},
             {D3DRS_COLORWRITEENABLE, 15}, {D3DRS_COLORWRITEENABLE1, 15}}) {
      host->SetRenderState(state, value);
    }
    for (DWORD sampler = 0; sampler < textures.size(); ++sampler) {
      host->SetTexture(sampler, textures[sampler]);
      host->SetSamplerState(sampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);
      host->SetSamplerState(sampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
      host->SetSamplerState(sampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    }
    host->SetVertexShader(quad.Get());
    host->SetVertexDeclaration(layout.Get());
    host->SetVertexShaderConstantF(0, interpolated.front().data(), static_cast<UINT>(interpolated.size()));
    host->SetPixelShader(shader);
    host->SetPixelShaderConstantF(0, registers.front().data(), static_cast<UINT>(registers.size()));
    host->SetPixelShaderConstantF(210, TEXEL_SIZE.data(), 1);
    constexpr std::array<float, 8> CORNERS = {-1.f, 1.f, 1.f, 1.f, -1.f, -1.f, 1.f, -1.f};
    REQUIRE(SUCCEEDED(host->BeginScene()));
    const HRESULT drew = host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, CORNERS.data(), 2 * sizeof(float));
    host->EndScene();
    REQUIRE(SUCCEEDED(drew));
    Drawn drawn;
    for (auto [target, pixels, scale] : {std::tuple{targets[0].Get(), &drawn.colour, 1.f / HDR_SCALE}, std::tuple{targets[1].Get(), &drawn.albedo, 1.f}}) {
      const std::vector<uint8_t> bytes = ReadHost(host, Level(target).Get(), 16);
      pixels->resize(TEST_PIXELS);
      for (size_t index = 0; index < TEST_PIXELS; ++index) {
        for (size_t channel = 0; channel < 4; ++channel) (*pixels)[index][channel] = Float(bytes, (index * 4) + channel) * scale;
      }
    }
    return drawn;
  };

  // One build's texel pass and shaders through every case: the letters that failed, with the shader.
  struct Build {
    ComPtr<ID3D11ComputeShader> texels;
    std::map<uint32_t, Shaders> shaders;
  };
  const auto run = [&](const Build& build) {
    std::set<std::string> failed;
    for (const auto& [hash, kind] : TESTED) {
      const Shaders& shaders = build.shaders.at(hash);
      const auto judge = [&](char letter, const char* what, double worst, double limit) {
        const bool holds = worst <= limit;
        std::printf("  %c 0x%08X %s: worst %.3g of %.3g%s\n", letter, hash, what, worst, limit, holds ? "" : "  RED");
        if (!holds) failed.insert(std::format("{} {:08X}", letter, hash));
      };
      const auto ours_with = [&](const Scene& scene, const Texel& texel) {
        return draw(shaders.ours.Get(), kind, scene, make_texel(build.texels.Get(), texel).Get());
      };
      const auto games = [&](const Scene& scene) { return draw(shaders.game.Get(), kind, scene, nullptr).colour; };
      // The largest part by which dec(ours) - dec(base) misses A x `light` (of a pixel and a channel).
      const auto light_error = [&](const Drawn& ours, const Pixels& base, const std::function<float(size_t, size_t)>& light) {
        double worst = 0;
        for (size_t index = 0; index < TEST_PIXELS; ++index) {
          for (size_t channel = 0; channel < 3; ++channel) {
            const double wanted = std::pow(static_cast<double>(ours.albedo[index][channel]), 2.2) * light(index, channel);
            const double added = std::pow(static_cast<double>(ours.colour[index][channel]), 2.2) - std::pow(static_cast<double>(base[index][channel]), 2.2);
            const double error = std::abs((added / wanted) - 1.0);
            worst = (error <= worst) ? worst : error;  // a NaN stays
          }
        }
        return worst;
      };
      const auto bits_apart = [](const Pixels& a, const Pixels& b) {
        double apart = 0;
        for (size_t index = 0; index < TEST_PIXELS; ++index) apart += (std::memcmp(a[index].data(), b[index].data(), sizeof(a[index])) == 0 ? 0 : 1);
        return apart;
      };
      const auto scaled = [](const Colour& light, float scale) { return Colour{light[0] * scale, light[1] * scale, light[2] * scale}; };
      const Colour sky = {Decode(AMBIENT[0]), Decode(AMBIENT[1]), Decode(AMBIENT[2])};
      const std::vector<std::pair<uint32_t, float>> prints =  // the print's alpha, the surface's lit share (over 0.9 the piece turns to a yellow without blue)
          (kind == TEAM_PIECE) ? std::vector<std::pair<uint32_t, float>>{{236u, (2.f * 236.f / 255.f) - 1.f}, {200u, (2.f * 200.f / 255.f) - 1.f}}
                               : std::vector<std::pair<uint32_t, float>>{{255u, 1.f}};
      for (const auto& [print, lit] : prints) {
        for (const bool sun : {true, false}) {
          const Scene scene = {.sun = sun, .print = print};
          const Pixels game = games(scene);
          for (const float share : {0.02f, 0.1f}) {
            const Colour bounce = scaled(SUNLIT, share);
            const Drawn ours = ours_with(scene, {.light = bounce});
            const auto expected = [&, lit = lit](size_t index, size_t channel) { return bounce[channel] * Ramp(index) * lit; };
            judge('a', std::format("bounce {:.0f} %, sun {}, print {}", 100.f * share, sun ? 1 : 0, print).c_str(), light_error(ours, game, expected), 0.01);
            if (shaders.plain != nullptr) {
              judge('a', "without guides, pixels apart", bits_apart(ours.colour, draw(shaders.plain.Get(), kind, scene, make_texel(build.texels.Get(), {.light = bounce}).Get()).colour), 0.0);
            }
            const Scene hazy = {.sun = sun, .haze = 0.5f, .print = print};
            const Pixels hazy_game = games(hazy);
            const Pixels hazy_ours = ours_with(hazy, {.light = bounce}).colour;
            double worst = 0;
            for (size_t index = 0; index < TEST_PIXELS; ++index) {
              for (size_t channel = 0; channel < 3; ++channel) {
                const double step = 0.5 * (static_cast<double>(ours.colour[index][channel]) - game[index][channel]);
                const double error = std::abs(((static_cast<double>(hazy_ours[index][channel]) - hazy_game[index][channel]) / step) - 1.0);
                worst = (error <= worst) ? worst : error;
              }
            }
            judge('b', std::format("haze 0.5, bounce {:.0f} %, sun {}, print {}", 100.f * share, sun ? 1 : 0, print).c_str(), worst, 0.01);
          }
          const Colour bounce = scaled(SUNLIT, 0.1f);
          judge('a', std::format("bounce 10 %, half occlusion, sun {}, print {}", sun ? 1 : 0, print).c_str(),
                light_error(ours_with(scene, {.light = bounce, .occlusion = 0.5f}), games({.sun = sun, .ambient_share = 0.5f, .print = print}),
                            [&, lit = lit](size_t index, size_t channel) { return bounce[channel] * Ramp(index) * lit; }),
                0.01);
          judge('c', "no bounce, pixels apart", bits_apart(ours_with(scene, {}).colour, game), 0.0);
          for (const float share : {1.f, 0.5f}) {
            judge('d', std::format("paths bring {:.0f} % of the ambient, sun {}, print {}", 100.f * share, sun ? 1 : 0, print).c_str(),
                  light_error(ours_with(scene, {.light = scaled(sky, share), .occlusion = 0.5f, .replaced = true}),
                              games({.sun = sun, .ambient_share = 0.f, .print = print}),
                              [&, lit = lit](size_t index, size_t channel) { return sky[channel] * share * Ramp(index) * lit; }),
                  0.01);
          }
          const Pixels without_ambient = games({.sun = sun, .ambient_share = 0.f, .print = print});
          judge('e', std::format("no path's answer, sun {}, print {}", sun ? 1 : 0, print).c_str(),
                light_error(ours_with(scene, {.light = bounce, .replaced = true, .answered = false}), without_ambient,
                            [&, lit = lit](size_t, size_t channel) { return sky[channel] * lit; }),
                0.01);
          judge('e', "no path's answer, flat light, pixels apart",
                bits_apart(ours_with(scene, {.light = bounce, .replaced = true, .flat = true, .answered = false}).colour, game), 0.0);
          judge('i', std::format("before the paths' sky, sun {}, print {}", sun ? 1 : 0, print).c_str(),
                light_error(ours_with(scene, {.light = bounce, .occlusion = 0.5f, .paths = true}), without_ambient,
                            [&, lit = lit](size_t index, size_t channel) { return ((bounce[channel] * Ramp(index)) + (0.5f * sky[channel])) * lit; }),
                0.01);
          for (const float share : {0.f, 0.1f}) {
            const Colour bounced = scaled(SUNLIT, share);
            judge('g', std::format("flat light, half occlusion, bounce {:.0f} %, sun {}, print {}", 100.f * share, sun ? 1 : 0, print).c_str(),
                  light_error(ours_with(scene, {.light = bounced, .occlusion = 0.5f, .flat = true}), game,
                              [&, lit = lit](size_t index, size_t channel) { return ((bounced[channel] * Ramp(index)) - (0.5f * sky[channel])) * lit; }),
                  0.01);
          }
          // The ramp's light less the whole ambient: at the middle column the paths bring the game's own.
          const Drawn kept = ours_with(scene, {.light = sky, .occlusion = 0.5f, .replaced = true, .flat = true});
          double middle = 0;
          for (size_t index = TEST_WIDTH / 2; index < TEST_PIXELS; index += TEST_WIDTH) {
            for (size_t channel = 0; channel < 3; ++channel) {
              const double error = std::abs((static_cast<double>(kept.colour[index][channel]) / game[index][channel]) - 1.0);
              middle = (error <= middle) ? middle : error;
            }
          }
          judge('f', std::format("flat light, paths bring the ambient, sun {}, print {}", sun ? 1 : 0, print).c_str(), middle, 0.002);
          // At most 0.75 of the ambient: far enough from it for a relative limit.
          judge('f', std::format("flat light, paths bring 25 to 75 % of it, sun {}, print {}", sun ? 1 : 0, print).c_str(),
                light_error(ours_with(scene, {.light = scaled(sky, 0.5f), .replaced = true, .flat = true}), game,
                            [&, lit = lit](size_t index, size_t channel) { return sky[channel] * ((0.5f * Ramp(index)) - 1.f) * lit; }),
                0.01);
        }
      }
      if (kind == TEAM_PIECE) {
        const Scene unlit = {.print = 127};
        const Pixels game = games(unlit);
        judge('a', "all print, pixels apart", bits_apart(ours_with(unlit, {.light = scaled(SUNLIT, 0.1f)}).colour, game), 0.0);
        judge('d', "all print, pixels apart", bits_apart(ours_with(unlit, {.light = sky, .replaced = true}).colour, game), 0.0);
        judge('f', "all print, pixels apart", bits_apart(ours_with(unlit, {.light = scaled(sky, 0.5f), .replaced = true, .flat = true}).colour, game), 0.0);
      }
    }
    return failed;
  };

  Build build = {.shaders = shipped};
  REQUIRE(SUCCEEDED(devices.proxy->CreateComputeShader(__rt_texels.data(), __rt_texels.size(), nullptr, build.texels.GetAddressOf())));
  std::printf("as shipped:\n");
  const std::set<std::string> failed = run(build);
  CHECK(failed.empty());

  // The planted faults: the texel pass from its source with `from` replaced by `to`, or a shader from the faults folder.
  // Each must fail every one of `red` and nothing else.
  const std::filesystem::path shader_folder = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/ruse").lexically_normal();
  const auto planted = [&](const char* name, const Build& broken, const std::set<std::string>& red) {
    std::printf("planted: %s\n", name);
    const std::set<std::string> seen = run(broken);
    const bool caught = seen == red;
    std::printf("%s: planted fault %s\n", caught ? "SEEN" : "FAIL", name);
    CHECK(caught);
  };
  const auto broken_texels = [&](std::string_view from, std::string_view to) {
    const std::vector<uint8_t> file = ReadFile((shader_folder / "rt_texels.cs_5_0.hlsl").string());
    const std::vector<uint8_t> shared = ReadFile((shader_folder / "ground_texel.hlsli").string());
    std::string source(file.begin(), file.end());
    constexpr std::string_view INCLUDE = "#include \"./ground_texel.hlsli\"";
    REQUIRE(source.find(INCLUDE) != std::string::npos);
    source.replace(source.find(INCLUDE), INCLUDE.size(), std::string(shared.begin(), shared.end()));
    const size_t at = source.find(from);
    REQUIRE(at != std::string::npos && source.find(from, at + 1) == std::string::npos);
    source.replace(at, from.size(), to);
    Build broken = build;
    const ComPtr<ID3DBlob> code = Compile(source.c_str(), "cs_5_0");
    REQUIRE(SUCCEEDED(devices.proxy->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, broken.texels.ReleaseAndGetAddressOf())));
    return broken;
  };
  const auto broken_shader = [&](uint32_t hash, const char* fault) {
    Build broken = build;
    broken.shaders[hash].ours = from_file(faults + std::format("\\fault_{}\\ground_guide_{:08X}.cso", fault, hash));
    broken.shaders[hash].plain = from_file(faults + std::format("\\fault_{}\\ground_light_{:08X}.cso", fault, hash));
    return broken;
  };
  const auto letters = [](std::string_view which) {
    std::set<std::string> all;
    for (const char letter : which) {
      for (const Tested& tested : TESTED) all.insert(std::format("{} {:08X}", letter, tested.hash));
    }
    return all;
  };
  planted("wiring: the light in gamma", broken_texels("light = max(light * strength.x, 0.f);", "light = pow(max(light * strength.x, 0.f), 1.f / 2.2f);"),
          letters("adfgi"));
  planted("wiring: the ambient left beside the paths", broken_texels("occlusion = found ? 0.f : 1.f;", "occlusion = 1.f;"), letters("df"));
  planted("wiring: the ambient out where no path answered", broken_texels("occlusion = found ? 0.f : 1.f;", "occlusion = 0.f;"), letters("e"));
  planted("wiring: Path-Traced's ambient left in the gamma sum", broken_texels("if (form == 2u)", "if (false)"), letters("ei"));
  planted("wiring: the occlusion left on the ambient too", broken_texels("return float4(1.f, light", "return float4(occlusion, light"), letters("fg"));
  planted("formula: the ambient not decoded", broken_texels("pow(max(ambient, 0.f), 2.2f)", "max(ambient, 0.f)"), letters("efgi"));
  planted("formula: the surface's colour not decoded", broken_shader(0x02D5FDC4, "albedo"), {"a 02D5FDC4", "d 02D5FDC4", "e 02D5FDC4", "f 02D5FDC4", "g 02D5FDC4", "i 02D5FDC4"});
  planted("formula: the bounce over the haze", broken_shader(0x0653874F, "haze"), {"b 0653874F"});

  // h. The add-on's pass: the bridge's shared textures alone, no helper (scale.cpp T7's frame).
  {
    constexpr UINT RENDER_WIDTH = 1280;
    constexpr UINT RENDER_HEIGHT = 720;
    host->SetRenderTarget(1, nullptr);
    for (DWORD sampler = 0; sampler < 16; ++sampler) host->SetTexture(sampler, nullptr);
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
    command_list.Bind(0);
    const std::array<float, 16> inverse_float = ToFloat(Inverse(ToDouble(VIEW_PROJECTION)));
    const Ground ground = MakeGround(ToDouble(inverse_float));
    const float quarter_x = 0.25f * (ground.box_max[0] - ground.box_min[0]);
    const float quarter_y = 0.25f * (ground.box_max[1] - ground.box_min[1]);
    const Ground plateau = {
        .box_min = {ground.box_min[0] + quarter_x, ground.box_min[1] + quarter_y, ground.box_min[2] + 1000.f, 1.f},
        .box_max = {ground.box_max[0] - quarter_x, ground.box_max[1] - quarter_y, ground.box_max[2] + 1000.f, 1.f},
        .height = ground.height + 1000.0,
    };
    GroundDraw ground_draw;
    const std::vector<uint8_t> ground_vs = ReadFile(census + R"(\0xF01502EA.vs_3_0.cso)");
    REQUIRE(!ground_vs.empty());
    REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(ground_vs.data()), ground_draw.shader.GetAddressOf())));
    constexpr std::array<D3DVERTEXELEMENT9, 2> GROUND_LAYOUT = {{{0, 0, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
    REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(GROUND_LAYOUT.data(), ground_draw.layout.GetAddressOf())));
    const ComPtr<IDirect3DPixelShader9> flat_ps = pixel_shader(Compile(FLAT_PS, "ps_3_0")->GetBufferPointer());
    const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, RENDER_WIDTH, RENDER_HEIGHT);
    const ComPtr<IDirect3DTexture9> pre_pass = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, RENDER_WIDTH, RENDER_HEIGHT);
    const ComPtr<IDirect3DTexture9> mask = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, RENDER_WIDTH, RENDER_HEIGHT);
    REQUIRE(depth != nullptr && pre_pass != nullptr && mask != nullptr);
    const ComPtr<IDirect3DSurface9> depth_surface = Level(depth.Get());
    const auto texels_of = [&](bool bounce, float flat, const Colour& ambient, bool paths = false) {
      rays::ReleaseHost();
      rays::state = rays::State{};
      auto& state = bridge::state;
      state = bridge::State{};
      state.display_width = state.width = RENDER_WIDTH;
      state.display_height = state.height = RENDER_HEIGHT;
      state.frame = 5;
      std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
      std::ranges::copy(inverse_float, state.camera.begin() + 16);
      state.camera_valid = true;
      const auto handle = [](const auto& object) { return reinterpret_cast<uint64_t>(object.Get()); };
      bridge::OnInitDepthView(&host_device, {}, reshade::api::resource_usage::depth_stencil,
                              reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                              {handle(depth_surface)});
      rays::state.vbao = true;
      rays::state.bounce = bounce;
      rays::state.flat_occlusion = !bounce;
      rays::state.flat_light = flat;
      rays::state.ambient_colour = ambient;
      rays::state.ambient_frame = state.frame - 1;
      rays::state.traced_bounce = paths ? 2u : 0u;
      rays::state.prepass_depth = handle(depth_surface);
      rays::state.ground_mask = handle(mask);
      host->SetRenderTarget(0, Level(pre_pass.Get()).Get());
      host->SetDepthStencilSurface(depth_surface.Get());
      host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0);
      host->SetRenderState(D3DRS_ZENABLE, TRUE);
      host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
      host->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
      DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
      DrawGround(host, ground_draw, flat_ps.Get(), plateau, &VIEW_PROJECTION, VIEW_PROJECTION);
      host->SetDepthStencilSurface(nullptr);
      REQUIRE(SUCCEEDED(host->BeginScene()));
      const bool shaded = rays::ShadeGround(&command_list);
      host->EndScene();
      REQUIRE(shaded && rays::state.bounce_frame == state.frame && rays::state.ground_light.host != nullptr);
      rays::BindTraced(host, true);
      ComPtr<IDirect3DBaseTexture9> bound;
      CHECK(SUCCEEDED(host->GetTexture(14, bound.GetAddressOf())) && bound.Get() == static_cast<IDirect3DBaseTexture9*>(rays::state.ground_light.host.Get()));
      host->SetTexture(14, nullptr);
      return ReadHost(host, rays::state.ground_light.host_surface.Get(), 8);
    };
    for (const bool bounce : {false, true}) {
      const std::vector<uint8_t> kept = texels_of(bounce, 0.f, AMBIENT);
      // The pixels whose texel isn't what it should be, and those with an occlusion to see.
      const auto wrong = [&](const std::vector<uint8_t>& texels) {
        std::array<size_t, 2> counts = {};
        for (size_t index = 0; index < size_t{RENDER_WIDTH} * RENDER_HEIGHT; ++index) {
          const float occlusion = Half(kept, index * 4);
          bool right = Half(texels, index * 4) == 1.f;
          for (size_t channel = 0; channel < 3; ++channel) {
            const float light = Decode(AMBIENT[channel]);
            right = right && Half(kept, (index * 4) + 1 + channel) == 0.f
                    && std::abs(Half(texels, (index * 4) + 1 + channel) + ((1.f - occlusion) * light)) <= 0.001f * light;
          }
          counts[0] += right ? 0 : 1;
          counts[1] += (occlusion < 0.99f) ? 1 : 0;
        }
        return counts;
      };
      const auto [bad, occluded] = wrong(texels_of(bounce, 1.f, AMBIENT));
      const auto [control, seen] = wrong(texels_of(bounce, 1.f, {}));
      std::printf("h %s: %zu pixels wrong of %zu occluded; without the ambient %zu wrong\n", bounce ? "GT-VBGI" : "GT-VBAO alone", bad, occluded, control);
      CHECK(bad == 0 && occluded > 1000 && control > 1000);
      if (bounce) {
        const std::vector<uint8_t> texels = texels_of(true, 0.f, AMBIENT, true);
        size_t apart = 0;
        for (size_t index = 0; index < size_t{RENDER_WIDTH} * RENDER_HEIGHT; ++index) {
          bool right = Half(texels, index * 4) == 0.f;
          for (size_t channel = 0; channel < 3; ++channel) {
            const float light = Decode(AMBIENT[channel]);
            right = right && std::abs(Half(texels, (index * 4) + 1 + channel) - (Half(kept, index * 4) * light)) <= 0.002f * light;
          }
          apart += right ? 0 : 1;
        }
        const size_t flat_apart = wrong(texels_of(true, 1.f, AMBIENT, true))[0];
        std::printf("h Path-Traced without the paths: %zu pixels wrong, with Keep the Game's Flat Light %zu\n", apart, flat_apart);
        CHECK(apart == 0 && flat_apart == 0);
      }
    }
    rays::ReleaseHost();
    rays::state = rays::State{};
    bridge::state = bridge::State{};
    // Each register's lanes hold their own number + 1, so a wrong register or offset shows.
    std::array<float, 64> registers = {};
    for (size_t index = 0; index < registers.size(); ++index) registers[index] = static_cast<float>(index + 1);
    bridge::OnPushConstants(5, 0, static_cast<uint32_t>(registers.size()), registers.data());
    rays::state.bounce = true;
    size_t unread = 0;
    for (const auto& shader : rays::GROUND_LIGHT_SHADERS) {
      ++bridge::state.frame;
      command_list.Bind(0, shader.hash);
      rays::OnSceneDraw(&command_list);
      const auto entry = std::ranges::lower_bound(rays::AMBIENT_COLOUR_SHADERS, shader.hash, {}, &rays::SunRegister::hash);
      const bool read = entry != rays::AMBIENT_COLOUR_SHADERS.end() && entry->hash == shader.hash && rays::state.ambient_frame == bridge::state.frame
                        && std::ranges::equal(rays::state.ambient_colour, std::span(registers).subspan(size_t{entry->register_index} * 4, 3));
      unread += read ? 0 : 1;
    }
    std::printf("h the ambient read: %zu of %zu ground light shaders wrong\n", unread, rays::GROUND_LIGHT_SHADERS.size());
    CHECK(unread == 0);
    rays::state = rays::State{};
    bridge::state = bridge::State{};
    renodx::utils::device_proxy::proxy_device_reshade = nullptr;
  }

  std::printf("%s: bounce as light, %d failed checks\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
