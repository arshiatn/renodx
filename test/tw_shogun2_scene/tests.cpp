// Shogun 2's add-on headers (ray_tracing.hpp, object_velocity.hpp) on the GPU with the game's own shaders (their csos).
// 1. Motion (TestMotion): the shaders of moving things that write no velocity of their own, ships' 0x3E7B4490, banner plates'
//    0xE093C89F, burning ones' 0xE872F033, are in MOTION_SHADERS, and their motion shader, through the game's input layout, puts every
//    corner (random, w too) where the game's does (SV_Position, bit for bit: the merge compares depths), its two clip positions the
//    corner's world through both cameras (1e-5 of the terms' sum). CONTROL: 0x41913E64's motion shader on 0xE872F033's corners (their
//    w) is apart. Banner plates' last clip position is their corner's by last frame's rows, which their instances carry (inputs 9-11);
//    with those rows 0, by this frame's.
// 2. The rays' scene (TestScene): Install's own init_pipeline handlers classify the shaders, then SceneDraw takes each draw as listed:
//    soldiers and horses every frame, ropes whole and every frame, models in the shroud whole, leaves and campaign trees kept from
//    their pixel shader's own cut-off on (SceneShader::mask_limit), none by the game's one value; both far tree card sets facing the sun; the campaign's flags in a shadow map
//    through their out-of-view capture, in the main view's own depth-only draws not at all. What waves (cloth, sails, their symbols, models
//    the wind bends, ropes, flags) every frame and never as a soldier, in the shadow passes' list too (TestSoldiers). Captured in two
//    frames whose time, matrix or vertices alone changed, in the same buffers, each of its corners is where the game's vertex shader puts
//    it in that frame, bit for bit (TestWaving), a shader the add-on replaces too; two ships' sails of one mesh both, two cloths of one buffer too. CONTROL: the two
//    frames are apart.
//    Every caster out of view that moves (TestOutOfView: SCENE_SHADERS' and the campaign's flags in a shadow map), through Capture: with
//    a main view that sees nothing each corner, under the game's own input layout, is where its capture version puts it with every input by its
//    name (tw_shogun2_shaders part 11: where the game's does),
//    bit for bit; with one that sees everything each triangle is a point. A triangle with a faded card's corner (no number) is not judged.
//    Every version of ours that stands in for a vertex shader of the game's (TestInputRegisters: captures, rows, motion, records) has each
//    input in the register the game's shader has it in: the game's input layout stays bound and feeds registers.
//    The campaign's trees out of view (TestCampaignTree): SCENE_SHADERS has their shadow pass's draws (0xBBB96766 with 0xC50046F7, its t0)
//    placed; the capture puts every corner where the game's TEXCOORD0 does (1e-5 of the terms' sum) with the game's UV (as halves), an
//    instance's rows put its corner there too (1e-5), and the rows left out are those whose origin is in the view by the CPU, some and not
//    all of them; none without a view.
// 3. The traced sun for every reader of the game's shadow mask (TestSunMask): OnSunDraw and its finalize callback with made traced
//    values, 3840 x 2160 with 2560 x 1440 rendered: the mask then holds what the sun light draw itself takes (shaders/rt_sun.hlsli
//    RtSunVisibility: the traced sun, or with Rays Replace Shadow Maps off or on the campaign map, 0xC3E0E939, the darker of the two) at every render pixel, nothing
//    outside; once a frame; untouched without a trace this frame, with Sun Shadows off and for a mask the game can't write either.
// 4. The menu figures' clamp (TestMenuFigures, menu_figures.hpp): on a target the game made with 8 bits (in the menus, and the
//    interface's in a battle, where a naval battle draws 0xA406D4BE see-through), upgraded by a clone, drawn to by either's handle,
//    on the back buffer, on a target nobody saw being made and without a target; not on the scene's own 16-bit target. The callback
//    itself, from the draw's first bound view, for both of their shaders.
// 5. The rays leave from the water (TestWaterSurface): a frame as the game draws it: the sun light draw, a water draw (a river's, the sea's)
//    whose mark, normal and roughness stand in the G-buffer, the reflections' first pass. With Ray-Traced Water Reflections on the reflections
//    are asked for there and not before, from a depth that holds this frame's water (the river's mesh, the sea's plane, or what the game's depth
//    has where the draw wrote it) and the scene elsewhere; the resolve gets the mask and the game's march is left out. With the row off the
//    march stays and the resolve gets no mask.
//    Ray Reconstruction's guides (TestDecalColour): what the lit decals wrote into the G-buffer's colour after the sun light draw stands in the
//    diffuse albedo once the game copies its lit scene (0xA205FC84, whose draw has the callback), with Ray Reconstruction only.
//    The light of what the rays meet (TestKeptLight): last frame's picture is taken from the game's copy of the lit scene, which then has to
//    run, with the reflections or the paths on and no evaluation of the helper's in the last frame. The sun light draw's G-buffer is let go
//    one frame after the last such draw.
// The D3D11 debug layer (where installed) stays silent.
// tests.exe <the game's csos> [plain: no debug layer, as players run it]
#include <windows.h>

#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

#include "src/games/twshogun2completeedition/menu_figures.hpp"
#include "src/games/twshogun2completeedition/object_velocity.hpp"
#include "src/games/twshogun2completeedition/ray_tracing.hpp"

using Microsoft::WRL::ComPtr;
using api_event = reshade::addon_event;
namespace action = renodx::utils::command_action;
namespace core = twattila::rt_scene::internal;
namespace rays = twshogun2::ray_tracing;
using twattila::dlaa_bridge::bridge;
using twattila::rt_scene::SceneShader;

// ---- ReShade: the exports the add-on's headers call and the event lists they register in.
static std::array<std::vector<void*>, 512> event_lists;
extern "C" __declspec(dllexport) const char* const NAME = "Shogun 2 scene test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event event, void* callback) { event_lists[static_cast<size_t>(event)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event event, void* callback) { ReShadeRegisterEvent(event, callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event event, void* callback) { std::erase(event_lists[static_cast<size_t>(event)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event event, void* callback) { ReShadeUnregisterEvent(event, callback); }
}

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr std::array<UINT, 2> RENDER = {2560, 1440};

int failures = 0;
std::string folder;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device mock_device;
mock::CommandList mock_list;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  failures += passed ? 0 : 1;
}

std::vector<uint8_t> GameCode(const char* name, const char* stage) {
  std::ifstream file(folder + "/0x" + name + "." + stage + "_5_0.cso", std::ios::binary);
  std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (code.empty()) {
    std::printf("FAIL setup: no 0x%s.%s_5_0.cso\n", name, stage);
    std::exit(2);
  }
  return code;
}

ComPtr<ID3D11Buffer> Buffer(const void* data, UINT bytes, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, (data != nullptr) ? &initial : nullptr, buffer.GetAddressOf());
  return buffer;
}

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, texture.GetAddressOf());
  return texture;
}

ComPtr<ID3D11ShaderResourceView> View(ID3D11Resource* resource) {
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(resource, nullptr, view.GetAddressOf());
  return view;
}

// ---- 1. Motion.

using Corner = std::array<std::array<float, 4>, 16>;  // an input register each
using Values = std::vector<std::array<float, 4>>;

// A Corner's input layout for the game's vertex shader `code` (null: it could not be made); with `bound`: its elements by their names for that
// shader, whatever registers it reads them from.
ComPtr<ID3D11InputLayout> CornerLayout(std::span<const uint8_t> code, std::span<const uint8_t> bound = {}) {
  if (bound.empty()) bound = code;
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf()));
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (UINT index = 0; index < shader_desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    const DXGI_FORMAT format = (input.ComponentType == D3D_REGISTER_COMPONENT_UINT32) ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT;
    // The soldiers' v16 (0xA22FA941's TEXCOORD7, which nothing here reads) lies past a Corner: the last input's bytes.
    elements.push_back({input.SemanticName, input.SemanticIndex, format, 0, std::min(input.Register, 15u) * 16, D3D11_INPUT_PER_VERTEX_DATA, 0});
  }
  ComPtr<ID3D11InputLayout> layout;
  device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), bound.data(), bound.size(), layout.GetAddressOf());
  return layout;
}

// `count` of `buffer`'s float4s from `first`.
Values ReadBuffer(ID3D11Buffer* buffer, UINT first, UINT count) {
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  const D3D11_BOX range = {.left = first * 16, .top = 0, .front = 0, .right = (first + count) * 16, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &range);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  Values result(count);
  std::memcpy(result.data(), mapped.pData, staging_desc.ByteWidth);
  context->Unmap(staging.Get(), 0);
  return result;
}

