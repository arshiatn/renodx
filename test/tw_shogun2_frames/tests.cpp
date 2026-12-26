// Shogun 2: single frames below 100 % render scale, and what a row or the add-on gives back (game_dlss.hpp, render_scale.hpp,
// screen_space_shadows.hpp, foliage_light.hpp, ray_tracing.hpp, the depth of field blur), on the GPU.
// 1. The first evaluation after a pause (TestFirstFrame): its 3D was drawn at the display's size, so the output is the colour, bit for
//    bit, and the add-on's evaluation is left out; the next one has the render size, reset once, and no copy. At 100 %, and where the
//    output is not the colour's size, nothing is copied. The game's own FSR gets that reset too.
// 2. The first frame without 3D (TestFlatFrame): the interface's draw in a frame without the main view's camera ends the scaling, and
//    the viewport and scissor bound scaled are the display's again; with that camera uploaded they stay scaled; another viewport stays.
// 3. Rows turned off (TestRowsOff): contact shadows' split, light through foliage and water reflections hold nothing any more, and make
//    it again when they are on; light through banners keeps the mask it needs.
// 4. The depth of field blur (TestBlur): the three shaders write every pixel of the render size, its last row and column too, from the
//    rendered part alone, and nothing past it.
// 5. The game's own bytes (TestBytes): feature creation's quality value and flags, changed at 50 %, are the game's after Uninstall, and
//    the next Install finds them.
// The game's module is loaded without being started (no imports resolved, no code of its own run but its DLSS release without a
// feature and its FSR's refusal of an empty context). The D3D11 debug layer (where installed) stays silent.
// tests.exe <empire.retail.x64.dll> [plain: no debug layer]
#include <windows.h>

#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

#include "src/games/twshogun2completeedition/foliage_light.hpp"
#include "src/games/twshogun2completeedition/game_dlss.hpp"
#include "src/games/twshogun2completeedition/ray_tracing.hpp"
#include "src/games/twshogun2completeedition/render_scale.hpp"
#include "src/games/twshogun2completeedition/screen_space_shadows.hpp"
#include "src/games/twshogun2completeedition/shared.h"

#include <embed/0x32876DB2.h>
#include <embed/0x6449D186.h>
#include <embed/0x6531CCC3.h>

using Microsoft::WRL::ComPtr;
namespace action = renodx::utils::command_action;
namespace dlss = twshogun2::game_dlss;
namespace foliage = twshogun2::foliage_light;
namespace rays = twshogun2::ray_tracing;
namespace scale_rows = twshogun2::render_scale;
namespace shadows = twshogun2::screen_space_shadows;

extern "C" __declspec(dllexport) const char* const NAME = "Shogun 2 frames test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

constexpr std::array<uint32_t, 2> DISPLAY = {3840, 2160};
constexpr std::array<uint32_t, 2> RENDER = {1920, 1080};

int failures = 0;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device mock_device;

// ReShade's command list as far as render_scale.hpp binds through it.
struct FrameList : mock::CommandList {
  void bind_viewports(uint32_t, uint32_t count, const reshade::api::viewport* viewports) override {
    native->RSSetViewports(count, reinterpret_cast<const D3D11_VIEWPORT*>(viewports));
  }
  void bind_scissor_rects(uint32_t, uint32_t count, const reshade::api::rect* rects) override {
    native->RSSetScissorRects(count, reinterpret_cast<const D3D11_RECT*>(rects));
  }
};
static_assert(sizeof(reshade::api::viewport) == sizeof(D3D11_VIEWPORT) && sizeof(reshade::api::rect) == sizeof(D3D11_RECT));
FrameList list;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  failures += passed ? 0 : 1;
}

ComPtr<ID3D11Texture2D> Texture(uint32_t width, uint32_t height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, texture.GetAddressOf()))) {
    Check(false, "setup: a %u x %u texture", width, height);
  }
  return texture;
}

ComPtr<ID3D11ShaderResourceView> View(ID3D11Resource* resource) {
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(resource, nullptr, view.GetAddressOf());
  return view;
}

