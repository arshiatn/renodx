// The rays' AO at Rome II's and Thrones' sun draws with the in-game SSAO off (every preset but the top one): its pass is not
// drawn, so nothing took the rays' AO before the sun draw. On the card, the games' own shaders and the add-ons' own rows.
// tests.exe <Rome II's addon.cpp> <Thrones' addon.cpp> <dump root> <Thrones' embed folder> [planted fault]
// 1. Every single-sample row of LIGHT_BOUNCE_DRAWS: a white texture stands at the shader's s_ssao (what the game is taken to
//    bind), rt_scene's OnSunDraw runs with that row and the add-on's Host::sun_ao_whole_view, then the game's shader draws. The
//    rays' AO has another value in each quarter of the view, 0 past it; the reference is the same draw with a texture of that one
//    value at s_ssao. At 100 %, and at 50 % with the shader as view_share patches it with the add-ons' whole textures (s_ssao is
//    one: read as the whole view; the first form of this test left that list out and missed the AO squeezed into the corner).
// BAR: 0 texels apart from the reference (relative 1e-3; the pixels at a quarter's edge left out), every row that has an s_ssao.
//      With the AO pass drawn before (its frame's AO taken) the draw keeps what is bound: 0 apart from the white picture.
// 2. Thrones' environment pass (ssr00 - ssr05, AO_READERS): the game's bytes and our replacements, output 1, after that sun
//    draw; SSAO off (white at s_ssao) and on (the game's AO with the rays' in it, the whole view), 100 % and 50 %.
// BAR: 0 texels apart from the reference in all 6 x 4 cases, in both builds; the game's view back at the slot after the draw.
// 3. Every single-sample shader the games load with an s_ssao is in one of the two lists, at its slot. In neither on purpose:
//    Thrones' 20 point light builds (no AO on torch light: ATN 12-17, as NVIDIA's RTXPT, DeferredLightingCombine.hlsl:135-137).
// CONTROLS: the four references differ on at least a quarter of the texels; no NaN; 24 rows with an AO, 2 without, a game.
// It must fail: with a planted fault (run.ps1 -Fault flag, slot, row, install), and before the rows had their ao_slot
// (run.ps1 -Revision 4c5046924): 24 of 24 rows in both games.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/ao_readers.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/view_share.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace bounce = twattila::light_bounce;
namespace bridge_api = twattila::dlaa_bridge;
namespace share = twattila::view_share;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Sun draw AO test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("%s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11VertexShader> vertex_shader;  // the full-screen triangle
static bridge_api::Texture stencil;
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

constexpr UINT SIDE = 64;  // the display and its textures
constexpr std::array<uint32_t, 6> ENVIRONMENT_SHADERS = {0x66006BEA, 0x47D75349, 0x485F33D7, 0x0AC579F6, 0x8E734BAA, 0xC8BD2B2F};  // Thrones' ssr00 - ssr05
constexpr std::array<float, 4> QUARTERS = {0.25f, 0.5f, 0.75f, 0.125f};
// The textures the add-ons name to view_share: read as the whole view.
static const std::vector<std::string> WHOLE_NAMES(share::WHOLE_TEXTURES.begin(), share::WHOLE_TEXTURES.end());

static std::string Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

static bridge_api::Texture Texture(DXGI_FORMAT format, UINT side, UINT slices, UINT channels, const std::vector<float>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = side,
      .Height = side,
      .MipLevels = 1,
      .ArraySize = slices,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
      .MiscFlags = (slices == 6) ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u,
  };
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT slice = 0; slice < slices; ++slice) data[slice] = {texels.data() + (size_t{slice} * side * side * channels), side * channels * 4};
  bridge_api::Texture made;
  device->CreateTexture2D(&desc, data.data(), &made.texture);
  device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
  return made;
}

static bridge_api::Texture Constant(float value) { return Texture(DXGI_FORMAT_R32_FLOAT, SIDE, 1, 1, std::vector<float>(size_t{SIDE} * SIDE, value)); }

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {values.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &data, &buffer);
  return buffer;
}