// `count` outputs of `semantic`, from its index `first` on, of the vertex shader `code` for each of `corners` (one behind the other), streamed out; the input
// layout made from the game's vertex shader `layout_code` (`by_name`: its elements by their names for `code`).
Values StreamOut(std::span<const uint8_t> code, std::span<const uint8_t> layout_code, const char* semantic, UINT count, const std::vector<Corner>& corners,
                 ID3D11Buffer* camera, ID3D11Buffer* motion, UINT first = 0, bool by_name = false) {
  std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
  for (UINT index = 0; index < count; ++index) entries.push_back({.SemanticName = semantic, .SemanticIndex = first + index, .ComponentCount = 4});
  const UINT stride = count * 16;
  const auto corner_count = static_cast<UINT>(corners.size());
  const auto layout = CornerLayout(layout_code, by_name ? code : layout_code);
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11GeometryShader> stream;
  if (!layout
      || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, vertex_shader.GetAddressOf()))
      || FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), count, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                             nullptr, stream.GetAddressOf()))) {
    Check(false, "motion: a shader's stream output (%s)", semantic);
    return Values(corners.size() * count);
  }
  const auto vertices = Buffer(corners.data(), corner_count * static_cast<UINT>(sizeof(Corner)), D3D11_BIND_VERTEX_BUFFER);
  const auto out = Buffer(nullptr, corner_count * stride, D3D11_BIND_STREAM_OUTPUT);
  const UINT vertex_stride = sizeof(Corner);
  const UINT offset = 0;
  context->IASetInputLayout(layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &vertex_stride, &offset);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  const std::array<ID3D11Buffer*, 5> constants = {camera, camera, camera, camera, camera};  // the wind's and scales' too: any values
  context->VSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->VSSetConstantBuffers(12, 1, &motion);
  context->GSSetShader(stream.Get(), nullptr, 0);
  context->SOSetTargets(1, out.GetAddressOf(), &offset);
  context->Draw(corner_count, 0);
  context->ClearState();
  return ReadBuffer(out.Get(), 0, corner_count * count);
}

size_t Apart(const Values& values, const Values& others) {
  size_t apart = 0;
  for (size_t index = 0; index < values.size(); ++index) apart += (std::memcmp(&values[index], &others[index], 16) != 0) ? 1 : 0;
  return apart;
}

void TestMotion() {
  std::mt19937 random(7);
  std::uniform_real_distribution<float> spread(-1.f, 1.f);
  std::array<float, 256 * 4> camera = {};
  for (auto& value : camera) value = spread(random);
  twattila::object_motion::MotionConstants motion;
  for (auto& value : motion.current) value = spread(random);
  for (auto& value : motion.previous) value = spread(random);
  const auto camera_buffer = Buffer(camera.data(), sizeof(camera), D3D11_BIND_CONSTANT_BUFFER);
  const auto motion_buffer = Buffer(&motion, sizeof(motion), D3D11_BIND_CONSTANT_BUFFER);
  std::vector<Corner> corners(3000);
  for (auto& corner : corners) {
    for (auto& input : corner) input = {spread(random), spread(random), spread(random), spread(random)};
    // The object's place, this frame's and last frame's.
    for (int row = 0; row < 6; ++row) corner[6 + row][3] *= 200.f;
  }
  // Every fourth instance without last frame's rows.
  for (size_t index = 0; index < corners.size(); index += 4) corners[index][9] = corners[index][10] = corners[index][11] = {};
  const auto& table = twshogun2::object_velocity::internal::MOTION_SHADERS;
  const auto common = std::ranges::find(table, 0x41913E64u, &twattila::object_motion::MotionShader::hash);
  for (const char* name : {"41913E64", "3E7B4490", "E093C89F", "E872F033"}) {
    const auto entry = std::ranges::find(table, static_cast<uint32_t>(std::stoul(name, nullptr, 16)), &twattila::object_motion::MotionShader::hash);
    if (entry == table.end()) {
      Check(false, "motion: 0x%s has no motion shader", name);
      continue;
    }
    const bool burning = std::strcmp(name, "E872F033") == 0;
    const auto game = GameCode(name, "vs");
    const auto game_place = StreamOut(game, game, "SV_Position", 1, corners, camera_buffer.Get(), nullptr);
    const auto place = StreamOut(entry->motion_shader, game, "SV_Position", 1, corners, camera_buffer.Get(), motion_buffer.Get());
    const auto clips = StreamOut(entry->motion_shader, game, "TEXCOORD", 2, corners, camera_buffer.Get(), motion_buffer.Get());
    size_t clips_apart = 0;
    float reach = 0.f;
    for (size_t index = 0; index < corners.size(); ++index) {
      const auto& corner = corners[index];
      const std::array<float, 4> local = {corner[0][0], corner[0][1], corner[0][2], burning ? corner[0][3] : 1.f};
      for (const auto& [rows, clip, place_input] :
           {std::tuple(&motion.current, &clips[index * 2], 6),
            std::tuple(&motion.previous, &clips[(index * 2) + 1], (std::strcmp(name, "E093C89F") == 0 && index % 4 != 0) ? 9 : 6)}) {
        std::array<float, 4> world = {0.f, 0.f, 0.f, local[3]};
        std::array<float, 4> world_size = {0.f, 0.f, 0.f, std::fabs(local[3])};
        for (int row = 0; row < 3; ++row) {
          for (int column = 0; column < 4; ++column) {
            world[row] += corner[place_input + row][column] * local[column];
            world_size[row] += std::fabs(corner[place_input + row][column] * local[column]);
          }
        }
        for (int row = 0; row < 4; ++row) {
          float expected = 0.f;
          float size = 0.f;
          for (int column = 0; column < 4; ++column) {
            expected += (*rows)[(row * 4) + column] * world[column];
            size += std::fabs((*rows)[(row * 4) + column]) * world_size[column];
          }
          clips_apart += (std::fabs((*clip)[row] - expected) <= 1e-5f * size) ? 0 : 1;
        }
      }
      reach = std::max(reach, std::fabs(game_place[index][0]));
    }
    const size_t apart = Apart(place, game_place);
    Check(apart == 0 && clips_apart == 0 && reach > 1.f, "motion: 0x%s: %zu of %zu corners not where the game's are, %zu clip values wrong", name, apart,
          corners.size(), clips_apart);
    if (!burning) continue;
    const size_t control = Apart(StreamOut(common->motion_shader, game, "SV_Position", 1, corners, camera_buffer.Get(), motion_buffer.Get()), game_place);
    Check(control > corners.size() / 2, "CONTROL motion: 0x41913E64's motion shader on burning corners: %zu not where the game's are", control);
  }
}

// ---- 2. The rays' scene.

void InitPipeline(const std::vector<uint8_t>& code, reshade::api::pipeline_subobject_type type, void* shader) {
  reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
  const reshade::api::pipeline_subobject subobject = {type, 1, &desc};
  const std::vector<void*> handlers = event_lists[static_cast<size_t>(api_event::init_pipeline)];
  for (void* handler : handlers) {
    reinterpret_cast<reshade::addon_event_traits<api_event::init_pipeline>::decl>(handler)(
        &mock_device, reshade::api::pipeline_layout{0}, 1u, &subobject, reshade::api::pipeline{reinterpret_cast<uint64_t>(shader)});
  }
}

struct SceneCase {
  const char* name;
  const char* vertex_shader;
  const char* pixel_shader;
  bool taken = true;
  bool foliage = false;
  bool dynamic = false;
  float cutoff = 0.f;       // its pixel shader's own (0: not judged)
  bool card = false;        // its capture version, facing the sun
  int targets = 3;          // G-buffer targets bound (0: a depth alone)
  UINT depth_size = WIDTH;  // its depth's width
  bool out_of_view = false;
  bool rigid = false;       // moves, but is no soldier
  bool every_draw = false;  // each of its draws, though one with its key was captured this frame
};

constexpr auto SCENE_CASES = std::to_array<SceneCase>({
    {.name = "soldiers", .vertex_shader = "F4247819", .pixel_shader = "82ADE3FD", .foliage = true, .dynamic = true},
    {.name = "soldiers with blood", .vertex_shader = "50B8726E", .pixel_shader = "2DC21B04", .foliage = true, .dynamic = true},
    {.name = "soldiers without the animation map", .vertex_shader = "EBF55FDB", .pixel_shader = "E4F92A92", .foliage = true, .dynamic = true},
    {.name = "the same with blood", .vertex_shader = "AD51E3F1", .pixel_shader = "740DD2DF", .foliage = true, .dynamic = true},
    {.name = "ropes", .vertex_shader = "AAEF741B", .pixel_shader = "B1EA6CC7", .dynamic = true, .rigid = true},
    {.name = "models in the shroud", .vertex_shader = "41913E64", .pixel_shader = "DA00B8BA"},
    {.name = "models with symbols", .vertex_shader = "FDDE447A", .pixel_shader = "71813898"},
    {.name = "ships", .vertex_shader = "3E7B4490", .pixel_shader = "6312754C"},
    {.name = "leaves", .vertex_shader = "F04F45BE", .pixel_shader = "09117812", .foliage = true, .cutoff = 50.f / 255.f},
    {.name = "grass", .vertex_shader = "B7A0270E", .pixel_shader = "8A716BD4", .foliage = true},
    {.name = "campaign trees", .vertex_shader = "BBB96766", .pixel_shader = "7E28C38F", .foliage = true, .cutoff = 64.f / 255.f},
    {.name = "cloth", .vertex_shader = "BDFF60D4", .pixel_shader = "0FBCC65A", .foliage = true, .dynamic = true, .every_draw = true},
    {.name = "sails", .vertex_shader = "D5EA871E", .pixel_shader = "BD5BC56A", .foliage = true, .dynamic = true, .rigid = true, .every_draw = true},
    {.name = "sail symbols", .vertex_shader = "B6498207", .pixel_shader = "23FE98A1", .foliage = true, .dynamic = true, .rigid = true, .every_draw = true},
    {.name = "models the wind bends", .vertex_shader = "0798A33F", .pixel_shader = "557A56D5", .foliage = true, .dynamic = true, .rigid = true},
    {.name = "sprite soldiers", .vertex_shader = "03FB2979", .pixel_shader = "F2EA92DF", .foliage = true, .dynamic = true, .card = true},
    {.name = "models with a cut-out", .vertex_shader = "41913E64", .pixel_shader = "AECABA3F", .foliage = true},
    {.name = "far trees", .vertex_shader = "FAAE535B", .pixel_shader = "7D0C2424", .foliage = true, .dynamic = true, .card = true},
    {.name = "far trees, the other cards", .vertex_shader = "4B0E8CE6", .pixel_shader = "7D0C2424", .foliage = true, .dynamic = true, .card = true},
    {.name = "campaign flags", .vertex_shader = "40E181C2", .pixel_shader = "4503BAA2", .foliage = true, .dynamic = true, .rigid = true},
    {.name = "campaign flags in a shadow map", .vertex_shader = "40E181C2", .pixel_shader = "4503BAA2", .foliage = true, .dynamic = true, .targets = 0,
     .depth_size = 4096, .out_of_view = true, .rigid = true},
    {.name = "campaign flags in the view's depth alone", .vertex_shader = "40E181C2", .pixel_shader = "4503BAA2", .taken = false, .targets = 0},
    {.name = "ropes in a shadow map", .vertex_shader = "AAEF741B", .pixel_shader = "B1EA6CC7", .taken = false, .targets = 0, .depth_size = 4096},
    {.name = "a G-buffer of another size", .vertex_shader = "41913E64", .pixel_shader = "DA00B8BA", .taken = false, .depth_size = 4096},
    {.name = "one target alone", .vertex_shader = "41913E64", .pixel_shader = "DA00B8BA", .taken = false, .targets = 1},
});