ComPtr<ID3D11UnorderedAccessView> Target(ID3D11Resource* resource) {
  ComPtr<ID3D11UnorderedAccessView> view;
  device->CreateUnorderedAccessView(resource, nullptr, view.GetAddressOf());
  return view;
}

ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = (bytes + 15u) & ~15u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth);
  std::memcpy(padded.data(), data, bytes);
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  return buffer;
}

// A texture's texels, `Texel` its format's size.
template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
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
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (uint32_t row = 0; row < desc.Height; ++row) {
    std::memcpy(&texels[size_t{row} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// ---- 1. The first evaluation after a pause.

void TestFirstFrame() {
  constexpr uint64_t MARK = 0x3C00000000003C00ull;  // the output before: 1, 0, 0, 1
  const size_t texels = size_t{DISPLAY[0]} * DISPLAY[1];
  std::vector<uint64_t> picture(texels);
  // Another finite half in each channel, none of them the mark's.
  for (size_t index = 0; index < texels; ++index) picture[index] = 0x3800380038003800ull | ((index * 2654435761ull) & 0x03FF03FF03FF03FFull);
  const std::vector<uint64_t> marks(texels, MARK);
  constexpr UINT BIND = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
  const auto color = Texture(DISPLAY[0], DISPLAY[1], DXGI_FORMAT_R16G16B16A16_FLOAT, BIND, picture.data(), DISPLAY[0] * 8);
  const auto output = Texture(DISPLAY[0], DISPLAY[1], DXGI_FORMAT_R16G16B16A16_FLOAT, BIND);
  const auto larger_output = Texture(DISPLAY[0] + 16, DISPLAY[1] + 9, DXGI_FORMAT_R16G16B16A16_FLOAT, BIND);

  std::vector<NVSDK_NGX_D3D11_DLSS_Eval_Params> evaluations;
  bool helper = true;
  dlss::SetEvaluateCallback([&](ID3D11DeviceContext*, NVSDK_NGX_D3D11_DLSS_Eval_Params* eval) {
    evaluations.push_back(*eval);
    return helper;
  });
  struct FrameCase {
    const char* name;
    float scale;
    bool frame_scaled;
    bool copied;
    int reset;
    bool other_size = false;
  };
  constexpr std::array<FrameCase, 7> CASES = {{
      {.name = "at 50 %", .scale = 0.5f, .frame_scaled = true, .copied = false, .reset = 0},
      {.name = "at 50 %, the first after a pause", .scale = 0.5f, .frame_scaled = false, .copied = true, .reset = 0},
      {.name = "at 50 %, the second after it", .scale = 0.5f, .frame_scaled = true, .copied = false, .reset = 1},
      {.name = "at 50 %, the third after it", .scale = 0.5f, .frame_scaled = true, .copied = false, .reset = 0},
      {.name = "at 50 %, a pause, an output of another size", .scale = 0.5f, .frame_scaled = false, .copied = false, .reset = 0, .other_size = true},
      {.name = "at 100 %, the first after a pause", .scale = 1.f, .frame_scaled = false, .copied = false, .reset = 0},
      {.name = "at 100 %, the second after it", .scale = 1.f, .frame_scaled = false, .copied = false, .reset = 0},
  }};
  for (const auto& frame : CASES) {
    dlss::RequestScale(frame.scale);
    dlss::UpdateFeature();
    dlss::SetFrameScaled(frame.frame_scaled);
    context->UpdateSubresource(output.Get(), 0, nullptr, marks.data(), DISPLAY[0] * 8, 0);
    NVSDK_NGX_D3D11_DLSS_Eval_Params eval = {};
    eval.Feature.pInColor = color.Get();
    eval.Feature.pInOutput = frame.other_size ? larger_output.Get() : output.Get();
    eval.InRenderSubrectDimensions = {.Width = DISPLAY[0], .Height = DISPLAY[1]};
    evaluations.clear();
    const uint64_t counted = dlss::Evaluations();
    const auto result = dlss::internal::OnEvaluate(context.Get(), nullptr, nullptr, &eval);
    const auto shown = Read<uint64_t>(output.Get());
    const bool right_output = shown == (frame.copied ? picture : marks);
    Check(right_output && evaluations.size() == (frame.copied ? 0u : 1u) && dlss::Evaluations() == counted + 1 && result == NVSDK_NGX_Result_Success,
          "first frame: %s: the output is %s, %zu add-on evaluations", frame.name,
          right_output ? (frame.copied ? "the colour" : "untouched") : "wrong", evaluations.size());
    if (frame.copied || evaluations.empty()) continue;
    const auto& size = evaluations.front().InRenderSubrectDimensions;
    const auto expected = (frame.scale < 1.f) ? RENDER : DISPLAY;
    Check(evaluations.front().InReset == frame.reset && size.Width == expected[0] && size.Height == expected[1], "first frame's size and reset: %s: %u x %u, reset %d",
          frame.name, size.Width, size.Height, evaluations.front().InReset);
  }

  // The game's own FSR (not in the helper's hands) after a frame shown as drawn.
  helper = false;
  dlss::RequestScale(0.5f);
  dlss::UpdateFeature();
  int frame = 0;
  for (const bool frame_scaled : {false, true, true}) {
    dlss::SetFrameScaled(frame_scaled);
    dlss::internal::FsrDispatch dispatch;
    dispatch.color.resource = color.Get();
    dispatch.output.resource = output.Get();
    dispatch.context = context.Get();
    dispatch.render_size = DISPLAY;
    dispatch.upscale_size = DISPLAY;
    evaluations.clear();
    // Its own dispatch refuses the missing FSR context: only what it was given is read.
    const uint32_t result = dlss::internal::OnDispatchFsr(nullptr, &dispatch);
    const bool skipped = !frame_scaled;
    Check(dispatch.reset == (frame == 1) && (result == 0u) == skipped && evaluations.size() == (skipped ? 0u : 1u),
          "FSR's reset: frame %d after a pause: %s, reset %d", frame + 1, skipped ? "shown as drawn" : "FSR's", dispatch.reset ? 1 : 0);
    ++frame;
  }
  dlss::SetEvaluateCallback(nullptr);
}

// ---- 2. The first frame without 3D.

void TestFlatFrame() {
  // A constant buffer of camera_VS_PS's size, mapped and unmapped as the game uploads it.
  mock_device.back_buffer = reshade::api::resource_desc(uint64_t{scale_rows::internal::CAMERA_FLOATS * 4}, reshade::api::memory_heap::cpu_to_gpu,
                                                        reshade::api::resource_usage::constant_buffer);
  const auto upload = [](const std::array<uint32_t, 2>& screen, const std::array<uint32_t, 2>& viewport) {
    std::array<float, scale_rows::internal::CAMERA_FLOATS> camera = {};
    void* data = camera.data();
    camera[scale_rows::internal::SCREEN_SIZE] = static_cast<float>(screen[0]);
    camera[scale_rows::internal::SCREEN_SIZE + 1] = static_cast<float>(screen[1]);
    camera[scale_rows::internal::VIEWPORT_DIMENSIONS] = static_cast<float>(viewport[0]);
    camera[scale_rows::internal::VIEWPORT_DIMENSIONS + 1] = static_cast<float>(viewport[1]);
    scale_rows::OnMapBufferRegion(&mock_device, {0x1234}, 0, UINT64_MAX, reshade::api::map_access::write_discard, &data);
    scale_rows::OnUnmapBufferRegion(&mock_device, {0x1234});
  };
  const auto bind = [](const std::array<uint32_t, 2>& size) {
    const reshade::api::viewport viewport = {.x = 0.f, .y = 0.f, .width = static_cast<float>(size[0]), .height = static_cast<float>(size[1]), .min_depth = 0.f, .max_depth = 1.f};
    const reshade::api::rect scissor = {.left = 0, .top = 0, .right = static_cast<int32_t>(size[0]), .bottom = static_cast<int32_t>(size[1])};
    list.bind_viewports(0, 1, &viewport);  // the game's own call, then ReShade's events
    list.bind_scissor_rects(0, 1, &scissor);
    scale_rows::OnBindViewports(&list, 0, 1, &viewport);
    scale_rows::OnBindScissorRects(&list, 0, 1, &scissor);
  };
  const auto bound = []() -> std::array<uint32_t, 4> {
    D3D11_VIEWPORT viewport = {};
    D3D11_RECT scissor = {};
    UINT count = 1;
    context->RSGetViewports(&count, &viewport);
    count = 1;
    context->RSGetScissorRects(&count, &scissor);
    return {static_cast<uint32_t>(viewport.Width), static_cast<uint32_t>(viewport.Height), static_cast<uint32_t>(scissor.right), static_cast<uint32_t>(scissor.bottom)};
  };
  const auto sprite = [] {
    action::CommandContext<action::DrawIndexedArguments> draw = {.cmd_list = &list};
    scale_rows::OnInterfaceDraw(draw);
  };
  constexpr std::array<uint32_t, 2> OTHER = {2048, 2048};  // a shadow map's
  struct FlatCase {
    const char* name;
    std::array<uint32_t, 2> screen;  // of the camera uploaded (0: none)
    std::array<uint32_t, 2> bound;
    std::array<uint32_t, 2> after;  // what is bound after the interface's draw
    bool scaling;
  };
  // In this order: the frame before each had the main camera or had not.
  constexpr std::array<FlatCase, 5> CASES = {{
      {.name = "with the main camera", .screen = DISPLAY, .bound = DISPLAY, .after = RENDER, .scaling = true},
      {.name = "no camera, the frame before had one", .screen = {}, .bound = DISPLAY, .after = DISPLAY, .scaling = false},
      {.name = "another view's camera alone", .screen = OTHER, .bound = DISPLAY, .after = DISPLAY, .scaling = false},
      {.name = "no camera, another viewport bound", .screen = {}, .bound = OTHER, .after = OTHER, .scaling = false},
      {.name = "with the main camera again", .screen = DISPLAY, .bound = DISPLAY, .after = RENDER, .scaling = true},
  }};
  for (const auto& frame : CASES) {
    scale_rows::BeginFrame(true, DISPLAY, RENDER, false, true);
    if (frame.screen[0] != 0) upload(frame.screen, frame.screen);
    bind(frame.bound);
    const auto before = bound();
    const std::array<uint32_t, 2> expected_before = (frame.bound == DISPLAY) ? RENDER : frame.bound;
    sprite();
    const auto after = bound();
    bind(DISPLAY);
    const auto next = bound();
    const auto is = [](const std::array<uint32_t, 4>& state, const std::array<uint32_t, 2>& size) {
      return state[0] == size[0] && state[1] == size[1] && state[2] == size[0] && state[3] == size[1];
    };
    Check(is(before, expected_before) && is(after, frame.after) && is(next, frame.scaling ? RENDER : DISPLAY),
          "flat frame: %s: viewport %u x %u and scissor %u x %u after the interface's draw, the next %u x %u", frame.name, after[0], after[1], after[2],
          after[3], next[0], next[1]);
  }
  // At 100 %, or after the evaluation, the draw changes nothing.
  scale_rows::BeginFrame(true, DISPLAY, RENDER, false, true);
  bind(DISPLAY);
  scale_rows::EndScaling();
  sprite();
  Check(bound()[0] == RENDER[0], "flat frame: after the evaluation: the viewport stays as bound");
  context->ClearState();
}

// ---- 3. Rows turned off.

void TestRowsOff() {
  constexpr uint32_t SIZE = 64;
  const auto mask = Texture(SIZE, SIZE, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  const auto depth = Texture(SIZE, SIZE, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const auto materials = Texture(SIZE, SIZE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  const auto mask_target = Target(mask.Get());
  const auto depth_view = View(depth.Get());
  constexpr std::array<float, 32> PASS_CONSTANTS = {};
  const auto pass_constants = Constants(PASS_CONSTANTS.data(), sizeof(PASS_CONSTANTS));
  const auto bind_pass = [&] {
    context->ClearState();
    context->CSSetUnorderedAccessViews(0, 1, mask_target.GetAddressOf(), nullptr);
    context->CSSetShaderResources(0, 1, depth_view.GetAddressOf());
    context->CSSetConstantBuffers(1, 1, pass_constants.GetAddressOf());
  };

  // Contact shadows' softness.
  const auto& split = shadows::internal::state;
  const auto shadow_pass = [&](float softness, float banner_light) {
    bind_pass();
    shadows::OnShadowPass(&list, 0, softness, 0.f, 0.f, banner_light, false);
    shadows::OnShadowPassDone(&list);
  };
  const auto split_made = [&] { return split.split && split.split_target && split.split_view && split.bend && split.bend_view; };
  const auto split_gone = [&] {
    return !split.split && !split.split_target && !split.split_view && !split.bend && !split.bend_view && split.mask_desc.Width == 0 && !split.written;
  };
  shadow_pass(2.f, 0.f);
  const bool first = split_made() && split.mask && split.depth;
  shadow_pass(0.f, 0.f);
  const bool gone = split_gone() && !split.mask && !split.depth;
  shadow_pass(2.f, 0.f);
  Check(first && gone && split_made(), "rows off: contact shadows' softness: made %d, let go when off %d, made again %d", first, gone, split_made());
  shadow_pass(0.f, 0.5f);
  Check(split_gone() && split.mask && split.depth, "rows off: contact shadows' softness, light through banners on: let go %d, the mask kept %d", split_gone(),
        split.mask != nullptr);
  shadow_pass(0.f, 0.f);

  // Light through foliage: on, then the sun draw's G-buffer constants (its callback's), then the pass.
  auto& leaves = foliage::internal::state;
  const auto foliage_pass = [&](float amount) {
    bind_pass();
    foliage::OnShadowPass(&list, 0, amount);
    if (leaves.on) leaves.constants = View(materials.Get());
    bind_pass();
    foliage::OnShadowPass(&list, 0, amount);
    foliage::OnShadowPassDone(&list);
  };
  const auto leaves_made = [&] { return leaves.texture && leaves.view && leaves.target && leaves.width == SIZE; };
  const auto leaves_gone = [&] { return !leaves.texture && !leaves.view && !leaves.target && !leaves.constants && !leaves.device && leaves.width == 0; };
  foliage_pass(0.5f);
  const bool leaves_first = leaves_made();
  foliage_pass(0.f);
  const bool leaves_off = leaves_gone();
  foliage_pass(0.5f);
  Check(leaves_first && leaves_off && leaves_made(), "rows off: light through foliage: made %d, let go when off %d, made again %d", leaves_first, leaves_off, leaves_made());
  foliage_pass(0.f);
  context->ClearState();

  // Water reflections: what WaterSurface and the water planes' draws keep.
  auto& water = rays::internal::state;
  for (const auto& [reflections, water_reflections] : {std::array{true, true}, std::array{true, false}, std::array{false, true}}) {
    water.water.depth = depth;
    water.water_draws.resize(2);
    water.water_draw_count = 2;
    twattila::rt_scene::Settings settings;
    settings.reflections = reflections;
    settings.water_reflections = water_reflections;
    rays::Update(settings);
    const bool kept = water.water.depth && water.water_draws.size() == 2 && water.water_draw_count == 2;
    const bool let_go = !water.water.depth && water.water_draws.empty() && water.water_draw_count == 0;
    Check((reflections && water_reflections) ? kept : let_go, "rows off: water: reflections %d, water reflections %d: kept %d, let go %d", reflections,
          water_reflections, kept, let_go);
  }
  rays::Update({});
}

// ---- 4. The depth of field blur.

struct BlurCase {
  std::array<uint32_t, 2> display;
  int percent;
};

void TestBlur() {
  constexpr uint16_t HALF = 0x3800;  // 0.5
  constexpr uint16_t ONE = 0x3C00;
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  const std::vector<uint32_t> full_blur(64, 0x00003C00u);  // x: 1, y: 0
  const std::vector<uint32_t> no_blur(64, 0u);
  const auto blurred = Texture(8, 8, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, full_blur.data(), 32);
  const auto sharp = Texture(8, 8, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, no_blur.data(), 32);
  constexpr std::array<float, 4> KERNEL = {13.f, 13.f, 0.25f, 0.f};
  const auto kernel = Constants(KERNEL.data(), sizeof(KERNEL));
  struct BlurShader {
    const char* name;
    std::span<const uint8_t> code;
    bool unorm;
  };
  const std::array<BlurShader, 3> shaders = {{{"0x6449D186", __0x6449D186, false}, {"0x32876DB2", __0x32876DB2, false}, {"0x6531CCC3", __0x6531CCC3, true}}};
  // Whole percents of Custom scale whose size in pixels, back from the scale, comes out below the whole number, then others.
  constexpr std::array<BlurCase, 5> CASES = {{{{3840, 2160}, 52}, {{3840, 2160}, 53}, {{2560, 1440}, 59}, {{3840, 2160}, 50}, {{3840, 2160}, 100}}};
  for (const auto& [display, percent] : CASES) {
    const auto [width, height] = twattila::frame_history::AspectSize(display[0], display[1], static_cast<float>(percent) / 100.f);
    // The rendered part 0.5, past it empty (a leak of it would show as darker).
    std::vector<std::array<uint16_t, 4>> image(size_t{display[0]} * display[1]);
    for (uint32_t row = 0; row < height; ++row) std::fill_n(image.begin() + (size_t{row} * display[0]), width, std::array<uint16_t, 4>{HALF, HALF, HALF, ONE});
    const auto image_view = View(Texture(display[0], display[1], DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, image.data(), display[0] * 8).Get());
    ShaderInjectData injection = {};
    injection.hdr = 1.f;
    injection.depth_of_field = 1.f;
    injection.render_scale_x = static_cast<float>(width) / static_cast<float>(display[0]);
    injection.render_scale_y = static_cast<float>(height) / static_cast<float>(display[1]);
    const auto injected = Constants(&injection, sizeof(injection));
    for (const auto& shader : shaders) {
      ComPtr<ID3D11ComputeShader> blur;
      device->CreateComputeShader(shader.code.data(), shader.code.size(), nullptr, blur.GetAddressOf());
      const auto output = Texture(display[0], display[1], shader.unorm ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
      const auto target = Target(output.Get());
      for (const bool blurs : {false, true}) {
        constexpr std::array<float, 4> NONE = {};
        const std::array<ID3D11ShaderResourceView*, 3> views = {image_view.Get(), View((blurs ? blurred : sharp).Get()).Detach(), View(sharp.Get()).Detach()};
        const std::array<ID3D11SamplerState*, 2> samplers = {sampler.Get(), sampler.Get()};
        context->ClearUnorderedAccessViewFloat(target.Get(), NONE.data());
        context->CSSetShader(blur.Get(), nullptr, 0);
        context->CSSetShaderResources(0, 3, views.data());
        context->CSSetSamplers(0, 2, samplers.data());
        context->CSSetConstantBuffers(0, 1, kernel.GetAddressOf());
        context->CSSetConstantBuffers(13, 1, injected.GetAddressOf());
        context->CSSetUnorderedAccessViews(0, 1, target.GetAddressOf(), nullptr);
        context->Dispatch((display[0] + 31) / 32, (display[1] + 31) / 32, 1);
        context->ClearState();
        views[1]->Release();
        views[2]->Release();
        // Half floats 0.4995 to 0.5005 around 0x3800; bytes 127 or 128.
        size_t empty = 0;
        size_t wrong = 0;
        size_t outside = 0;
        const auto count = [&](const auto& texels, const auto& right) {
          for (uint32_t row = 0; row < display[1]; ++row) {
            for (uint32_t column = 0; column < display[0]; ++column) {
              const auto& texel = texels[(size_t{row} * display[0]) + column];
              if (row >= height || column >= width) {
                outside += (texel[0] != 0) ? 1 : 0;
              } else if (texel[0] == 0) {
                ++empty;
              } else {
                wrong += right(texel[0]) ? 0 : 1;
              }
            }
          }
        };
        if (shader.unorm) {
          count(Read<std::array<uint8_t, 4>>(output.Get()), [](int value) { return value == 127 || value == 128; });
        } else {
          count(Read<std::array<uint16_t, 4>>(output.Get()), [](int value) { return value >= 0x37FE && value <= 0x3801; });
        }
        Check(empty == 0 && wrong == 0 && outside == 0,
              "blur: %s at %d %% of %u x %u (%u x %u), %s: %zu pixels left out, %zu wrong, %zu written past it", shader.name, percent, display[0], display[1], width,
              height, blurs ? "blurred" : "sharp", empty, wrong, outside);
      }
    }
  }
}

// ---- 5. The game's own bytes.

using Bytes = std::array<uint8_t, 3>;

Bytes CreationBytes() {
  const auto& state = dlss::internal::state;
  if (state.quality_value == nullptr || state.flags_values[0] == nullptr || state.flags_values[1] == nullptr) return {};
  return {*state.quality_value, *state.flags_values[0], *state.flags_values[1]};
}

void TestBytes(const Bytes& game_bytes) {
  constexpr Bytes KNOWN = {NVSDK_NGX_PerfQuality_Value_DLAA, 0x01, 0x41};
  // The creation hook with the game's function behind it left out (it needs a device of the game's).
  auto* const game_create = dlss::internal::original_create;
  dlss::internal::original_create = [](void*, void*, const uint32_t*, const uint32_t*) { return true; };
  dlss::internal::OnCreateFeature(nullptr, nullptr, DISPLAY.data(), DISPLAY.data());
  dlss::internal::original_create = game_create;
  const Bytes changed = CreationBytes();
  constexpr uint8_t LOW_RES = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
  Check(game_bytes == KNOWN && changed == Bytes{NVSDK_NGX_PerfQuality_Value_MaxPerf, 0x01 | LOW_RES, 0x41 | LOW_RES},
        "bytes: a feature at 50 %%: quality %u, flags 0x%02X / 0x%02X", changed[0], changed[1], changed[2]);
  dlss::Uninstall();
  const Bytes after = CreationBytes();
  Check(after[0] == KNOWN[0], "bytes: after Uninstall: quality %u, the game's %u", after[0], KNOWN[0]);
  Check(after[1] == KNOWN[1] && after[2] == KNOWN[2], "bytes: after Uninstall: flags 0x%02X / 0x%02X, the game's 0x%02X / 0x%02X", after[1], after[2], KNOWN[1],
        KNOWN[2]);
  // A fresh load of the add-on looks for the game's bytes: nothing known yet.
  dlss::internal::state.quality_value = nullptr;
  dlss::internal::state.flags_values = {};
  dlss::Install();
  Check(CreationBytes() == KNOWN, "bytes: found by the next Install");
  dlss::Uninstall();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("tests <empire.retail.x64.dll> [plain]\n");
    return 2;
  }
  if (LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES) == nullptr) {
    std::printf("FAIL setup: the game's module (%lu)\n", GetLastError());
    return 2;
  }
  const auto adapter = tw_test::Adapter();
  HRESULT made = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (argc > 2) ? 0 : D3D11_CREATE_DEVICE_DEBUG, nullptr, 0, D3D11_SDK_VERSION,
                                   device.GetAddressOf(), nullptr, context.GetAddressOf());
  if (FAILED(made)) {
    std::printf("no debug layer (0x%08lX)\n", made);
    made = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf());
  }
  if (FAILED(made)) return 2;
  mock_device.native = device;
  list.owner = &mock_device;
  list.native = context;
  dlss::Install();
  const Bytes game_bytes = CreationBytes();
  rays::Install(true, false);
  TestFirstFrame();
  TestFlatFrame();
  TestRowsOff();
  TestBlur();
  dlss::RequestScale(0.5f);
  dlss::UpdateFeature();
  TestBytes(game_bytes);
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