// The bound draw into the view's part of a display-size target, cleared to 0: the shader's output `output` (1: the environment
// pass's, two channels).
static std::vector<float> Draw(UINT view, UINT output = 0) {
  D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateTexture2D(&desc, nullptr, &target);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  device->CreateTexture2D(&desc, nullptr, &staging);
  device->CreateRenderTargetView(target.Get(), nullptr, &target_view);
  constexpr std::array<float, 4> CLEAR = {};
  context->ClearRenderTargetView(target_view.Get(), CLEAR.data());
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0].RenderTargetWriteMask = static_cast<UINT8>((output == 0) ? D3D11_COLOR_WRITE_ENABLE_ALL : (D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN));
  ComPtr<ID3D11BlendState> blend_state;
  device->CreateBlendState(&blend, &blend_state);
  context->OMSetBlendState(blend_state.Get(), nullptr, UINT_MAX);
  std::array<ID3D11RenderTargetView*, 2> targets = {};
  targets[output] = target_view.Get();
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->CopyResource(staging.Get(), target.Get());
  std::vector<float> texels(size_t{view} * view * 4);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  for (UINT y = 0; y < view; ++y) std::memcpy(texels.data() + (size_t{y} * view * 4), static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{view} * 16);
  context->Unmap(staging.Get(), 0);
  return texels;
}

static bool Same(const float* a, const float* b) {
  for (size_t channel = 0; channel < 4; ++channel) {
    if (!(std::fabs(a[channel] - b[channel]) <= 1e-3f * std::fmax(std::fabs(b[channel]), 0.001f))) return false;
  }
  return true;
}

static std::vector<bounce::SunDraw> Rows(const std::string& text) {
  const size_t begin = text.find("> LIGHT_BOUNCE_DRAWS = {{");
  CHECK(begin != std::string::npos, "no sun draws");
  if (begin == std::string::npos) return {};
  const std::string table = text.substr(begin, text.find("}};", begin) - begin);
  const std::regex row_text(R"(\{\.shader_hash = 0x([0-9A-F]{8})[^}]*\})");
  std::vector<bounce::SunDraw> rows;
  for (auto match = std::sregex_iterator(table.begin(), table.end(), row_text); match != std::sregex_iterator(); ++match) {
    const std::string row = match->str();
    const auto field = [&](const char* name, UINT standard) {
      std::smatch value;
      return std::regex_search(row, value, std::regex(std::string("\\.") + name + " = (\\d+)")) ? static_cast<UINT>(std::stoul(value[1])) : standard;
    };
    rows.push_back({
        .shader_hash = static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)),
        .gbuffer_slot = field("gbuffer_slot", 0),
        .camera_slot = field("camera_slot", 0),
        .lighting_slot = field("lighting_slot", 2),
        .sun_direction = field("sun_direction", 1),
        .ao_slot = field("ao_slot", UINT_MAX),
    });
  }
  return rows;
}

// A shader of the game's dump with an AO texture, or none (`reflection` null: not there).
struct GameShader {
  uint32_t hash = 0;
  bool sun = false;
  std::string code;
  ComPtr<ID3D11ShaderReflection> reflection;
  D3D11_SHADER_DESC desc = {};
  UINT ao_slot = UINT_MAX;  // its s_ssao
  bool multisampled = false;
};

static GameShader LoadShader(const std::string& dump, uint32_t hash, bool sun) {
  GameShader shader = {.hash = hash, .sun = sun};
  for (const char* target : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
    if (shader.code.empty()) shader.code = Load(std::format("{}/cso/0x{:08X}.{}.cso", dump, hash, target));
  }
  if (shader.code.empty() || FAILED(D3DReflect(shader.code.data(), shader.code.size(), IID_PPV_ARGS(&shader.reflection)))) return shader;
  shader.reflection->GetDesc(&shader.desc);
  for (UINT i = 0; i < shader.desc.BoundResources; ++i) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    shader.reflection->GetResourceBindingDesc(i, &bind);
    if (bind.Type != D3D_SIT_TEXTURE) continue;
    shader.multisampled = shader.multisampled || bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS;
    if (std::strcmp(bind.Name, "s_ssao") == 0) shader.ao_slot = bind.BindPoint;
  }
  return shader;
}