void TestScene() {
  constexpr float LEAVES = 50.f / 255.f;  // their pixel shader's
  Check(std::fabs(core::leaf_cutoff - LEAVES) < 1e-6f, "scene: the bridge's leaf cut-off %.4f (the leaves' own %.4f)", core::leaf_cutoff, LEAVES);
  // The bridge as it stands with the ray tracing on, without its helper: PrepareBridge finds it made.
  bridge.started = true;
  device.As(&bridge.device);
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.ray_tracing = true;
  twshogun2::upscaling::SetUse({.ray_tracing = true});
  if (!twshogun2::upscaling::PrepareBridge(device.Get(), WIDTH, HEIGHT)) {
    Check(false, "scene: the made bridge is not taken");
    return;
  }
  rays::internal::state.depth_size = {WIDTH, HEIGHT};
  rays::internal::state.settings.sprite_shadows = true;
  for (const auto& scene_case : SCENE_CASES) {
    const auto vertex_code = GameCode(scene_case.vertex_shader, "vs");
    const auto pixel_code = GameCode(scene_case.pixel_shader, "ps");
    ComPtr<ID3D11VertexShader> vertex_shader;
    ComPtr<ID3D11PixelShader> pixel_shader;
    device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, vertex_shader.GetAddressOf());
    device->CreatePixelShader(pixel_code.data(), pixel_code.size(), nullptr, pixel_shader.GetAddressOf());
    InitPipeline(vertex_code, reshade::api::pipeline_subobject_type::vertex_shader, vertex_shader.Get());
    InitPipeline(pixel_code, reshade::api::pipeline_subobject_type::pixel_shader, pixel_shader.Get());
    const UINT depth_height = (scene_case.depth_size == WIDTH) ? HEIGHT : scene_case.depth_size;
    ComPtr<ID3D11DepthStencilView> depth_view;
    device->CreateDepthStencilView(Texture(scene_case.depth_size, depth_height, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr,
                                   depth_view.GetAddressOf());
    std::array<ComPtr<ID3D11RenderTargetView>, 3> targets;
    std::array<ID3D11RenderTargetView*, 3> bound = {};
    for (int target = 0; target < scene_case.targets; ++target) {
      device->CreateRenderTargetView(Texture(scene_case.depth_size, depth_height, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr,
                                     targets[target].GetAddressOf());
      bound[target] = targets[target].Get();
    }
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->OMSetRenderTargets(static_cast<UINT>(scene_case.targets), bound.data(), depth_view.Get());
    SceneShader shader = {.hash = static_cast<uint32_t>(std::stoul(scene_case.vertex_shader, nullptr, 16))};
    const bool taken = rays::HOST.scene_draw(context.Get(), &shader);
    context->ClearState();
    context->Flush();  // the case's 4K targets freed now
    if (!scene_case.taken) {
      Check(!taken, "scene: %s: %s", scene_case.name, taken ? "taken" : "left out");
      continue;
    }
    // Where its limit keeps the mask from (-1: none known, or worked out from constants).
    float kept_from = -1.f;
    if (const auto* limit = shader.mask_limit; limit != nullptr && limit->registers.empty()) {
      const std::array<twattila::rt_scene::MaskSteps::Step, 2> line = {limit->steps[limit->factor], limit->steps[limit->offset]};
      if (std::ranges::all_of(line, [](const auto& step) { return step.operation == twattila::rt_scene::MaskSteps::Operation::NUMBER; })) {
        kept_from = -std::bit_cast<float>(line[1].number) / std::bit_cast<float>(line[0].number);
      }
    }
    Check(taken && shader.foliage == scene_case.foliage && shader.dynamic == scene_case.dynamic
              && shader.rigid == scene_case.rigid && shader.every_draw == scene_case.every_draw
              && shader.alpha_cutoff == 0.f && (scene_case.cutoff == 0.f || std::fabs(kept_from - scene_case.cutoff) < 1e-6f)
              && shader.sun_facing == scene_case.card
              && shader.capture_shader.empty() == !(scene_case.card || scene_case.out_of_view)
              && shader.cascade_keep.empty() == !scene_case.out_of_view && shader.cascade_world == scene_case.out_of_view,
          "scene: %s: %s, %s, %s%s%s, kept from %.4f, the game's one cut-off %.4f, %s, %s", scene_case.name, taken ? "in" : "LEFT OUT", shader.foliage ? "masked" : "whole",
          shader.dynamic ? "every frame" : "once", shader.every_draw ? " each draw" : "", shader.rigid ? " no soldier" : "", kept_from, shader.alpha_cutoff, shader.sun_facing ? "facing the sun" : "as drawn",
          shader.cascade_keep.empty() ? "in view" : "out of view");
  }
}

// The shadow passes' moving draws: only the two soldiers' count as soldiers (rt_core's `unit`); each draw of the sails is taken, as in
// view (their matrix is not in the key), of no other (a thin cloth's four cascades would shade four times).
void TestSoldiers() {
  for (const auto& shader : rays::SCENE_SHADERS) {
    if (!shader.dynamic) continue;
    const bool soldier = !shader.rigid && !shader.thin && !shader.grass && !shader.sun_facing;
    Check(soldier == (shader.hash == 0xA22FA941u || shader.hash == 0x1E0425DEu), "scene: shadow draws of 0x%08X: %s", shader.hash,
          soldier ? "soldiers" : "no soldiers");
    Check(shader.every_draw == (shader.hash == 0xA42F9EDEu || shader.hash == 0xF7EDF855u), "scene: shadow draws of 0x%08X: %s", shader.hash,
          shader.every_draw ? "each draw" : "one a key");
  }
}

struct WavingCase {
  const char* name;
  const char* vertex_shader;
  const char* pixel_shader;
  size_t first_row = 0;   // the constants that move it (one buffer for b0-b4), changed between the frames
  size_t rows = 0;        // none: the processor moves it, its vertices change
  bool twice = false;     // drawn twice a frame too, its matrix (two ships) or its vertices written anew between the draws
  bool replaced = false;  // the add-on's own version is drawn (shaders/clothvelocity00, flagvelocity00): other bytes, the game's hash
};

constexpr auto WAVING_CASES = std::to_array<WavingCase>({
    {.name = "models the wind bends", .vertex_shader = "0798A33F", .pixel_shader = "557A56D5", .first_row = 35, .rows = 1},  // time_in_sec
    {.name = "campaign flags", .vertex_shader = "40E181C2", .pixel_shader = "4503BAA2", .first_row = 35, .rows = 1, .replaced = true},
    {.name = "sails", .vertex_shader = "D5EA871E", .pixel_shader = "BD5BC56A", .rows = 3, .twice = true},  // world_matrix
    {.name = "sail symbols", .vertex_shader = "B6498207", .pixel_shader = "23FE98A1", .rows = 3, .twice = true},
    {.name = "cloth", .vertex_shader = "BDFF60D4", .pixel_shader = "0FBCC65A", .twice = true, .replaced = true},
});

// SceneDraw, then rt_core's Capture, frame after frame in the same buffers (their key stays), against the game's vertex shader streamed out
// with each frame's constants and vertices. After TestScene (its bridge). Without the masks: their atlas is not this test's.
void TestWaving() {
  constexpr UINT CORNERS = 3000;
  std::mt19937 random(17);
  std::uniform_real_distribution<float> spread(-1.f, 1.f);
  auto& runtime = core::runtime;
  runtime.settings = {.sun_shadows = true};
  runtime.frame = 1000;
  for (const auto& waving : WAVING_CASES) {
    std::array<std::array<float, 256 * 4>, 2> constants = {};
    std::array<std::vector<Corner>, 2> corners = {std::vector<Corner>(CORNERS)};
    for (auto& value : constants[0]) value = spread(random);
    for (auto& corner : corners[0]) {
      for (auto& input : corner) input = {spread(random), spread(random), spread(random), spread(random)};
    }
    constants[1] = constants[0];
    corners[1] = corners[0];
    for (size_t value = waving.first_row * 4; value < (waving.first_row + waving.rows) * 4; ++value) constants[1][value] = spread(random);
    if (waving.rows == 0) {
      for (auto& corner : corners[1]) corner[0] = {spread(random), spread(random), spread(random), spread(random)};
    }
    const auto game = GameCode(waving.vertex_shader, "vs");
    std::array<Values, 2> game_places;
    for (size_t frame = 0; frame < 2; ++frame) {
      const auto frame_constants = Buffer(constants[frame].data(), sizeof(constants[frame]), D3D11_BIND_CONSTANT_BUFFER);
      game_places[frame] = StreamOut(game, game, "SV_Position", 1, corners[frame], frame_constants.Get(), nullptr);
    }
    const size_t moved = Apart(game_places[0], game_places[1]);
    Check(moved > CORNERS / 2, "CONTROL waving: %s: %zu of %u corners moved between the two frames", waving.name, moved, CORNERS);

    SceneShader shader = {.hash = static_cast<uint32_t>(std::stoul(waving.vertex_shader, nullptr, 16))};
    std::vector<uint8_t> drawn = game;
    if (waving.replaced) {
      ComPtr<ID3DBlob> replacement;
      D3DSetBlobPart(game.data(), game.size(), D3D_BLOB_PRIVATE_DATA, 0, "RenoDX", 6, replacement.GetAddressOf());
      const auto* bytes = static_cast<const uint8_t*>(replacement->GetBufferPointer());
      drawn.assign(bytes, bytes + replacement->GetBufferSize());
      core::game_code.erase(shader.hash);  // TestScene's
    }
    const auto pixel_code = GameCode(waving.pixel_shader, "ps");
    ComPtr<ID3D11VertexShader> vertex_shader;
    ComPtr<ID3D11PixelShader> pixel_shader;
    device->CreateVertexShader(drawn.data(), drawn.size(), nullptr, vertex_shader.GetAddressOf());
    device->CreatePixelShader(pixel_code.data(), pixel_code.size(), nullptr, pixel_shader.GetAddressOf());
    InitPipeline(drawn, reshade::api::pipeline_subobject_type::vertex_shader, vertex_shader.Get());
    InitPipeline(pixel_code, reshade::api::pipeline_subobject_type::pixel_shader, pixel_shader.Get());
    const auto layout = CornerLayout(game);
    const auto vertex_buffer = Buffer(corners[0].data(), CORNERS * static_cast<UINT>(sizeof(Corner)), D3D11_BIND_VERTEX_BUFFER);
    const auto constant_buffer = Buffer(constants[0].data(), sizeof(constants[0]), D3D11_BIND_CONSTANT_BUFFER);
    ComPtr<ID3D11DepthStencilView> depth_view;
    device->CreateDepthStencilView(Texture(WIDTH, HEIGHT, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, depth_view.GetAddressOf());
    std::array<ComPtr<ID3D11RenderTargetView>, 3> targets;
    for (auto& target : targets) {
      device->CreateRenderTargetView(Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr, target.GetAddressOf());
    }
    const std::array<ID3D11RenderTargetView*, 3> bound = {targets[0].Get(), targets[1].Get(), targets[2].Get()};
    const std::array<ID3D11Buffer*, 5> slots = {constant_buffer.Get(), constant_buffer.Get(), constant_buffer.Get(), constant_buffer.Get(), constant_buffer.Get()};
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    const UINT stride = sizeof(Corner);
    const UINT offset = 0;
    context->IASetInputLayout(layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &offset);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, static_cast<UINT>(slots.size()), slots.data());
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth_view.Get());
    if (!rays::HOST.scene_draw(context.Get(), &shader)) {
      Check(false, "waving: %s: left out", waving.name);
      context->ClearState();
      continue;
    }
    shader.foliage = false;
    // A new frame of these draws: every mesh captured so far is known, as after a trace (only what is captured every frame comes again).
    const auto capture = [&](std::span<const size_t> draws) {
      for (const uint64_t key : runtime.captured_keys) runtime.known[key].Drawn(runtime.frame);
      ++runtime.frame;
      runtime.captures.clear();
      runtime.slices.clear();
      runtime.captured_keys.clear();
      runtime.captured_vertices = 0;
      for (const size_t draw : draws) {
        context->UpdateSubresource(vertex_buffer.Get(), 0, nullptr, corners[draw].data(), 0, 0);
        context->UpdateSubresource(constant_buffer.Get(), 0, nullptr, constants[draw].data(), 0, 0);
        action::CommandContext<action::DrawArguments> command = {.cmd_list = &mock_list, .arguments = {.vertex_count = CORNERS, .instance_count = 1}};
        core::Capture(command, shader);
      }
      const bool all = runtime.captured_vertices == CORNERS * draws.size();
      size_t apart = all ? 0 : CORNERS * draws.size();
      for (size_t index = 0; all && index < draws.size(); ++index) {
        apart += Apart(ReadBuffer(runtime.objects.captured.Get(), static_cast<UINT>(index) * CORNERS, CORNERS), game_places[draws[index]]);
      }
      Check(apart == 0, "waving: %s, frame %llu, %zu draws: %u corners captured, %zu not where the game draws them", waving.name, runtime.frame, draws.size(),
            runtime.captured_vertices, apart);
    };
    capture(std::array<size_t, 1>{0});
    capture(std::array<size_t, 1>{1});
    if (waving.twice) capture(std::array<size_t, 2>{0, 1});
    context->ClearState();
  }
  runtime.objects = {};  // the captured vertices' 0.8 GB
  runtime.settings = {};
}

