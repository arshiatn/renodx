// The hit materials' one-frame log (src/games/twattila/rt_material_log.hpp), on the GPU: what it writes of draws whose state,
// textures, instances and maps are planted here must come out word for word (cell B; no game shader runs).
// B1 a terrain join's blend, depth, stencil and rasterizer state, its targets' formats and its constants; the same state again
//    writes nothing; CONTROL: one blend factor changed is written, and not as the first.
// B2 a G-buffer writer's draw: its layout, its textures' usage and flags, its burning instance and that one's place.
// B3 a point light's instances. B4 a rock's depth draw with and one without its material draw.
// B5 the F0 counts of a pair of maps under and over 0.04, and the compute stage as it was.
// log_tests.exe <tree root> <the dump of the game's shaders>
#include <windows.h>

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twattila/rt_material_log.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Hit materials log test";

using Microsoft::WRL::ComPtr;
namespace material = twattila::rt_material;
using twattila::frame_trace::Draw;

static int failures = 0;
static void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}
static void CheckText(const std::string& name, const std::string& text, const std::string& expected) {
  Check(text == expected, name);
  if (text != expected) std::printf("--- written:%s\n--- expected:%s\n", text.c_str(), expected.c_str());
}

static std::vector<uint8_t> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path tree = argv[1];
  const std::filesystem::path dump = argv[2];
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                  context.GetAddressOf()))) {
    std::printf("FAIL no device\n");
    return 1;
  }
  const auto make_buffer = [&](const void* data, UINT bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, bind, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &init, buffer.GetAddressOf());
    return buffer;
  };
  // A 2 x 1 texture of two RGBA8 texels.
  const auto make_texture = [&](uint32_t left, uint32_t right) {
    const D3D11_TEXTURE2D_DESC desc = {2, 1, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const std::array<uint32_t, 2> texels = {left, right};
    const D3D11_SUBRESOURCE_DATA init = {texels.data(), 8, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&desc, &init, texture.GetAddressOf());
    device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
    return view;
  };

  ComPtr<ID3DBlob> f0;
  const auto f0_source = Load(tree / "src/games/twattila/rt_material_f0.cs_5_0.hlsl");
  if (FAILED(D3DCompile(f0_source.data(), f0_source.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        f0.GetAddressOf(), nullptr))) {
    std::printf("FAIL rt_material_f0 does not compile\n");
    return 1;
  }
  constexpr std::array<uint32_t, 1> LIGHTS = {0x6426B042};
  material::log::Install(LIGHTS, {static_cast<const uint8_t*>(f0->GetBufferPointer()), f0->GetBufferSize()});

  // B1
  D3D11_BLEND_DESC blend_desc = {.AlphaToCoverageEnable = FALSE, .IndependentBlendEnable = TRUE};
  blend_desc.RenderTarget[0] = {TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_MAX, 0xF};
  blend_desc.RenderTarget[1] = {TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 0x7};
  D3D11_DEPTH_STENCIL_DESC depth_desc = {TRUE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_GREATER_EQUAL, TRUE, 0x3, 0xF0,
                                         {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_INCR, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_EQUAL},
                                         {D3D11_STENCIL_OP_ZERO, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_INVERT, D3D11_COMPARISON_ALWAYS}};
  D3D11_RASTERIZER_DESC raster_desc = {D3D11_FILL_SOLID, D3D11_CULL_FRONT, TRUE, 3, 0.5f, 1.5f, TRUE, TRUE, FALSE, FALSE};
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> depth;
  ComPtr<ID3D11RasterizerState> raster;
  device->CreateBlendState(&blend_desc, blend.GetAddressOf());
  device->CreateDepthStencilState(&depth_desc, depth.GetAddressOf());
  device->CreateRasterizerState(&raster_desc, raster.GetAddressOf());
  std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
  for (size_t slot = 0; slot < 2; ++slot) {
    const D3D11_TEXTURE2D_DESC desc = {4, 4, 1, 1, slot == 0 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT,
                                       D3D11_BIND_RENDER_TARGET, 0, 0};
    const CD3D11_RENDER_TARGET_VIEW_DESC view_desc(D3D11_RTV_DIMENSION_TEXTURE2D, slot == 0 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
    device->CreateRenderTargetView(texture.Get(), &view_desc, targets[slot].GetAddressOf());
  }
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth_view;
  const D3D11_TEXTURE2D_DESC depth_texture_desc = {4, 4, 1, 1, DXGI_FORMAT_D24_UNORM_S8_UINT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  const CD3D11_DEPTH_STENCIL_VIEW_DESC depth_view_desc(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D24_UNORM_S8_UINT, 0, 0, 0, D3D11_DSV_READ_ONLY_DEPTH);
  device->CreateTexture2D(&depth_texture_desc, nullptr, depth_texture.GetAddressOf());
  device->CreateDepthStencilView(depth_texture.Get(), &depth_view_desc, depth_view.GetAddressOf());
  const std::array<ID3D11RenderTargetView*, 2> bound = {targets[0].Get(), targets[1].Get()};
  context->OMSetRenderTargets(2, bound.data(), depth_view.Get());
  constexpr std::array<float, 4> FACTOR = {0.25f, 0.5f, 0.75f, 1.f};
  context->OMSetBlendState(blend.Get(), FACTOR.data(), 0xFFFF);
  context->OMSetDepthStencilState(depth.Get(), 2);
  context->RSSetState(raster.Get());
  const std::array<float, 4> constants = {1.f, -2.5f, 0.125f, 40.f};
  const auto join_constants = make_buffer(constants.data(), 16, D3D11_BIND_CONSTANT_BUFFER);
  context->PSSetConstantBuffers(3, 1, join_constants.GetAddressOf());
  Draw join = {.context = context.Get(), .vertex_shader = 0xB7DA3BEC, .pixel_shader = 0x4EF8E3EA, .count = 3, .instances = 1};
  const std::string join_state =
      "\n  blend state factor 0.25 0.5 0.75 1 mask 0000FFFF coverage 0 independent 1"
      "\n   rt0 f10 v10 blend 1 colour 5 6 1 alpha 2 1 5 write f"
      "\n   rt1 f27 v29 blend 1 colour 14 2 1 alpha 2 2 1 write 7"
      "\n   depth v45 flags 1 on 1 write 0 func 7 stencil 1 ref 2 read 3 write f0 front 3 3 1 7 back 8 6 2 1"
      "\n   raster fill 3 cull 2 ccw 1 bias 3 0.5 1.5 clip 1 scissor 1 multisample 0";
  const std::string join_buffers = "\n   b3 16 bytes: 1 -2.5 0.125 40";
  // The join's own material (listed as a writer) needs the game's shader made: not here.
  CheckText("B1 a join's state and constants", material::log::Read(join), join_state + join_buffers);
  CheckText("B1 the same state again: nothing", material::log::Read(join), "");
  constexpr std::array<float, 4> OTHER_FACTOR = {0.25f, 0.5f, 0.76f, 1.f};
  context->OMSetBlendState(blend.Get(), OTHER_FACTOR.data(), 0xFFFF);
  const std::string changed = material::log::Read(join);
  Check(!changed.empty() && changed != join_state + join_buffers, "B1 control, a blend factor changed: written, and not as the first");

  // B2, B5: vanilla's 066ED02C (rigidstandardfire), its maps as the add-on fills them.
  constexpr uint32_t WRITER = 0x066ED02C;
  const auto code = Load(dump / std::format("0x{:08X}.ps_4_0.cso", WRITER));
  const auto reflection = twattila::dxbc::ReadReflection(code);
  if (!reflection || !material::FamilyOf(WRITER)) {
    std::printf("FAIL 0x%08X is missing\n", WRITER);
    return 1;
  }
  const material::Map map = material::ReadMap(*reflection, *material::FamilyOf(WRITER));
  material::internal::maps.insert_or_assign(WRITER, map);
  // Reflectance 128 / 255 and 51 / 255 times a specular colour of 20 / 255 at most: F0 0.0394 (under 0.04) and 0.0157; the
  // second pair's 255 / 255 times 128 / 255: 0.502.
  const auto gloss = make_texture(0xFF008000u, 0xFF003300u);
  const auto colour = make_texture(0xFF141414u, 0xFF05140Au);
  const auto bright_gloss = make_texture(0xFF00FF00u, 0xFF00FF00u);
  const auto bright_colour = make_texture(0xFF800000u, 0xFF008000u);
  context->PSSetShaderResources(map.Slot(material::Role::GLOSS), 1, gloss.GetAddressOf());
  context->PSSetShaderResources(map.Slot(material::Role::SPECULAR_COLOUR), 1, colour.GetAddressOf());
  // Two instances: POSITION1-3 the rows, POSITION6 (burn in x); the second burns.
  std::array<float, 2 * 16> instances = {};
  for (size_t i = 0; i < instances.size(); ++i) instances[i] = static_cast<float>(i);
  instances[12] = 0.f;
  instances[16 + 12] = 0.625f;
  const auto instance_buffer = make_buffer(instances.data(), sizeof(instances), D3D11_BIND_VERTEX_BUFFER);
  constexpr UINT STRIDE = 64;
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(1, 1, instance_buffer.GetAddressOf(), &STRIDE, &OFFSET);
  const auto float4 = reshade::api::format::r32g32b32a32_float;
  Draw writer = {.context = context.Get(), .vertex_shader = 0x347F3DD9, .pixel_shader = WRITER, .indexed = true, .count = 36, .instances = 2};
  writer.layout = {{.semantic = "POSITION", .index = 0, .format = float4},
                   {.semantic = "POSITION", .index = 1, .format = float4, .slot = 1, .offset = 0, .per_instance = true},
                   {.semantic = "POSITION", .index = 2, .format = float4, .slot = 1, .offset = 16, .per_instance = true},
                   {.semantic = "POSITION", .index = 3, .format = float4, .slot = 1, .offset = 32, .per_instance = true},
                   {.semantic = "POSITION", .index = 6, .format = float4, .slot = 1, .offset = 48, .per_instance = true}};
  std::string textures = "\n  textures";
  for (size_t role = 0; role < material::ROLE_COUNT; ++role) {
    const auto which = static_cast<material::Role>(role);
    if (map.Slot(which) == material::NO_SLOT) continue;
    textures += std::format(" [{} t{}", std::ranges::find(material::ROLE_NAMES, which, &material::RoleName::role)->name, map.Slot(which));
    if (which == material::Role::GLOSS || which == material::Role::SPECULAR_COLOUR) {
      ComPtr<ID3D11Resource> resource;
      (which == material::Role::GLOSS ? gloss : colour)->GetResource(resource.GetAddressOf());
      textures += std::format(" {} 2x1 x1 mips 1 f28 v28 usage 1 bind 8 cpu 0 misc 0]", static_cast<const void*>(resource.Get()));
    } else {
      textures += " none bound]";
    }
  }
  Check(map.Slot(material::Role::GLOSS) != material::NO_SLOT && map.Slot(material::Role::SPECULAR_COLOUR) != material::NO_SLOT
            && map.Slot(material::Role::FIRE) != material::NO_SLOT,
        "B2 the writer's gloss, specular colour and fire maps are known");
  // The compute stage's own, to find again.
  const std::array<float, 4> other = {};
  const auto game_constants = make_buffer(other.data(), 16, D3D11_BIND_CONSTANT_BUFFER);
  context->CSSetConstantBuffers(0, 1, game_constants.GetAddressOf());
  context->CSSetShaderResources(1, 1, bright_gloss.GetAddressOf());
  CheckText("B2 a writer's draw, its second instance burning", material::log::Read(writer),
            std::format("\n  material family {} vertices 36 instances 2"
                        "\n  layout POSITION0 f2 vb0+0 POSITION1 f2 vb1+0 instanced POSITION2 f2 vb1+16 instanced POSITION3 f2 vb1+32 instanced"
                        " POSITION6 f2 vb1+48 instanced",
                        static_cast<int>(map.family))
                + textures + "\n  burning [1 burn 0.625 at 19 23 27]");
  ComPtr<ID3D11Buffer> constants_after;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views_after;
  ComPtr<ID3D11ComputeShader> shader_after;
  ComPtr<ID3D11UnorderedAccessView> target_after;
  context->CSGetConstantBuffers(0, 1, constants_after.GetAddressOf());
  for (UINT slot = 0; slot < 2; ++slot) context->CSGetShaderResources(slot, 1, views_after[slot].GetAddressOf());
  context->CSGetShader(shader_after.GetAddressOf(), nullptr, nullptr);
  context->CSGetUnorderedAccessViews(0, 1, target_after.GetAddressOf());
  Check(constants_after == game_constants && !views_after[0] && views_after[1] == bright_gloss && !shader_after && !target_after,
        "B5 the compute stage as it was");
  instances[16 + 12] = 0.f;
  context->UpdateSubresource(instance_buffer.Get(), 0, nullptr, instances.data(), 0, 0);
  Check(material::log::Read(writer).find("burning") == std::string::npos, "B2 control, none burns: no burning instance");
  context->PSSetShaderResources(map.Slot(material::Role::GLOSS), 1, bright_gloss.GetAddressOf());
  context->PSSetShaderResources(map.Slot(material::Role::SPECULAR_COLOUR), 1, bright_colour.GetAddressOf());
  material::log::Read(writer);

  // B3: a light an instance: POSITION1 its colour, POSITION2 its place and reach.
  const std::array<float, 16> lights = {1, 0.5f, 0.25f, 0, 100, 20, -300, 15, 0.1f, 0.2f, 0.3f, 0, 7, 8, 9, 10};
  const auto light_buffer = make_buffer(lights.data(), sizeof(lights), D3D11_BIND_VERTEX_BUFFER);
  constexpr UINT LIGHT_STRIDE = 32;
  context->IASetVertexBuffers(1, 1, light_buffer.GetAddressOf(), &LIGHT_STRIDE, &OFFSET);
  Draw light = {.context = context.Get(), .vertex_shader = 1, .pixel_shader = LIGHTS[0], .indexed = true, .count = 60, .instances = 1, .first_instance = 1};
  light.layout = {{.semantic = "POSITION", .index = 1, .format = float4, .slot = 1, .offset = 0, .per_instance = true},
                  {.semantic = "POSITION", .index = 2, .format = float4, .slot = 1, .offset = 16, .per_instance = true}};
  CheckText("B3 a light, from the draw's first instance on", material::log::Read(light),
            "\n  light instances 1 [at 7 8 9 reach 10 colour 0.1 0.2 0.3]");

  // B4
  Draw rock = {.context = context.Get(), .vertex_shader = 0xE03E161C, .pixel_shader = 0, .indexed = true, .count = 300, .instances = 4, .first = 60};
  CheckText("B4 a rock's depth draw", material::log::Read(rock), "\n  depth draw 0");
  rock.first = 360;
  CheckText("B4 the next", material::log::Read(rock), "\n  depth draw 1");
  rock.vertex_shader = 0x758C250B;
  rock.first_instance = 4;
  CheckText("B4 control, its mesh with other instances", material::log::Read(rock), "\n  material draw of no depth draw (depth draw 1: its mesh, other instances)");
  rock.first_instance = 0;
  constexpr UINT OTHER_OFFSET = 32;
  context->IASetVertexBuffers(1, 1, light_buffer.GetAddressOf(), &LIGHT_STRIDE, &OTHER_OFFSET);
  CheckText("B4 control, its mesh with the instance buffer from another place", material::log::Read(rock),
            "\n  material draw of no depth draw (depth draw 1: its mesh, other instances)");
  context->IASetVertexBuffers(1, 1, light_buffer.GetAddressOf(), &LIGHT_STRIDE, &OFFSET);
  CheckText("B4 the second one's material draw", material::log::Read(rock), "\n  material draw of depth draw 1");
  rock.first = 999;
  CheckText("B4 control, another mesh's", material::log::Read(rock), "\n  material draw of no depth draw");

  // The frame after. The F0 counts: half the first pair's 4,096 at 0.0157 (bin 2), half at 0.0394 (bin 4); the second pair's
  // all at 0.502 (bin 14).
  rock.next_frame = true;
  CheckText("B4, B5 the frame's end", material::log::Read(rock),
            std::format("\n  depth draws 2, without a material draw 1: 0"
                        "\n  F0 bins under 0.005 0.01 0.02 0.03 0.04 0.05 0.06 0.07 0.08 0.1 0.15 0.2 0.3 0.5 0.8 1; pairs left out 0"
                        "\n  F0 family {} pairs 2: 0 0 2048 0 2048 0 0 0 0 0 0 0 0 0 4096 0",
                        static_cast<int>(map.family)));
  CheckText("B5 once", material::log::Read(rock), "");
  std::printf("%s: %d failed; peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