// The game's shader, below 100 % as view_share patches it with the add-ons' list of whole textures; null: not made.
static ComPtr<ID3D11PixelShader> AtScale(const GameShader& shader, bool scaled) {
  const std::span bytes(reinterpret_cast<const uint8_t*>(shader.code.data()), shader.code.size());
  std::vector<uint8_t> code(bytes.begin(), bytes.end());
  if (scaled) code = share::internal::Patch(bytes, share::internal::Reflect(bytes, twattila::dxbc::Read(bytes), WHOLE_NAMES)).code;
  ComPtr<ID3D11PixelShader> pixel_shader;
  if (!code.empty()) device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader);
  return pixel_shader;
}

// The full-screen draw of `pixel_shader` (the game's build or another of the same inputs) into the view's corner: every input
// `shader` reads random (the same each time), its camera the identity.
static void BindInputs(const GameShader& shader, ID3D11PixelShader* pixel_shader, UINT view) {
  const auto view_float = static_cast<float>(view);
  std::mt19937 random(shader.hash);
  std::uniform_real_distribution<float> any(0.1f, 1.f);
  context->ClearState();
  for (UINT i = 0; i < shader.desc.BoundResources; ++i) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    shader.reflection->GetResourceBindingDesc(i, &bind);
    if (bind.Type == D3D_SIT_CBUFFER) {
      D3D11_SHADER_BUFFER_DESC buffer = {};
      auto* const constant_buffer = shader.reflection->GetConstantBufferByName(bind.Name);
      constant_buffer->GetDesc(&buffer);
      std::vector<float> values(buffer.Size / 4);
      for (float& value : values) value = any(random);
      const auto set = [&](const char* name, std::initializer_list<float> wanted) {
        D3D11_SHADER_VARIABLE_DESC variable = {};
        if (SUCCEEDED(constant_buffer->GetVariableByName(name)->GetDesc(&variable))) std::ranges::copy(wanted, values.begin() + (variable.StartOffset / 4));
      };
      // The view's clip space is the world here.
      for (const char* matrix : {"view", "projection", "view_projection", "inv_view", "inv_projection", "inv_view_projection"}) {
        set(matrix, {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f});
      }
      set("camera_position", {0.f, 0.f, -1.f});
      set("g_screen_size", {static_cast<float>(SIDE), static_cast<float>(SIDE), 1.f / SIDE, 1.f / SIDE});
      set("g_vpos_texel_offset", {0.f});
      set("g_buffers_scale", {1.f});
      set("g_viewport_dimensions", {view_float, view_float, 1.f / view_float, 1.f / view_float});
      context->PSSetConstantBuffers(bind.BindPoint, 1, Constants(values).GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      const bool comparison = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
      const D3D11_SAMPLER_DESC linear = {
          .Filter = comparison ? D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT : D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT,
          .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
          .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
          .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL,
          .MaxLOD = D3D11_FLOAT32_MAX,
      };
      ComPtr<ID3D11SamplerState> sampler;
      device->CreateSamplerState(&linear, &sampler);
      context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
    } else {
      CHECK(bind.Type == D3D_SIT_TEXTURE && (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D || bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE),
            "%08X: input %s", shader.hash, bind.Name);
      const UINT slices = (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) ? 6 : 1;
      if (bind.ReturnType == D3D_RETURN_TYPE_UINT) {
        // The stencil: 1, the environment pass's surfaces.
        context->PSSetShaderResources(bind.BindPoint, 1, stencil.srv.GetAddressOf());
        continue;
      }
      const UINT channels = std::strstr(bind.Name, "shadow") != nullptr ? 1 : 4;
      std::vector<float> texels(size_t{SIDE} * SIDE * slices * channels);
      for (float& texel : texels) texel = any(random);
      // The material flags (its flag 4: no AO in the environment pass) at 0 for the pass's readers.
      if (!shader.sun && std::strcmp(bind.Name, "gbuffer_channel_3_sampler") == 0) {
        for (size_t texel = 3; texel < texels.size(); texel += 4) texels[texel] = 0.f;
      }
      context->PSSetShaderResources(bind.BindPoint, 1, Texture(channels == 1 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, slices, channels, texels).srv.GetAddressOf());
    }
  }
  const float render_share = view_float / SIDE;
  context->PSSetConstantBuffers(share::internal::SLOT, 1, Constants({render_share, render_share, render_share, render_share}).GetAddressOf());
  const D3D11_VIEWPORT viewport = {0.f, 0.f, view_float, view_float, 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader, nullptr, 0);
}