void TestOutOfView() {
  constexpr UINT CORNERS = 3000;
  std::mt19937 random(19);
  std::uniform_real_distribution<float> spread(-1.f, 1.f);
  auto& runtime = core::runtime;
  runtime.settings = {.sun_shadows = true, .sprite_shadows = true, .far_tree_shadows = true, .casters_out_of_view = true};
  runtime.frame = 2000;
  std::array<float, 256 * 4> constants = {};
  for (auto& value : constants) value = spread(random);
  const auto constant_buffer = Buffer(constants.data(), sizeof(constants), D3D11_BIND_CONSTANT_BUFFER);
  // The soldiers' animation map: 256 bones, four instances.
  constexpr UINT BONE_TEXELS = 256 * 3;
  std::vector<std::array<float, 4>> bones(size_t{BONE_TEXELS} * 4);
  for (auto& texel : bones) texel = {spread(random), spread(random), spread(random), spread(random)};
  const auto animation_map = View(Texture(BONE_TEXELS, 4, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, bones.data(), BONE_TEXELS * 16).Get());
  // The sun's shadow map: four cascades.
  const D3D11_TEXTURE2D_DESC map_desc = {
      .Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 4, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> map;
  device->CreateTexture2D(&map_desc, nullptr, map.GetAddressOf());
  ComPtr<ID3D11DepthStencilView> map_view;
  device->CreateDepthStencilView(map.Get(), nullptr, map_view.GetAddressOf());

  std::vector<SceneShader> casters;
  std::ranges::copy_if(rays::SCENE_SHADERS, std::back_inserter(casters), &SceneShader::cascade_world);
  context->OMSetRenderTargets(0, nullptr, map_view.Get());
  SceneShader flags = {.hash = 0x40E181C2u};
  Check(rays::HOST.scene_draw(context.Get(), &flags), "out of view: the campaign's flags taken from the shadow map");
  casters.push_back(flags);
  Check(casters.size() == 14, "out of view: %zu moving casters", casters.size());
  for (auto& shader : casters) {
    shader.foliage = false;  // no mask here
    std::array<char, 9> name = {};
    std::snprintf(name.data(), name.size(), "%08X", shader.hash);
    const auto game = GameCode(name.data(), "vs");
    std::vector<Corner> corners(CORNERS);
    for (auto& corner : corners) {
      for (auto& input : corner) input = {spread(random), spread(random), spread(random), spread(random)};
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(game.data(), game.size(), IID_PPV_ARGS(reflection.GetAddressOf()));
    D3D11_SHADER_DESC reflected = {};
    reflection->GetDesc(&reflected);
    for (UINT index = 0; index < reflected.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      if (input.ComponentType != D3D_REGISTER_COMPONENT_UINT32) continue;
      for (auto& corner : corners) corner[input.Register].fill(std::bit_cast<float>(static_cast<uint32_t>(random() % 4)));  // the animation map's row
    }
    // A triangle is one thing's, as in the game's draws: its corners differ by their position alone (one fade: all of a leaf or card, or none).
    for (size_t index = 0; index < corners.size(); ++index) {
      const auto place = corners[index][0];
      corners[index] = corners[index - (index % 3)];
      corners[index][0] = place;
    }
    // RtCascadeLeaf's world, or the world alone (rt_outside_view's RT_LEAF, RT_WORLD).
    const UINT world_index = (shader.cascade_keep.data() == std::span<const uint8_t>(__rt_outside_view_leaf).data()) ? 2 : 0;
    context->VSSetShaderResources(0, 1, animation_map.GetAddressOf());
    // The capture version alone, each input by its name; Capture below runs under the game's own layout, as in the game, and once more with each
    // input by its name for the mask's UV (two halves in w; cloth and sails read nothing else past their first input).
    const auto places = StreamOut(shader.capture_shader, game, "TEXCOORD", 1, corners, constant_buffer.Get(), nullptr, world_index, true);

    const auto layout = CornerLayout(game);
    const auto by_name = CornerLayout(game, shader.capture_shader);
    const auto vertex_buffer = Buffer(corners.data(), CORNERS * static_cast<UINT>(sizeof(Corner)), D3D11_BIND_VERTEX_BUFFER);
    const std::array<ID3D11Buffer*, 5> slots = {constant_buffer.Get(), constant_buffer.Get(), constant_buffer.Get(), constant_buffer.Get(), constant_buffer.Get()};
    const UINT stride = sizeof(Corner);
    const UINT offset = 0;
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &offset);
    context->VSSetConstantBuffers(0, static_cast<UINT>(slots.size()), slots.data());
    context->VSSetShaderResources(0, 1, animation_map.GetAddressOf());
    context->OMSetRenderTargets(0, nullptr, map_view.Get());
    const auto capture = [&](ID3D11InputLayout* bound, bool seen) {
      context->IASetInputLayout(bound);
      ++runtime.frame;
      runtime.captures.clear();
      runtime.slices.clear();
      runtime.captured_keys.clear();
      runtime.world_vertices = core::WORLD_BASE;
      // Clip (0, 0, 0.5, 1) for every place, or (3, 0, 0.5, 1).
      runtime.main_view_projection = {0.f, 0.f, 0.f, seen ? 0.f : 3.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f, 0.f, 0.f, 0.f, 1.f};
      runtime.main_view_frame = runtime.frame - 1;  // the shadow maps come before the main view: the last frame's
      action::CommandContext<action::DrawArguments> command = {.cmd_list = &mock_list, .arguments = {.vertex_count = CORNERS, .instance_count = 1}};
      core::Capture(command, shader);
      return (runtime.world_vertices - core::WORLD_BASE == CORNERS) ? ReadBuffer(runtime.objects.captured.Get(), core::WORLD_BASE, CORNERS) : Values();
    };
    for (const bool seen : {false, true}) {
      const auto named = capture(by_name.Get(), seen);
      const auto captured = capture(layout.Get(), seen);
      size_t judged = 0;
      size_t apart = 0;
      size_t uv_apart = 0;
      for (size_t first = 0; !captured.empty() && !named.empty() && first < CORNERS; first += 3) {
        const auto triangle = std::span(places).subspan(first, 3);
        if (std::ranges::any_of(triangle, [](const auto& place) { return !std::isfinite(place[0]) || !std::isfinite(place[1]) || !std::isfinite(place[2]); })) continue;
        for (size_t corner = 0; corner < 3; ++corner) {
          ++judged;
          apart += (std::memcmp(&captured[first + corner], &triangle[seen ? 0 : corner], 3 * sizeof(float)) != 0) ? 1 : 0;
          uv_apart += (std::memcmp(&captured[first + corner][3], &named[first + corner][3], sizeof(float)) != 0) ? 1 : 0;
        }
      }
      Check(judged >= CORNERS / 10 && apart == 0 && uv_apart == 0,
            "out of view: 0x%08X, %s: %zu corners captured, %zu judged, %zu not where they belong, %zu with another UV", shader.hash,
            seen ? "all in the view" : "none in the view", captured.size(), judged, apart, uv_apart);
    }
    context->ClearState();
  }
  runtime.objects = {};
  runtime.settings = {};
}

// D3D11 functional specification 8.1.3: an input layout is made against a shader's signature, and another shader drawn under it must have
// each input in the same register.
void TestInputRegisters() {
  struct Version {
    uint32_t hash;
    const char* name;
    std::span<const uint8_t> code;
  };
  // What SceneDraw picks by itself; the scene's list and the motion's follow.
  std::vector<Version> versions = {
      {.hash = rays::BANNER_VERTEX_SHADER, .name = "capture out of view", .code = __rt_capture_cascade_banner},
      {.hash = rays::IMPOSTER_VERTEX_SHADER, .name = "capture", .code = __rt_capture_imposter},
      {.hash = rays::TREE_BILLBOARD_VERTEX_SHADER, .name = "capture", .code = __rt_capture_tree_billboard},
      {.hash = rays::TREE_BILLBOARD_3K_VERTEX_SHADER, .name = "capture", .code = __rt_capture_tree_billboard_3k},
      {.hash = rays::DISPLACEMENT_VERTEX_SHADER, .name = "capture", .code = __rt_capture_displacement},
      {.hash = rays::TERRAIN_PATCHES_VERTEX_SHADER, .name = "capture", .code = __rt_capture_terrain_patches},
  };
  for (const auto& shader : rays::SCENE_SHADERS) {
    versions.push_back({.hash = shader.hash, .name = "capture out of view", .code = shader.capture_shader});
    if (!shader.rows_shader.empty()) versions.push_back({.hash = shader.hash, .name = "rows", .code = shader.rows_shader});
  }
  for (const auto& shader : twshogun2::object_velocity::internal::MOTION_SHADERS) {
    versions.push_back({.hash = shader.hash, .name = "motion", .code = shader.motion_shader});
    if (!shader.record_shader.empty()) versions.push_back({.hash = shader.hash, .name = "record", .code = shader.record_shader});
  }
  const auto inputs = [](std::span<const uint8_t> code) {
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf()));
    D3D11_SHADER_DESC desc = {};
    if (reflection) reflection->GetDesc(&desc);
    std::vector<std::tuple<std::string, UINT, UINT>> found;  // the semantic, its index, its register
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      if (input.SystemValueType == D3D_NAME_UNDEFINED) found.emplace_back(input.SemanticName, input.SemanticIndex, input.Register);
    }
    return found;
  };
  for (const auto& version : versions) {
    std::array<char, 9> name = {};
    std::snprintf(name.data(), name.size(), "%08X", version.hash);
    const auto game = inputs(GameCode(name.data(), "vs"));
    const auto ours = inputs(version.code);
    const auto elsewhere = std::ranges::count_if(ours, [&game](const auto& input) { return std::ranges::find(game, input) == game.end(); });
    Check(!ours.empty() && elsewhere == 0, "input registers: 0x%08X, %s: %zu inputs of the game's %zu, %zu in another register", version.hash, version.name,
          ours.size(), game.size(), static_cast<size_t>(elsewhere));
  }
}