// A texture whose first `view` x `view` texels hold a value a quarter, 0 past them.
static bridge_api::Texture Quarters(UINT view) {
  std::vector<float> texels(size_t{SIDE} * SIDE, 0.f);
  for (UINT y = 0; y < view; ++y) {
    for (UINT x = 0; x < view; ++x) texels[(size_t{y} * SIDE) + x] = QUARTERS[(x >= view / 2 ? 1 : 0) + (y >= view / 2 ? 2 : 0)];
  }
  return Texture(DXGI_FORMAT_R32_FLOAT, SIDE, 1, 1, texels);
}

// A frame whose rays are traced at `view`, the AO pass drawn before the sun draw or not.
static void NextFrame(UINT view, bool ambient_pass) {
  auto& runtime = core::internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.settings = {};
  runtime.settings.ambient_occlusion = true;
  ++runtime.frame;
  runtime.traced_frame = runtime.frame;
  runtime.traced_size = {view, view};
  runtime.ambient_frame = ambient_pass ? runtime.frame : UINT64_MAX;
}

static void CheckGame(const char* game, const std::string& addon, const std::string& dump, action::CommandContext<action::DrawArguments>* command) {
  core::internal::host.sun_ao_whole_view = addon.find("rt_host.sun_ao_whole_view = true;") != std::string::npos;
  const auto white = Constant(1.f);
  std::array<bridge_api::Texture, 4> constants;
  for (size_t quarter = 0; quarter < constants.size(); ++quarter) constants[quarter] = Constant(QUARTERS[quarter]);
  std::array<size_t, 2> wrong = {};
  std::array<size_t, 2> doubled = {};
  size_t with_ao = 0;
  size_t without_ao = 0;
  for (const bounce::SunDraw& row : Rows(addon)) {
    const GameShader shader = LoadShader(dump, row.shader_hash, true);
    if (!shader.reflection) {
      CHECK(false, "%s %08X: no shader", game, row.shader_hash);
      continue;
    }
    const UINT ao_slot = shader.ao_slot;
    if (shader.multisampled) {
      CHECK(row.ao_slot == UINT_MAX, "%s %08X: an AO slot on an MSAA build", game, row.shader_hash);
      continue;
    }
    if (ao_slot == UINT_MAX) {
      CHECK(row.ao_slot == UINT_MAX, "%s %08X: an AO slot, no AO in the shader", game, row.shader_hash);
      ++without_ao;
      continue;
    }
    ++with_ao;
    for (size_t scale = 0; scale < 2; ++scale) {
      const UINT view = SIDE >> scale;
      const auto pixel_shader = AtScale(shader, scale != 0);
      if (!pixel_shader) {
        CHECK(false, "%s %08X: not made", game, row.shader_hash);
        continue;
      }
      BindInputs(shader, pixel_shader.Get(), view);
      const auto drawn_with = [&](ID3D11ShaderResourceView* ambient) {
        context->PSSetShaderResources(ao_slot, 1, &ambient);
        return Draw(view);
      };
      std::array<std::vector<float>, 4> references;
      for (size_t quarter = 0; quarter < references.size(); ++quarter) references[quarter] = drawn_with(constants[quarter].srv.Get());
      const std::vector<float> white_picture = drawn_with(white.srv.Get());
      // The rays' AO at the render size, in the top left of the display-size texture.
      bridge_api::bridge.rt_ambient = Quarters(view);
      // The sun draw of a frame whose rays are traced, the AO pass drawn before it or not.
      const auto sun_draw = [&](bool ambient_pass) {
        NextFrame(view, ambient_pass);
        context->PSSetShaderResources(ao_slot, 1, white.srv.GetAddressOf());
        command->callback_data = &row;
        core::OnSunDraw.template operator()<bounce::SunDraw>(*command);
        command->callback_data = nullptr;
        return Draw(view);
      };
      const std::vector<float> picture = sun_draw(false);
      const std::vector<float> after_pass = sun_draw(true);
      size_t apart = 0;
      size_t kept_apart = 0;
      size_t differ = 0;
      size_t nans = 0;
      for (UINT y = 0; y < view; ++y) {
        for (UINT x = 0; x < view; ++x) {
          const size_t texel = ((size_t{y} * view) + x) * 4;
          const auto& reference = references[(x >= view / 2 ? 1 : 0) + (y >= view / 2 ? 2 : 0)];
          nans += std::ranges::all_of(std::span(reference).subspan(texel, 4), [](float value) { return std::isfinite(value); }) ? 0 : 1;
          differ += (Same(&references[0][texel], &references[1][texel]) || Same(&references[1][texel], &references[2][texel])
                     || Same(&references[2][texel], &references[3][texel]))
                        ? 0
                        : 1;
          kept_apart += Same(&after_pass[texel], &white_picture[texel]) ? 0 : 1;
          const auto at_edge = [&](UINT place) { return place == (view / 2) - 1 || place == view / 2; };
          if (!at_edge(x) && !at_edge(y)) apart += Same(&picture[texel], &reference[texel]) ? 0 : 1;
        }
      }
      wrong[scale] += (apart != 0) ? 1 : 0;
      doubled[scale] += (kept_apart != 0) ? 1 : 0;
      std::printf("  %s %08X s_ssao t%u at %3u %%: %zu of %u texels apart; after the AO pass %zu; the references differ on %zu, NaN %zu\n", game,
                  row.shader_hash, ao_slot, 100 >> scale, apart, view * view, kept_apart, differ, nans);
      CHECK(differ * 4 >= size_t{view} * view && nans == 0, "%s %08X: a blind draw", game, row.shader_hash);
    }
  }
  std::printf("%s: %zu sun shaders with an AO, %zu without; without the rays' AO at 100 %%: %zu, at 50 %%: %zu; taken twice after the AO pass: %zu, %zu\n", game,
              with_ao, without_ao, wrong[0], wrong[1], doubled[0], doubled[1]);
  CHECK(with_ao == 24 && without_ao == 2, "%s: the rows", game);
  CHECK(wrong[0] == 0 && wrong[1] == 0, "%s: a sun draw without the rays' AO", game);
  CHECK(doubled[0] == 0 && doubled[1] == 0, "%s: the AO pass's own taken again", game);
}

// Thrones' environment pass (the reflections of shiny surfaces, drawn after the sun): the game's six builds, and ours in their
// place (`replacements`: the build's embed folder), after the frame's sun draw. In-game SSAO off: white at s_ssao; on: the game's
// AO as its blur left it, the whole view with the rays' AO in it.
static void CheckReaders(const std::string& addon, const std::string& dump, const std::string& replacements, action::CommandContext<action::DrawArguments>* command) {
  core::internal::host.sun_ao_whole_view = addon.find("rt_host.sun_ao_whole_view = true;") != std::string::npos;
  std::vector<twattila::ao_readers::AoReader> readers;
  const size_t begin = addon.find("> AO_READERS = {{");
  const size_t installed = addon.find("twattila::ao_readers::Install(AO_READERS);");
  if (begin != std::string::npos && installed != std::string::npos && installed > addon.find("twattila::rt_scene::Install(")) {
    const std::string table = addon.substr(begin, addon.find("}};", begin) - begin);
    const std::regex row_text(R"(\{\.shader_hash = 0x([0-9A-F]{8}), \.ao_slot = (\d+)\})");
    for (auto match = std::sregex_iterator(table.begin(), table.end(), row_text); match != std::sregex_iterator(); ++match) {
      readers.push_back({.shader_hash = static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)), .ao_slot = static_cast<UINT>(std::stoul((*match)[2]))});
    }
  }
  const std::vector<bounce::SunDraw> suns = Rows(addon);
  const auto sun = std::ranges::find_if(suns, [](const bounce::SunDraw& row) { return row.ao_slot != UINT_MAX; });
  CHECK(sun != suns.end(), "no sun draw with an AO");
  if (sun == suns.end()) return;
  const auto white = Constant(1.f);
  const auto game_ao = Quarters(SIDE);
  std::array<bridge_api::Texture, 4> constants;
  for (size_t quarter = 0; quarter < constants.size(); ++quarter) constants[quarter] = Constant(QUARTERS[quarter]);
  std::array<std::array<size_t, 2>, 2> right = {};  // [SSAO on][scale]
  for (const uint32_t hash : ENVIRONMENT_SHADERS) {
    const GameShader shader = LoadShader(dump, hash, false);
    CHECK(shader.reflection && !shader.multisampled && shader.ao_slot != UINT_MAX, "%08X: no environment shader with an AO", hash);
    if (!shader.reflection || shader.ao_slot == UINT_MAX) continue;
    const auto reader = std::ranges::find(readers, hash, &twattila::ao_readers::AoReader::shader_hash);
    const std::string replacement = Load(std::format("{}/0x{:08X}.cso", replacements, hash));
    ComPtr<ID3D11PixelShader> ours;
    CHECK(!replacement.empty() && SUCCEEDED(device->CreatePixelShader(replacement.data(), replacement.size(), nullptr, &ours)), "%08X: no shader of ours", hash);
    for (size_t scale = 0; scale < 2; ++scale) {
      const UINT view = SIDE >> scale;
      bridge_api::bridge.rt_ambient = Quarters(view);
      for (const bool ssao_on : {false, true}) {
        bool all_right = true;
        const auto game_shader = AtScale(shader, scale != 0);
        for (ID3D11PixelShader* const pixel_shader : {game_shader.Get(), ours.Get()}) {
          const char* const build = (pixel_shader == ours.Get()) ? "ours" : "the game's";
          CHECK(pixel_shader != nullptr, "%08X %s: not made", hash, build);
          if (pixel_shader == nullptr) continue;
          BindInputs(shader, pixel_shader, view);
          std::array<std::vector<float>, 4> references;
          for (size_t quarter = 0; quarter < references.size(); ++quarter) {
            context->PSSetShaderResources(shader.ao_slot, 1, constants[quarter].srv.GetAddressOf());
            references[quarter] = Draw(view, 1);
          }
          ID3D11ShaderResourceView* const at_slot = ssao_on ? game_ao.srv.Get() : white.srv.Get();
          NextFrame(view, ssao_on);
          context->PSSetShaderResources(sun->ao_slot, 1, &at_slot);
          command->callback_data = &*sun;
          core::OnSunDraw.template operator()<bounce::SunDraw>(*command);
          BindInputs(shader, pixel_shader, view);
          context->PSSetShaderResources(shader.ao_slot, 1, &at_slot);
          std::vector<float> picture;
          if (reader != readers.end()) {
            command->callback_data = &*reader;
            const auto hook = twattila::ao_readers::internal::OnAoReaderDraw.template operator()<twattila::ao_readers::AoReader>(*command);
            picture = Draw(view, 1);
            if (hook.finalize_callback != nullptr) hook.finalize_callback(*command, hook.post_data);
          } else {
            picture = Draw(view, 1);
          }
          command->callback_data = nullptr;
          ComPtr<ID3D11ShaderResourceView> after;
          context->PSGetShaderResources(shader.ao_slot, 1, &after);
          size_t apart = 0;
          size_t differ = 0;
          size_t nans = 0;
          for (UINT y = 0; y < view; ++y) {
            for (UINT x = 0; x < view; ++x) {
              const size_t texel = ((size_t{y} * view) + x) * 4;
              const auto& reference = references[(x >= view / 2 ? 1 : 0) + (y >= view / 2 ? 2 : 0)];
              nans += std::ranges::all_of(std::span(reference).subspan(texel, 4), [](float value) { return std::isfinite(value); }) ? 0 : 1;
              differ += (Same(&references[0][texel], &references[1][texel]) || Same(&references[1][texel], &references[2][texel])
                         || Same(&references[2][texel], &references[3][texel]))
                            ? 0
                            : 1;
              const auto at_edge = [&](UINT place) { return place == (view / 2) - 1 || place == view / 2; };
              if (!at_edge(x) && !at_edge(y)) apart += Same(&picture[texel], &reference[texel]) ? 0 : 1;
            }
          }
          std::printf("  Thrones' %08X, %s, s_ssao t%u at %3u %%, SSAO %s: %zu of %u texels apart; the references differ on %zu, NaN %zu\n", hash, build,
                      shader.ao_slot, 100 >> scale, ssao_on ? "on" : "off", apart, view * view, differ, nans);
          CHECK(differ * 4 >= size_t{view} * view && nans == 0, "%08X: a blind draw", hash);
          CHECK(after.Get() == at_slot, "%08X: the game's view is not back after the draw", hash);
          all_right = all_right && apart == 0;
        }
        right[ssao_on ? 1 : 0][scale] += all_right ? 1 : 0;
      }
    }
  }
  std::printf("Thrones' environment pass: %zu readers; right of 6 with SSAO off at 100 %%: %zu, at 50 %%: %zu; on: %zu, %zu\n", readers.size(), right[0][0],
              right[0][1], right[1][0], right[1][1]);
  CHECK(right[0][0] == 6 && right[0][1] == 6 && right[1][0] == 6 && right[1][1] == 6, "an environment shader without the rays' AO");
}