void TestCampaignTree() {
  const auto entry = std::ranges::find(rays::SCENE_SHADERS, 0xBBB96766u, &SceneShader::hash);
  if (entry == rays::SCENE_SHADERS.end()) {
    Check(false, "campaign trees out of view: their shadow draws are not in the scene");
    return;
  }
  Check(entry->pixel_masks.size() == 1 && entry->pixel_masks[0].pixel_shader == 0xC50046F7u && entry->pixel_masks[0].slot == 0 && entry->foliage
            && !entry->dynamic && !entry->rows_shader.empty() && !entry->cascade_keep.empty(),
        "campaign trees out of view: placed, masked, the shadow pass's pixel shader alone");
  const auto game = GameCode("BBB96766", "vs");
  std::mt19937 random(13);
  std::uniform_real_distribution<float> spread(-1.f, 1.f);
  std::vector<Corner> corners(3000);
  for (auto& corner : corners) {
    for (auto& input : corner) input = {spread(random), spread(random), spread(random), spread(random)};
    corner[0][3] = 1.f;
    corner[5] = {100.f * spread(random), 5.f * spread(random), 100.f * spread(random), 1.f + (0.5f * spread(random))};  // its place and scale
  }
  // The main view's rows at c10-c13, looking along +z from (0, 0, -60), 0.8 wide; and none.
  std::array<float, 64 * 4> view = {};
  const std::array<std::array<float, 4>, 4> view_rows = {{{1.25f, 0.f, 0.f, 0.f}, {0.f, 1.25f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 1.f, 60.f}}};
  std::memcpy(&view[10 * 4], view_rows.data(), sizeof(view_rows));
  const std::array<float, 64 * 4> none = {};
  const auto view_buffer = Buffer(view.data(), sizeof(view), D3D11_BIND_CONSTANT_BUFFER);
  const auto none_buffer = Buffer(none.data(), sizeof(none), D3D11_BIND_CONSTANT_BUFFER);
  const auto game_out = StreamOut(game, game, "TEXCOORD", 2, corners, view_buffer.Get(), nullptr);  // the world position, the UV in xy
  const auto captured = StreamOut(entry->capture_shader, game, "TEXCOORD", 1, corners, view_buffer.Get(), nullptr);
  const auto rows = StreamOut(entry->rows_shader, game, "TEXCOORD", 4, corners, view_buffer.Get(), nullptr);
  const auto new_rows = StreamOut(entry->rows_shader, game, "TEXCOORD", 4, corners, none_buffer.Get(), nullptr);
  size_t places_apart = 0;
  size_t uvs_apart = 0;
  size_t rows_apart = 0;
  size_t view_wrong = 0;
  size_t left_out = 0;
  for (size_t index = 0; index < corners.size(); ++index) {
    const auto& corner = corners[index];
    const auto& world = game_out[index * 2];
    const auto& uv = game_out[(index * 2) + 1];
    uint32_t halves = 0;
    std::memcpy(&halves, &captured[index][3], 4);
    for (int axis = 0; axis < 2; ++axis) {
      // A half's step at the UV (its bits cut off, not rounded).
      const uint32_t half = (halves >> (16 * axis)) & 0xFFFFu;
      const float magnitude = std::ldexp(static_cast<float>((half & 0x3FFu) + 0x400u), static_cast<int>((half >> 10) & 0x1Fu) - 25);
      uvs_apart += (std::fabs(((half & 0x8000u) != 0 ? -magnitude : magnitude) - uv[axis]) <= (std::fabs(uv[axis]) / 1024.f) + 6.2e-5f) ? 0 : 1;
    }
    for (int axis = 0; axis < 3; ++axis) {
      const float size = std::fabs(corner[5][axis]) + 3.f;
      places_apart += (std::fabs(captured[index][axis] - world[axis]) <= 1e-5f * size) ? 0 : 1;
      const auto& row = new_rows[(index * 4) + axis];
      const float placed = (row[0] * corner[0][0]) + (row[1] * corner[0][1]) + (row[2] * corner[0][2]) + row[3];
      rows_apart += (std::fabs(placed - world[axis]) <= 1e-5f * size) ? 0 : 1;
    }
    const float x = 1.25f * corner[5][0];
    const float y = 1.25f * corner[5][1];
    const float w = corner[5][2] + 60.f;
    const bool in_view = w + x >= 0.f && w - x >= 0.f && w + y >= 0.f && w - y >= 0.f;
    const bool out = rows[index * 4][3] == 1e30f;
    left_out += out ? 1 : 0;
    view_wrong += (out == in_view && (out || std::memcmp(&rows[index * 4], &new_rows[index * 4], 48) == 0)) ? 0 : 1;
  }
  Check(places_apart == 0 && uvs_apart == 0 && rows_apart == 0, "campaign trees out of view: %zu coordinates, %zu UVs, %zu of the rows' not the game's",
        places_apart, uvs_apart, rows_apart);
  Check(view_wrong == 0 && left_out > 0 && left_out < corners.size(), "campaign trees out of view: %zu instances wrongly in or out, %zu of %zu in the view",
        view_wrong, left_out, corners.size());
}

// ---- 3. The traced sun in the game's shadow mask.

std::vector<uint8_t> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<uint8_t> texels(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(texels.data() + (size_t{row} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), desc.Width);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

struct MaskCase {
  const char* name;
  bool alone = true;        // Rays Replace Shadow Maps
  bool sun_shadows = true;  // Ray-Traced Sun Shadows
  bool traced = true;       // this frame's trace made
  bool same_frame = false;  // a second sun draw of the last case's frame
  UINT bind = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
  bool written = true;
};

constexpr auto MASK_CASES = std::to_array<MaskCase>({
    {.name = "Rays Replace Shadow Maps on"},
    {.name = "a second sun light draw of that frame", .same_frame = true, .written = false},
    {.name = "Rays Replace Shadow Maps off", .alone = false},
    {.name = "no trace this frame", .traced = false, .written = false},
    {.name = "Sun Shadows off", .sun_shadows = false, .written = false},
    {.name = "a mask without a writable view", .bind = D3D11_BIND_SHADER_RESOURCE, .written = false},
    {.name = "on again"},
});

void TestSunMask() {
  std::mt19937 random(11);
  std::vector<uint8_t> game(size_t{WIDTH} * HEIGHT);
  std::vector<uint8_t> traced(game.size());
  for (auto& value : game) value = static_cast<uint8_t>(random());
  for (auto& value : traced) value = static_cast<uint8_t>(random());
  const std::array<float, 44 * 4> camera = {};
  const auto camera_buffer = Buffer(camera.data(), sizeof(camera), D3D11_BIND_CONSTANT_BUFFER);
  const auto depth_view = View(Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE).Get());
  bridge.rt_visibility.srv = View(Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, traced.data(), WIDTH).Get());
  auto& state = rays::internal::state;
  state.render_size = RENDER;
  for (const size_t draw_index : {size_t{0}, size_t{2}}) {
    const auto& draw = rays::SUN_DRAWS[draw_index];
    for (const auto& mask_case : MASK_CASES) {
      const auto mask = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, mask_case.bind, game.data(), WIDTH);
      const auto mask_view = View(mask.Get());
      if (!mask_case.same_frame) {
        ++state.frame;
        ++core::runtime.frame;
      }
      core::runtime.traced_frame = mask_case.traced ? core::runtime.frame : UINT64_MAX;
      core::runtime.settings.sun_shadows = mask_case.sun_shadows;
      state.settings.sun_shadows = mask_case.sun_shadows;
      rays::sun_replaces_maps = mask_case.alone;
      context->ClearState();
      context->PSSetShaderResources(draw.gbuffer_slot + 3, 1, depth_view.GetAddressOf());
      context->PSSetShaderResources(draw.gbuffer_slot + 4, 1, mask_view.GetAddressOf());
      context->PSSetConstantBuffers(draw.camera_slot, 1, camera_buffer.GetAddressOf());
      action::CommandContext<action::DrawArguments> command = {.cmd_list = &mock_list, .arguments = {.vertex_count = 4, .instance_count = 1}};
      command.callback_data = &draw;
      if (const auto result = rays::internal::OnSunDraw(command); result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
      ComPtr<ID3D11ShaderResourceView> still_bound;
      context->PSGetShaderResources(draw.gbuffer_slot + 4, 1, still_bound.GetAddressOf());
      const auto after = Read(mask.Get());
      size_t apart = 0;
      size_t outside = 0;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t pixel = (size_t{y} * WIDTH) + x;
          const bool rendered = x < RENDER[0] && y < RENDER[1];
          uint8_t expected = game[pixel];
          if (rendered && mask_case.written) expected = (mask_case.alone && draw_index != 2) ? traced[pixel] : std::min(game[pixel], traced[pixel]);
          (rendered ? apart : outside) += (after[pixel] != expected) ? 1 : 0;
        }
      }
      Check(apart == 0 && outside == 0 && still_bound == mask_view, "sun mask, sun light draw 0x%08X, %s: %zu of %u render pixels wrong, %zu outside%s",
            draw.shader_hash, mask_case.name, apart, RENDER[0] * RENDER[1], outside, (still_bound == mask_view) ? "" : ", the game's mask no longer bound");
    }
  }
  context->ClearState();
}

// ---- 4. The menu figures.

// A target's view: its handle one past the target's own.
struct FigureDevice : mock::Device {
  reshade::api::resource get_resource_from_view(reshade::api::resource_view view) const override { return {view.handle - 1}; }
};

struct FigureList : mock::CommandList {
  uint64_t swapchain_data = 0;
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = swapchain_data; }
};

void TestMenuFigures() {
  namespace resource = renodx::utils::resource;
  resource::shared.RegisterModule();
  Check(std::ranges::is_permutation(twshogun2::menu_figures::PIXEL_SHADERS, std::array<uint32_t, 2>{0xF45347E8, 0xA406D4BE}),
        "menu figures: both of their shaders ask the callback");
  FigureDevice figure_device;
  FigureList figure_list;
  figure_list.owner = &figure_device;
  renodx::utils::swapchain::CommandListData bound;
  figure_list.swapchain_data = reinterpret_cast<uint64_t>(&bound);
  Check(twshogun2::menu_figures::OnReplace(&figure_list), "menu figures: no target bound: clamped");
  resource::ResourceUpgradeInfo upgrade = {
      .old_format = reshade::api::format::r8g8b8a8_unorm, .new_format = reshade::api::format::r16g16b16a16_float, .use_resource_view_cloning = true};
  struct TargetCase {
    const char* name;
    resource::ResourceInfo info;
    bool clamped;
    bool known = true;
  };
  const std::array<TargetCase, 5> cases = {{
      {.name = "the game's 8-bit target with a clone (the menus', the interface's in a battle)", .info = {.clone_target = &upgrade}, .clamped = true},
      {.name = "that clone", .info = {.is_clone = true}, .clamped = true},
      {.name = "the back buffer", .info = {.is_swap_chain = true}, .clamped = true},
      {.name = "a target nobody saw being made", .clamped = true, .known = false},
      {.name = "the scene's own 16-bit target", .clamped = false},
  }};
  uint64_t handle = 0x1000;
  for (const auto& target : cases) {
    handle += 0x100;
    if (target.known) {
      resource::UpsertResourceInfo({handle}, [&](resource::ResourceInfo* info, bool) {
        *info = target.info;
        info->resource = {handle};
      });
    }
    bound.current_render_targets.assign({reshade::api::resource_view{handle + 1}, reshade::api::resource_view{0x9001}});
    const bool clamped = twshogun2::menu_figures::OnReplace(&figure_list);
    Check(clamped == target.clamped, "menu figures: %s: %s", target.name, clamped ? "clamped" : "the game's shader");
  }
}

// ---- 5. The water.

ComPtr<ID3D11UnorderedAccessView> Uav(ID3D11Resource* resource) {
  ComPtr<ID3D11UnorderedAccessView> view;
  device->CreateUnorderedAccessView(resource, nullptr, view.GetAddressOf());
  return view;
}

twattila::dlaa_bridge::Texture Shared(UINT width, UINT height, DXGI_FORMAT format) {
  twattila::dlaa_bridge::Texture shared = {.texture = Texture(width, height, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS)};
  shared.srv = View(shared.texture.Get());
  shared.uav = Uav(shared.texture.Get());
  return shared;
}