// Every single-sample pixel shader the game loads (names.tsv: hash, pack, name, 1 where a later pack's file of that name takes its
// place) that samples an s_ssao is a sun row or a reader of the add-on's, but the point lights: `point_lights` of them, on purpose.
static void CheckListed(const char* game, const std::string& addon, const std::string& dump, size_t point_lights) {
  std::map<uint32_t, std::string> loaded;
  std::istringstream names(Load(dump + "/names.tsv"));
  for (std::string line; std::getline(names, line);) {
    while (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.ends_with("\t0") && line.find(".hlsl_ps_") != std::string::npos) loaded[static_cast<uint32_t>(std::stoul(line.substr(2, 8), nullptr, 16))] = line;
  }
  const std::vector<bounce::SunDraw> rows = Rows(addon);
  size_t with_ao = 0;
  size_t torches = 0;
  size_t unlisted = 0;
  for (const auto& [hash, name] : loaded) {
    const GameShader shader = LoadShader(dump, hash, false);
    if (!shader.reflection || shader.multisampled || shader.ao_slot == UINT_MAX) continue;
    ++with_ao;
    if (name.find("_pointlight") != std::string::npos) {
      ++torches;
    } else if (addon.find(std::format("{{.shader_hash = 0x{:08X}, .ao_slot = {}}}", hash, shader.ao_slot)) == std::string::npos
               && std::ranges::none_of(rows, [&](const bounce::SunDraw& row) { return row.shader_hash == hash && row.ao_slot == shader.ao_slot; })) {
      ++unlisted;
      std::printf("  %s: %s reads the AO at t%u, in neither list\n", game, name.c_str(), shader.ao_slot);
    }
  }
  std::printf("%s: %zu of %zu loaded pixel shaders read the AO (single-sample); in neither list: %zu; point lights, on purpose: %zu\n", game, with_ao, loaded.size(),
              unlisted, torches);
  CHECK(with_ao >= 24 && unlisted == 0 && torches == point_lights, "%s: a reader of the AO in neither list", game);
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  ComPtr<ID3DBlob> blob;
  constexpr char FULL_SCREEN[] = "float4 main(uint id : SV_VertexID) : SV_Position { float2 uv = float2((id << 1) & 2, id & 2); return float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1); }";
  CHECK(SUCCEEDED(D3DCompile(FULL_SCREEN, sizeof(FULL_SCREEN) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &blob, nullptr))
            && SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vertex_shader)),
        "the full-screen triangle");
  // Integers 1 in every channel, given as the floats of the same bits.
  stencil = Texture(DXGI_FORMAT_R32G32B32A32_UINT, SIDE, 1, 4, std::vector<float>(size_t{SIDE} * SIDE * 4, std::bit_cast<float>(1u)));
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = context;
  action::CommandContext<action::DrawArguments> command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
  core::internal::host.camera = [](ID3D11Buffer*, core::Camera*) { return false; };
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    CHECK(core::internal::PrepareDevice(device.Get()), "the rays' passes");
  }
  core::internal::active.store(true);
  bridge_api::bridge.width = SIDE;
  bridge_api::bridge.height = SIDE;
  bridge_api::bridge.input_width = SIDE;
  bridge_api::bridge.input_height = SIDE;
  const std::string dumps = argv[3];
  std::string rome2 = Load(argv[1]);
  std::string thrones = Load(argv[2]);
  if (argc > 5) {
    // The faults that must fail: a line of the add-ons' text changed.
    constexpr std::array<std::array<const char*, 3>, 4> FAULTS = {{
        {"flag", "rt_host.sun_ao_whole_view = true;", ""},
        {"slot", "{.shader_hash = 0x66006BEA, .ao_slot = 7}", "{.shader_hash = 0x66006BEA, .ao_slot = 6}"},
        {"row", "{.shader_hash = 0xC8BD2B2F, .ao_slot = 7}", ""},
        {"install", "twattila::ao_readers::Install(AO_READERS);", ""},
    }};
    const auto fault = std::ranges::find_if(FAULTS, [&](const auto& planted) { return std::strcmp(planted[0], argv[5]) == 0; });
    CHECK(fault != FAULTS.end(), "no fault %s", argv[5]);
    size_t planted = 0;
    for (std::string* addon : {&rome2, &thrones}) {
      if (fault == FAULTS.end()) continue;
      if (const size_t place = addon->find((*fault)[1]); place != std::string::npos) {
        addon->replace(place, std::strlen((*fault)[1]), (*fault)[2]);
        ++planted;
      }
    }
    CHECK(planted != 0, "the fault %s was not planted", argv[5]);
    std::printf("PLANTED FAULT %s in %zu add-ons\n", argv[5], planted);
  }
  const std::string rome2_dump = dumps + "/dump_shader_twrome2_pack";
  const std::string thrones_dump = dumps + "/dump_shader_twthronesofbritannia_pack";
  CheckGame("Rome II", rome2, rome2_dump, &command);
  CheckGame("Thrones", thrones, thrones_dump, &command);
  CheckReaders(thrones, thrones_dump, argv[4], &command);
  CheckListed("Rome II", rome2, rome2_dump, 0);
  CheckListed("Thrones", thrones, thrones_dump, 20);
  CHECK(device->GetDeviceRemovedReason() == S_OK, "the device was lost");
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  std::fflush(stdout);
  // As tw_rt_state: the core's statics outlive the device here.
  std::_Exit(failures == 0 ? 0 : 1);
}