// One texel of an R32_FLOAT or R8G8B8A8_UNORM texture (its four bytes).
template <typename T>
T Texel(ID3D11Texture2D* texture, UINT x, UINT y) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Width = desc.Height = 1;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
  const D3D11_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  T value = {};
  std::memcpy(&value, mapped.pData, 4);
  context->Unmap(staging.Get(), 0);
  return value;
}

// A made frame's G-buffer as the sun light draw has it bound, the bridge's guides and what the reflections' request needs of the runtime. The
// helper is told as gone: a request ends unanswered, what was made for it stays.
struct WaterFrame {
  static constexpr float SCENE_DEPTH = 0.5f;
  static constexpr UINT LAND_X = 200;
  static constexpr UINT WATER_X = 1500;  // from 1000 on the marks are the water's
  ComPtr<ID3D11Texture2D> colour = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  ComPtr<ID3D11Texture2D> constants = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  ComPtr<ID3D11Texture2D> normal = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  ComPtr<ID3D11Texture2D> depth = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11Buffer> camera;

  WaterFrame() {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    const D3D11_DEPTH_STENCIL_VIEW_DESC target = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    device->CreateShaderResourceView(depth.Get(), &view, depth_view.GetAddressOf());
    device->CreateDepthStencilView(depth.Get(), &target, depth_target.GetAddressOf());
    // camera_VS_PS: every matrix the identity (a place is its screen place), the camera 5 above it.
    std::array<float, 44 * 4> rows = {0.f, 5.f, 0.f, 0.f};
    for (int matrix = 0; matrix < 8; ++matrix) {
      for (int row = 0; row < 4; ++row) rows[((2 + (matrix * 4) + row) * 4) + row] = 1.f;
    }
    const std::array<float, 4> viewport = {RENDER[0], RENDER[1], 1.f / RENDER[0], 1.f / RENDER[1]};
    std::ranges::copy(viewport, rows.begin() + (38 * 4));
    camera = Buffer(rows.data(), sizeof(rows), D3D11_BIND_CONSTANT_BUFFER);
    bridge.guides = true;
    bridge.failed = true;
    bridge.diffuse_albedo = Shared(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.specular_albedo = Shared(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.normals = Shared(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.roughness = Shared(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    bridge.rt_positions = Shared(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.rt_sun = Shared(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.rt_reflection = Shared(16, 16, DXGI_FORMAT_R16G16B16A16_FLOAT);
    auto& runtime = core::runtime;
    device->CreateComputeShader(__rt_positions.data(), __rt_positions.size(), nullptr, runtime.objects.positions_shader.ReleaseAndGetAddressOf());
    runtime.objects.constants = Buffer(nullptr, 96, D3D11_BIND_CONSTANT_BUFFER);
    runtime.positions = {.inverse_view_projection = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}, .size = {RENDER[0], RENDER[1], 0, 0}};
    core::active = true;
    rays::internal::state.render_size = RENDER;
  }
  ~WaterFrame() {
    context->ClearState();
    core::active = false;
    core::runtime.objects = {};
    core::runtime.settings = {};
    rays::internal::state.settings = {};
    bridge.guides = bridge.failed = false;
    for (auto* texture : {&bridge.diffuse_albedo, &bridge.specular_albedo, &bridge.normals, &bridge.roughness, &bridge.rt_positions, &bridge.rt_sun, &bridge.rt_reflection}) {
      *texture = {};
    }
  }
  WaterFrame(const WaterFrame&) = delete;
  WaterFrame& operator=(const WaterFrame&) = delete;

  // `bytes` in every texel from column `left` on.
  static void Fill(ID3D11Texture2D* texture, UINT left, std::array<uint8_t, 4> bytes) {
    std::vector<std::array<uint8_t, 4>> texels(size_t{WIDTH - left} * HEIGHT, bytes);
    const D3D11_BOX box = {.left = left, .top = 0, .front = 0, .right = WIDTH, .bottom = HEIGHT, .back = 1};
    context->UpdateSubresource(texture, 0, &box, texels.data(), (WIDTH - left) * 4, 0);
  }

  // A new frame up to and with its sun light draw: grey land, matte.
  void Begin(bool water_reflections) {
    auto& state = rays::internal::state;
    ++state.frame;
    ++core::runtime.frame;
    core::runtime.traced_frame = core::runtime.frame;
    core::runtime.settings = {.reflections = true, .water_reflections = water_reflections};
    state.settings = core::runtime.settings;
    Fill(colour.Get(), 0, {0x80, 0x80, 0x80, 0xFF});
    Fill(constants.Get(), 0, {0, 0xCC, 0xFF, 1});
    Fill(normal.Get(), 0, {0xFF, 0x80, 0, 0});
    context->ClearState();
    context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, SCENE_DEPTH, 0);
    const auto& draw = rays::SUN_DRAWS[0];
    const std::array<ComPtr<ID3D11ShaderResourceView>, 3> views = {View(normal.Get()), View(colour.Get()), View(constants.Get())};
    const std::array<ID3D11ShaderResourceView*, 4> gbuffer = {views[0].Get(), views[1].Get(), views[2].Get(), depth_view.Get()};
    context->PSSetShaderResources(draw.gbuffer_slot, static_cast<UINT>(gbuffer.size()), gbuffer.data());
    context->PSSetConstantBuffers(draw.camera_slot, 1, camera.GetAddressOf());
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &mock_list, .arguments = {.vertex_count = 4, .instance_count = 1}};
    command.callback_data = &draw;
    if (const auto result = rays::internal::OnSunDraw(command); result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
    context->ClearState();
  }

  // The reflections' first pass: whether the game's march runs after it, and whether the resolve gets the mask.
  std::pair<bool, bool> Reflect() {
    context->ClearState();
    context->CSSetShaderResources(0, 1, depth_view.GetAddressOf());
    context->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
    rays::WaterSurface(&mock_list);
    rays::BindWaterMask(&mock_list, true);
    ComPtr<ID3D11ShaderResourceView> mask;
    context->CSGetShaderResources(45, 1, mask.GetAddressOf());
    rays::BindWaterMask(&mock_list, false);
    context->ClearState();
    return {rays::WaterKeepsMarch(), static_cast<bool>(mask)};
  }
};

void TestWaterSurface() {
  constexpr float MESH_DEPTH = 0.4f;
  constexpr float DRAWN_DEPTH = 0.45f;  // what a water draw that writes its depth left in the game's
  WaterFrame frame;
  // The river's own shader: its place from b2, through the camera's projection (b0).
  constexpr std::string_view SOURCE =
      "cbuffer c : register(b0) { float4 rows[14]; }\n"
      "cbuffer w : register(b2) { float4 world; }\n"
      "float4 main(uint id : SV_VertexID) : SV_Position { const float2 uv = float2((id << 1) & 2, id & 2);\n"
      "  return float4(uv * float2(2, -2) + float2(-1, 1), world.z * rows[12].z, 1); }\n";
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), errors.GetAddressOf());
  ComPtr<ID3D11VertexShader> river_shader;
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, river_shader.GetAddressOf());
  const std::array<float, 4> river_world = {0.f, 0.f, MESH_DEPTH, 0.f};
  const auto river_buffer = Buffer(river_world.data(), sizeof(river_world), D3D11_BIND_CONSTANT_BUFFER);
  // ocean_VS: c1 the sea's plane, y = 0.
  const std::array<float, 8> sea_values = {0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f};
  const auto sea_buffer = Buffer(sea_values.data(), sizeof(sea_values), D3D11_BIND_CONSTANT_BUFFER);
  std::array<ComPtr<ID3D11DepthStencilState>, 2> depth_states;  // the depth left as it was, written
  for (size_t written = 0; written < depth_states.size(); ++written) {
    const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = (written != 0) ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
                                           .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
    device->CreateDepthStencilState(&desc, depth_states[written].GetAddressOf());
  }
  constexpr UINT ROW = RENDER[1] - 100;  // screen height y < 0: under the sea's plane
  constexpr float SCREEN_Y = 1.f - (2.f * (ROW + 0.5f) / RENDER[1]);
  constexpr float SEA_DEPTH = WaterFrame::SCENE_DEPTH * 5.f / (5.f - SCREEN_Y);  // the way from the camera (0, 5, 0) to the scene, cut at y = 0
  struct WaterCase {
    const char* name;
    bool sea;
    bool written;    // the draw writes its depth
    bool row = true;  // Ray-Traced Water Reflections
    float depth;     // where the rays leave from
  };
  constexpr std::array<WaterCase, 6> CASES = {{
      {.name = "a river that leaves the depth", .sea = false, .written = false, .depth = MESH_DEPTH},
      {.name = "a river that writes its depth", .sea = false, .written = true, .depth = DRAWN_DEPTH},
      {.name = "the sea that leaves the depth", .sea = true, .written = false, .depth = SEA_DEPTH},
      {.name = "the sea that writes its depth", .sea = true, .written = true, .depth = DRAWN_DEPTH},
      {.name = "a river, the row off", .sea = false, .written = false, .row = false, .depth = 0.f},
      {.name = "a river, on again", .sea = false, .written = false, .depth = MESH_DEPTH},
  }};
  auto& state = rays::internal::state;
  for (const auto& water : CASES) {
    // The sea's plane comes by the GPU's copy, asked for at one draw and read at a later one.
    const int frames = (water.sea && !water.written) ? 20 : 1;
    std::pair<bool, bool> reflected;
    for (int index = 0; index < frames; ++index) {
      frame.Begin(water.row);
      WaterFrame::Fill(frame.constants.Get(), 1000, {0, 0, 0xFF, 64});  // what the water's pixel shader writes there: smooth, the mark
      context->OMSetRenderTargets(0, nullptr, frame.depth_target.Get());
      if (water.written) context->ClearDepthStencilView(frame.depth_target.Get(), D3D11_CLEAR_DEPTH, DRAWN_DEPTH, 0);
      context->OMSetDepthStencilState(depth_states[water.written ? 1 : 0].Get(), 0);
      if (water.sea) {
        context->VSSetConstantBuffers(1, 1, sea_buffer.GetAddressOf());
        rays::OnSeaDraw(&mock_list);
        context->Flush();
        Sleep(5);
      } else {
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(river_shader.Get(), nullptr, 0);
        context->VSSetConstantBuffers(2, 1, river_buffer.GetAddressOf());
        action::CommandContext<action::DrawArguments> command = {.cmd_list = &mock_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
        rays::OnWaterDraw(command);
      }
      reflected = frame.Reflect();
    }
    const auto [march, mask] = reflected;
    if (!water.row) {
      Check(march && !mask, "water: %s: the game's march %s, the water's mask %s", water.name, march ? "stays" : "is left out", mask ? "bound" : "not bound");
      continue;
    }
    if (!state.water.depth) {
      Check(false, "water: %s: no water's depth was made", water.name);
      continue;
    }
    const float water_depth = Texel<float>(state.water.depth.Get(), WaterFrame::WATER_X, ROW);
    const float land_depth = Texel<float>(state.water.depth.Get(), WaterFrame::LAND_X, ROW);
    const float land = water.written ? DRAWN_DEPTH : WaterFrame::SCENE_DEPTH;
    Check(!march && mask && std::fabs(water_depth - water.depth) < 1e-5f && land_depth == land,
          "water: %s: the rays leave from the water: %s, its depth %.5f (%.5f), the land's %.5f (%.5f), the mask %s", water.name, march ? "no" : "yes", water_depth,
          water.depth, land_depth, land, mask ? "bound" : "not bound");
  }
}

void TestDecalColour() {
  WaterFrame frame;
  size_t hooked = 0;
  action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(0xA205FC84u, [&](const auto& entry) { hooked = entry.second.size(); });
  Check(hooked != 0, "decals: the game's copy of its lit scene has %zu callbacks (one a draw kind)", hooked);
  for (const bool reconstructing : {true, false}) {
    twshogun2::upscaling::SetUse({.ray_tracing = true, .upscaler = twattila::dlaa_bridge::UPSCALER_DLSS + 1, .ray_reconstruction = reconstructing ? 1u : 0u});
    frame.Begin(false);
    const auto before = Texel<std::array<uint8_t, 4>>(bridge.diffuse_albedo.texture.Get(), WaterFrame::WATER_X, 100);
    WaterFrame::Fill(frame.colour.Get(), 1000, {0xE0, 0x10, 0x10, 0xFF});  // a decal's colour from column 1000 on
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &mock_list, .arguments = {.vertex_count = 4, .instance_count = 1}};
    rays::internal::OnSceneCopy(command);
    const auto decal = Texel<std::array<uint8_t, 4>>(bridge.diffuse_albedo.texture.Get(), WaterFrame::WATER_X, 100);
    const auto ground = Texel<std::array<uint8_t, 4>>(bridge.diffuse_albedo.texture.Get(), WaterFrame::LAND_X, 100);
    // The guide: colour x 0.96 (no metal), the ground's 0x80 -> 123, the decal's 0xE0 -> 215.
    const int expected = reconstructing ? 215 : 123;
    Check(std::abs(before[0] - 123) <= 1 && std::abs(ground[0] - 123) <= 1 && std::abs(decal[0] - expected) <= 1,
          "decals: %s Ray Reconstruction: the guide's red %d before them, %d on one (%d), %d beside it (123)", reconstructing ? "with" : "without", before[0], decal[0],
          expected, ground[0]);
  }
  twshogun2::upscaling::SetUse({.ray_tracing = true});
}

void TestKeptLight() {
  WaterFrame frame;
  auto& state = rays::internal::state;
  auto& upscaler = twshogun2::upscaling::internal::state;
  struct LightCase {
    const char* name;
    bool reflections;
    bool path_tracing;
    uint64_t evaluated_frame;  // the helper's last evaluation, this frame being the 10th
    bool kept;
  };
  constexpr std::array<LightCase, 6> CASES = {{
      {.name = "the reflections, no evaluation ever", .reflections = true, .path_tracing = false, .evaluated_frame = UINT64_MAX, .kept = true},
      {.name = "the paths, no evaluation ever", .reflections = false, .path_tracing = true, .evaluated_frame = UINT64_MAX, .kept = true},
      {.name = "the reflections, evaluated in the last frame", .reflections = true, .path_tracing = false, .evaluated_frame = 9, .kept = false},
      {.name = "the reflections, evaluated two frames ago", .reflections = true, .path_tracing = false, .evaluated_frame = 8, .kept = true},
      {.name = "both rows off", .reflections = false, .path_tracing = false, .evaluated_frame = UINT64_MAX, .kept = false},
      {.name = "both rows off, evaluated in the last frame", .reflections = false, .path_tracing = false, .evaluated_frame = 9, .kept = false},
  }};
  const uint64_t upscaler_frame = upscaler.frame;
  const uint64_t evaluated_frame = upscaler.evaluated_frame;
  upscaler.frame = 10;
  for (const auto& light : CASES) {
    state.settings = {};
    state.settings.reflections = light.reflections;
    state.settings.path_tracing = light.path_tracing;
    upscaler.evaluated_frame = light.evaluated_frame;
    const bool kept = rays::KeepsColor();
    Check(kept == light.kept, "light: %s: last frame's light is %s (%s)", light.name, kept ? "taken from the game's copy" : "not taken",
          light.kept ? "taken" : "not taken");
  }
  // The picture itself: the render pixels of t9's first level, and nothing while the helper upscales.
  bridge.color = Shared(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
  constexpr std::array<float, 4> BLACK = {};
  context->ClearUnorderedAccessViewFloat(bridge.color.uav.Get(), BLACK.data());
  const std::vector<uint16_t> ones(size_t{WIDTH} * HEIGHT * 4, uint16_t{0x3C00});
  const auto lit = View(Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, ones.data(), WIDTH * 8).Get());
  state.settings.reflections = true;
  for (const bool upscaled : {true, false}) {
    upscaler.evaluated_frame = upscaled ? 9 : 8;
    context->CSSetShaderResources(9, 1, lit.GetAddressOf());
    rays::KeepColor(&mock_list);
    context->ClearState();
    const auto inside = Texel<uint32_t>(bridge.color.texture.Get(), 100, 100);
    const auto outside = Texel<uint32_t>(bridge.color.texture.Get(), WIDTH - 1, HEIGHT - 1);
    Check(inside == (upscaled ? 0u : 0x3C003C00u) && outside == 0u, "light: the picture %s: %08X in the render pixels, %08X beside them",
          upscaled ? "stays the helper's while it upscales" : "is the lit scene's", inside, outside);
  }
  bridge.color = {};
  upscaler.frame = upscaler_frame;
  upscaler.evaluated_frame = evaluated_frame;

  frame.Begin(false);
  rays::Update({});
  const bool held = state.gbuffer[0] && state.gbuffer_camera;
  rays::Update({});
  const bool gone = std::ranges::none_of(state.gbuffer, [](const auto& view) { return static_cast<bool>(view); }) && !state.gbuffer_camera;
  Check(held && gone, "textures: the G-buffer is %s one present after its sun light draw (held), %s two after it (let go)", held ? "held" : "gone",
        gone ? "let go" : "held");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("tests <the game's csos>\n");
    return 2;
  }
  folder = argv[1];
  HRESULT made = D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (argc > 2) ? 0 : D3D11_CREATE_DEVICE_DEBUG, nullptr, 0, D3D11_SDK_VERSION,
                                   device.GetAddressOf(), nullptr, context.GetAddressOf());
  if (FAILED(made)) {
    std::printf("no debug layer (0x%08lX)\n", made);
    made = D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                             context.GetAddressOf());
  }
  if (FAILED(made)) return 2;
  mock_device.native = device;
  mock_list.owner = &mock_device;
  mock_list.native = context;
  rays::Install(true, false);
  TestMotion();
  TestScene();
  TestWaving();
  TestOutOfView();
  TestInputRegisters();
  TestSoldiers();
  TestCampaignTree();
  TestSunMask();
  TestMenuFigures();
  TestWaterSurface();
  TestDecalColour();
  TestKeptLight();
  if (ComPtr<ID3D11InfoQueue> messages; SUCCEEDED(device.As(&messages))) {
    size_t bad = 0;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<char> storage(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      messages->GetMessage(index, message, &size);
      if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      if (++bad <= 5) std::printf("  debug layer: %s\n", message->pDescription);
    }
    Check(bad == 0, "the debug layer: %zu errors and warnings", bad);
  }
  if (failures == 0) {
    std::printf("PASS\n");
  } else {
    std::printf("FAILED: %d\n", failures);
  }
  // The add-on's globals hold the device: no teardown of theirs without ReShade's unload.
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), (failures == 0) ? 0 : 1);
}
