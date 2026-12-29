// The HUD's own opacity for frame generation (frame_generation.hpp HudLayer, R-2402) through KeepOutput, the two events as ReShade raises
// them (behind D3D11's call), OnReshadePresent and a helper that only answers, 1920 x 1080 and 3840 x 2160. Bars, written before any run:
// T1a the picture's colours are byte-equal with the layer on and off.
// T1b the opacity is 1 - the product of (1 - a) of the covering draws, within 1 / 255: 0 under a lens flare, the vignette, a glow, a
//     multiplying draw and one that writes no colour, 1 under a draw that does not blend, whatever its alpha, and under a panel over it.
//     Control: a picture that starts with alpha 1.
// T1c the same where the events name the game's own 8-bit picture and the draws go into its clone (utils/resource.hpp), which is bound
//     once more while the layer is open.
// T1d another target in between: byte-equal in all four channels to the run without the layer, no opacity sent, one log line; no target
//     bound closes nothing.
// T1e a draw that blends by the picture's alpha: the layer off, one log line, the frames after it byte-equal to the row off.
// T1f the game's own blend state, factor and sample mask are bound again at the picture's copy, the present and Uninstall, its reference
//     count at last as before; at the device's end everything is let go without a call on its context. The game clears its whole
//     state while the layer is open: a draw behind it counts as one that does not blend, and D3D11's default is what comes back.
// T1g the row off: no event registered, the game's state never exchanged.
// T1h the picture's view gone between the HUD and the present: no opacity sent.
// T1j See-Through Panels at HDR-Matched (fg_hud_alpha_shown.cs_5_0.hlsl), with the add-on's own swap chain shaders and constants, on every
//     kind of chain: against the same rule worked out here in double from the finished picture and the ten-bit HUD-less image [Smith and
//     Blinn, Blue Screen Matting, SIGGRAPH 1996, Theorem 4], all but 1 in 10,000 of the pixels within 1 / 255 and none over 3 / 255 (32-bit
//     numbers alone are up to .0013 off, calculated); 0 and 1 stay what they are; scRGB's differs from HDR10's by more than 1 / 255 in at
//     most 1 % of the pixels (one ten-bit step of the HUD-less image, calculated .25 %). Controls: the draws' own number fails it on HDR10
//     and with gamma 2.0; back at NVIDIA the next frame has T1b's again. Its faults are changed shaders: -Root alone, the same program.
// T1k the opacity goes to FSR Frame Generation as to DLSS (T1b's rule), not to XeSS.
// The faults of a changed tree (run.ps1 -Root) must each turn the bar they belong to: the chain's faults.py names them.
// Included by tests.cpp behind its CHECK, log and event lists.
#pragma once

#include <DirectXPackedVector.h>

#include "src/games/twattila/shared.h"
#include "../tw_file_includes.hpp"

namespace hud_layer {

struct ViewDevice : mock::Device {
  reshade::api::resource get_resource_from_view(reshade::api::resource_view view) const override {
    ComPtr<ID3D11Resource> resource;
    reinterpret_cast<ID3D11View*>(view.handle)->GetResource(&resource);
    return {reinterpret_cast<uint64_t>(resource.Get())};
  }
};

enum Blend : uint32_t { ALPHA, PREMULTIPLIED, ADD, MULTIPLY, NONE, NO_COLOUR, BY_PICTURE_ALPHA, BLENDS };

struct HudDraw {
  std::array<float, 4> box;  // left, top, right, bottom in shares of the picture
  std::array<float, 4> colour;
  Blend blend;
  bool effect = false;  // a lens flare or the vignette, not the HUD
};

// Four columns, three rows of cells.
constexpr std::array<float, 4> Cell(float column, float row) { return {column / 4.f + 0.02f, row / 3.f + 0.02f, column / 4.f + 0.2f, row / 3.f + 0.25f}; }
constexpr std::array DRAWS = {
    HudDraw{{0.f, 0.f, 1.f, 1.f}, {0.f, 0.f, 0.f, 0.25f}, ALPHA, true},       // the vignette
    HudDraw{{0.6f, 0.f, 1.f, 1.f}, {0.3f, 0.2f, 0.1f, 0.7f}, ADD, true},      // a flare
    HudDraw{Cell(0.f, 0.f), {0.f, 0.f, 0.f, 0.5f}, ALPHA},                    // black panel
    HudDraw{Cell(1.f, 0.f), {0.35f, 0.2f, 0.1f, 0.3f}, ALPHA},                // brown panel
    HudDraw{Cell(2.f, 0.f), {1.f, 1.f, 1.f, 0.1f}, ALPHA},                    // white tooltip
    HudDraw{Cell(3.f, 0.f), {1.5f, 1.4f, 1.f, 1.f}, ALPHA},                   // solid text
    HudDraw{Cell(0.f, 1.f), {0.f, 0.f, 0.f, 0.5f}, ALPHA},                    // two over each other
    HudDraw{{0.1f, 0.4f, 0.24f, 0.62f}, {0.35f, 0.2f, 0.1f, 0.3f}, ALPHA},
    HudDraw{Cell(1.f, 1.f), {0.5f, 0.4f, 0.2f, 0.8f}, ADD},                   // a glow
    HudDraw{Cell(2.f, 1.f), {0.5f, 0.6f, 0.7f, 0.6f}, MULTIPLY},
    HudDraw{Cell(3.f, 1.f), {0.f, 0.f, 0.f, 0.5f}, ALPHA},                    // blending off over a panel
    HudDraw{{0.8f, 0.4f, 0.9f, 0.5f}, {0.2f, 0.3f, 0.4f, 0.3f}, NONE},
    HudDraw{{0.82f, 0.42f, 0.88f, 0.48f}, {0.f, 0.f, 0.f, 0.5f}, ALPHA},      // a panel over that
    HudDraw{Cell(0.f, 2.f), {1.f, 1.f, 1.f, 0.9f}, NO_COLOUR},
    HudDraw{Cell(1.f, 2.f), {0.4f, 0.4f, 0.4f, 1.5f}, ALPHA},
    HudDraw{Cell(2.f, 2.f), {0.1f, 0.1f, 0.2f, 0.4f}, PREMULTIPLIED},
};
constexpr size_t DETOUR = 8;  // the draw before which another target is bound (T1d)
constexpr HudDraw AFTER_CLEAR = {Cell(3.f, 2.f), {0.2f, 0.3f, 0.4f, 0.3f}, NONE};  // with the state ClearState leaves

struct FrameOptions {
  bool layer = true;
  bool shown = false;           // See-Through Panels at HDR-Matched
  bool cloned = false;          // the events name the 8-bit picture
  uint16_t first_alpha = 0;     // the output pass's, a half
  bool detour = false;          // draws into another target in between
  bool unbound = false;         // and no target bound for a moment
  bool by_picture_alpha = false;
  bool cleared = false;         // ClearState behind the draws, then AFTER_CLEAR
  bool copied = true;           // the game's copy closes the layer (else its present)
  bool view_lost = false;
};

struct FrameResult {
  std::vector<uint8_t> picture;  // RGBA16F
  std::vector<uint8_t> other;
  std::vector<uint8_t> opacity;  // R8
  std::vector<uint8_t> hudless;  // R10G10B10A2, with FrameOptions::shown
  bool sent = false;
  bool open_before_end = false;
  bool whole = false;
  bool own_state = false;        // the game's state bound behind the closing call, and the present
  uint32_t exchanged = 0;
};

// A swap chain and what the add-on's constants say of it.
struct Chain {
  const char* name;
  float encoding;  // shared.h swap_chain_encoding
  float gamma_correction;
  bool scrgb;
};
constexpr std::array CHAINS = {
    Chain{"HDR10, gamma 2.2", 0.f, 1.f, false}, Chain{"scRGB, gamma 2.2", 1.f, 1.f, true}, Chain{"HDR10, gamma 2.0", 0.f, 0.f, false},
    Chain{"SDR, gamma 2.2", 2.f, 1.f, false},   Chain{"SDR, gamma 2.0", 2.f, 0.f, false},  Chain{"SDR on an scRGB chain, gamma 2.0", 2.f, 0.f, true},
};
constexpr double UI_NITS = 203.;
constexpr double PEAK_NITS = 600.;  // under the brightest of the picture, so that some of it is cut there

// T1j's rule in double, written from the formulas and not from the shaders.
struct Matched {
  using Colour = std::array<double, 3>;
  bool sdr;
  double gamma;

  static Colour Each(const Colour& colour, double (*change)(double, double), double by) {
    return {change(colour[0], by), change(colour[1], by), change(colour[2], by)};
  }
  static Colour Mixed(const std::array<Colour, 3>& rows, const Colour& colour) {
    Colour mixed = {};
    for (size_t row = 0; row < 3; ++row) mixed[row] = (rows[row][0] * colour[0]) + (rows[row][1] * colour[1]) + (rows[row][2] * colour[2]);
    return mixed;
  }
  static double Power(double value, double power) { return std::copysign(std::pow(std::abs(value), power), value); }
  // SMPTE ST 2084, light in units of UI_NITS.
  static double Signal(double light, double) {
    const double root = std::pow(std::max(light, 0.) * UI_NITS / 10000., 2610. / 16384.);
    return std::pow(((3424. / 4096.) + (2413. / 128. * root)) / (1. + (2392. / 128. * root)), 2523. / 32.);
  }
  static double Light(double signal, double) {
    const double root = std::pow(signal, 32. / 2523.);
    return std::pow(std::max(root - (3424. / 4096.), 0.) / ((2413. / 128.) - (2392. / 128. * root)), 16384. / 2610.) * 10000. / UI_NITS;
  }
  [[nodiscard]] Colour Shown(const Colour& frame) const {
    const auto clamped = [](double value, double) { return std::clamp(value, 0., 1.); };
    if (sdr && gamma == 2.2) return Each(frame, clamped, 0.);
    const Colour light = Each(frame, Power, gamma);
    if (sdr) return Each(Each(light, clamped, 0.), Power, 1. / 2.2);
    Colour wide = Mixed({{{.627403895934699, .329283038377884, .043313065687417}, {.069097289358232, .919540395075459, .011362315566309}, {.016391438875150, .088013307877226, .895595253247624}}}, light);
    for (double& channel : wide) channel = std::max(channel, 0.);
    if (const double most = std::ranges::max(wide); most > PEAK_NITS / UI_NITS) {
      for (double& channel : wide) channel *= PEAK_NITS / UI_NITS / most;
    }
    return Each(wide, Signal, 0.);
  }
  [[nodiscard]] double Opacity(const Colour& frame, double alpha, const Colour& hudless) const {
    if (alpha <= 0. || alpha >= 1. || std::ranges::max(hudless) <= 1. / 1023.) return std::clamp(alpha, 0., 1.);
    const Colour light = (sdr ? Each(hudless, Power, 2.2)
                              : Mixed({{{1.660491002108435, -.587641138788550, -.072849863319885}, {-.124550474521591, 1.132899897125960, -.008349422604369}, {-.018150763354905, -.100578898008007, 1.118729661362913}}},
                                      Each(hudless, Light, 0.)));
    const Colour scene = Each(light, Power, 1. / gamma);
    const Colour darker = Each({light[0] * .9, light[1] * .9, light[2] * .9}, Power, 1. / gamma);
    Colour under_darker = {};
    for (size_t channel = 0; channel < 3; ++channel) under_darker[channel] = frame[channel] + ((1. - alpha) * (darker[channel] - scene[channel]));
    const std::array<Colour, 4> shown = {Shown(scene), Shown(darker), Shown(frame), Shown(under_darker)};
    double over = 0.;
    double under = 0.;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double step = shown[0][channel] - shown[1][channel];
      over += (shown[2][channel] - shown[3][channel]) * step;
      under += step * step;
    }
    return under == 0. ? alpha : std::clamp(1. - (over / under), 1. / 255., 1.);
  }
};

// How many bars failed. `stuck`: the last fence's numbers left with the new one (the control of EndWhenStuck).
static int Test(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain, const std::string& root, std::span<const uint8_t> vertex_code,
                std::span<const uint8_t> pixel_code, const std::array<float, 4>& injection, bool stuck) {
  namespace api = twattila::frame_generation;
  namespace store = renodx::utils::resource;
  using reshade::addon_event;
  int failures = 0;
  const auto bar = [&failures](const std::string& what, bool ok) {
    std::printf("%s %s\n", (ok ? "ok  " : "FAIL"), what.c_str());
    failures += (ok ? 0 : 1);
  };
  const auto compiled = [](const std::string& source, const char* profile) {
    ComPtr<ID3DBlob> code;
    CHECK(SUCCEEDED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)));
    return code;
  };
  const auto code_of = [](ID3DBlob* code) { return std::span(static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()); };
  const auto product = [&root](const char* name, const char* profile) {
    const auto code = tw_test::CompileFile(std::filesystem::path(root) / "src/games/twattila" / name, "main", profile);
    CHECK(code);
    return code;
  };
  const auto opacity_code = product("fg_hud_alpha.cs_5_0.hlsl", "cs_5_0");
  const auto shown_opacity_code = product("fg_hud_alpha_shown.cs_5_0.hlsl", "cs_5_0");
  const auto chain_vertex_code = product("swap_chain_proxy_vertex_shader.vs_5_x.hlsl", "vs_5_0");
  const auto chain_pixel_code = product("swap_chain_proxy_pixel_shader.ps_5_x.hlsl", "ps_5_0");
  const auto to_hdr10_code = product("fg_hdr10.ps_5_0.hlsl", "ps_5_0");
  const auto to_sdr_code = product("fg_sdr.ps_5_0.hlsl", "ps_5_0");
  const auto quad_code = compiled("cbuffer b : register(b0) { float4 colour; } float4 main() : SV_Target { return colour; }", "ps_5_0");
  ComPtr<ID3D11VertexShader> quad_vertex;
  ComPtr<ID3D11PixelShader> quad_pixel;
  ComPtr<ID3D11Buffer> quad_constants;
  CHECK(SUCCEEDED(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, &quad_vertex)));
  CHECK(SUCCEEDED(device->CreatePixelShader(quad_code->GetBufferPointer(), quad_code->GetBufferSize(), nullptr, &quad_pixel)));
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  CHECK(SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, &quad_constants)));

  // The game's blend states, the alpha half as the colours'.
  std::array<ComPtr<ID3D11BlendState>, BLENDS> blends;
  for (uint32_t blend = 0; blend < BLENDS; ++blend) {
    if (blend == NONE) continue;  // the game binds none: D3D11's default
    D3D11_BLEND_DESC desc = CD3D11_BLEND_DESC(D3D11_DEFAULT);
    auto& target = desc.RenderTarget[0];
    target.BlendEnable = TRUE;
    target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
    target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    if (blend == PREMULTIPLIED || blend == ADD) target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_ONE;
    if (blend == ADD) target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_ONE;
    if (blend == MULTIPLY) {
      target.SrcBlend = D3D11_BLEND_DEST_COLOR;
      target.SrcBlendAlpha = D3D11_BLEND_DEST_ALPHA;
      target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_ZERO;
    }
    if (blend == NO_COLOUR) target.RenderTargetWriteMask = 0;
    if (blend == BY_PICTURE_ALPHA) {
      target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_DEST_ALPHA;
      target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_INV_DEST_ALPHA;
    }
    CHECK(SUCCEEDED(device->CreateBlendState(&desc, &blends[blend])));
  }
  const auto references = [&blends] {
    std::array<ULONG, BLENDS> counts = {};
    for (uint32_t blend = 0; blend < BLENDS; ++blend) {
      if (!blends[blend]) continue;
      blends[blend]->AddRef();
      counts[blend] = blends[blend]->Release();
    }
    return counts;
  };

  ViewDevice mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  mock::Queue queue;
  queue.commands = &commands;
  mock::Runtime runtime;
  runtime.queue = &queue;
  runtime.chain = chain;
  CHECK(store::shared.RegisterModule());

  // The game's calls, each with ReShade's event behind it. The last state it bound, as the bars look for it.
  constexpr std::array<float, 4> FACTOR = {0.f, 0.25f, 0.5f, 0.f};
  constexpr UINT SAMPLE_MASK = 0xFFFFFFF7u;
  ID3D11BlendState* last_blend = nullptr;
  std::array<float, 4> last_factor = FACTOR;
  UINT last_mask = SAMPLE_MASK;
  const auto raise_pipeline = [&](reshade::api::pipeline_stage stages) {
    for (void* callback : std::vector(event_lists[addon_event::bind_pipeline])) {
      reinterpret_cast<reshade::addon_event_traits<addon_event::bind_pipeline>::decl>(callback)(&commands, stages, {reinterpret_cast<uint64_t>(last_blend)});
    }
  };
  const auto raise_targets = [&](std::span<const reshade::api::resource_view> views) {
    for (void* callback : std::vector(event_lists[addon_event::bind_render_targets_and_depth_stencil])) {
      reinterpret_cast<reshade::addon_event_traits<addon_event::bind_render_targets_and_depth_stencil>::decl>(callback)(
          &commands, static_cast<uint32_t>(views.size()), views.data(), {});
    }
  };
  const auto bind_blend = [&](Blend blend) {
    last_blend = blends[blend].Get();
    last_factor = FACTOR;
    last_mask = SAMPLE_MASK;
    context->OMSetBlendState(last_blend, FACTOR.data(), SAMPLE_MASK);
    raise_pipeline(reshade::api::pipeline_stage::output_merger);
  };
  // As ReShade's d3d11_device_context.cpp invoke_bind_default_state_events.
  const auto clear_state = [&] {
    last_blend = nullptr;
    last_factor = {1.f, 1.f, 1.f, 1.f};
    last_mask = D3D11_DEFAULT_SAMPLE_MASK;
    context->ClearState();
    raise_pipeline(reshade::api::pipeline_stage::all);
    raise_targets(std::array<reshade::api::resource_view, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT>{});
  };
  // `named`: the view the event names (the clone's own one where null).
  const auto bind_target = [&](ID3D11RenderTargetView* view, ID3D11RenderTargetView* named) {
    context->OMSetRenderTargets(1, &view, nullptr);
    raise_targets(std::array{reshade::api::resource_view{reinterpret_cast<uint64_t>(named != nullptr ? named : view)}});
  };
  const auto own_state_bound = [&] {
    ComPtr<ID3D11BlendState> bound;
    std::array<float, 4> factor = {};
    UINT mask = 0;
    context->OMGetBlendState(&bound, factor.data(), &mask);
    return bound.Get() == last_blend && factor == last_factor && mask == last_mask;
  };
  const auto lines_with = [](const char* text) {
    return std::ranges::count_if(all_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };

  auto& bridge = twattila::dlaa_bridge::bridge;
  static twattila::dlaa_bridge::Shared shared = {};
  shared.ready = twattila::dlaa_bridge::READY_UP;
  shared.fg_running = twattila::dlaa_bridge::FG_BACKEND_DLSS;
  CHECK(SUCCEEDED(ComPtr<ID3D11Device>(device).As(&bridge.device)));
  CHECK(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&bridge.fence))));
  // A new fence starts at 0, the bridge's numbers with it, as in dlaa_bridge::Prepare: else the first shared write waits for the last
  // fence's value on this one, in front of every signal of the same context.
  if (!stuck) {
    bridge.value = 0;
    bridge.deferred = 0;
  }
  ComPtr<ID3D11DeviceContext4> context4;
  CHECK(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&context4))));
  bridge.started = true;
  bridge.shared = &shared;
  bridge.options.fg_hud_alpha = true;
  bridge.fg_format = DXGI_FORMAT_R10G10B10A2_UNORM;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
  std::atomic<bool> stop = false;
  std::atomic<int> requests = 0;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      shared.evaluated = 1;
      shared.done_value = shared.value + 1;
      ++requests;
      SetEvent(bridge.done);
    }
  });
  const auto install = [&] {
    api::Install(vertex_code, pixel_code, injection.data(), sizeof(injection), pixel_code);
    api::InstallHudLayer(code_of(opacity_code.Get()), code_of(shown_opacity_code.Get()));
    fg::state.scrgb = false;
  };

  context->ClearState();
  bind_blend(ALPHA);
  const auto references_before = references();
  install();
  for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{3840u, 2160u}}) {
    const std::string size = " (" + std::to_string(width) + " x " + std::to_string(height) + ")";
    const auto texture = [&](DXGI_FORMAT format, UINT bind) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
      ComPtr<ID3D11Texture2D> made;
      CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made)));
      return made;
    };
    const auto read = [&](ID3D11Texture2D* from, size_t texel) {
      D3D11_TEXTURE2D_DESC desc = {};
      from->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> staging;
      CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
      context->CopyResource(staging.Get(), from);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      CHECK(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
      std::vector<uint8_t> bytes(size_t{width} * height * texel);
      for (UINT y = 0; y < height; ++y) {
        std::memcpy(bytes.data() + (size_t{y} * width * texel), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), width * texel);
      }
      context->Unmap(staging.Get(), 0);
      return bytes;
    };
    constexpr UINT DRAWN = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    const auto picture = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, DRAWN);
    const auto other = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, DRAWN);
    const auto game_picture = texture(DXGI_FORMAT_R8G8B8A8_UNORM, DRAWN);
    const auto back_buffer = texture(DXGI_FORMAT_R10G10B10A2_UNORM, DRAWN);
    const auto float_back_buffer = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, DRAWN);
    ComPtr<ID3D11RenderTargetView> picture_view;
    ComPtr<ID3D11RenderTargetView> other_view;
    ComPtr<ID3D11RenderTargetView> game_view;
    CHECK(SUCCEEDED(device->CreateRenderTargetView(picture.Get(), nullptr, &picture_view)));
    CHECK(SUCCEEDED(device->CreateRenderTargetView(other.Get(), nullptr, &other_view)));
    CHECK(SUCCEEDED(device->CreateRenderTargetView(game_picture.Get(), nullptr, &game_view)));
    store::UpsertResourceInfo({reinterpret_cast<uint64_t>(game_picture.Get())}, [&](store::ResourceInfo* info, bool) {
      info->clone = {reinterpret_cast<uint64_t>(picture.Get())};
      info->clone_enabled = true;
    });
    runtime.back_buffer = back_buffer.Get();
    fg::state.objects = {};
    bridge.width = bridge.input_width = width;
    bridge.height = bridge.input_height = height;
    bridge.fg_frame = texture(DXGI_FORMAT_R10G10B10A2_UNORM, DRAWN);
    CHECK(SUCCEEDED(device->CreateRenderTargetView(bridge.fg_frame.Get(), nullptr, bridge.fg_frame_rtv.ReleaseAndGetAddressOf())));
    bridge.fg_hudless = texture(DXGI_FORMAT_R10G10B10A2_UNORM, DRAWN);
    CHECK(SUCCEEDED(device->CreateRenderTargetView(bridge.fg_hudless.Get(), nullptr, bridge.fg_hudless_rtv.ReleaseAndGetAddressOf())));
    bridge.fg_hud_alpha.texture = texture(DXGI_FORMAT_R8_UNORM, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    CHECK(SUCCEEDED(device->CreateUnorderedAccessView(bridge.fg_hud_alpha.texture.Get(), nullptr, bridge.fg_hud_alpha.uav.ReleaseAndGetAddressOf())));
    std::vector<uint16_t> scene(size_t{width} * height * 4);
    const auto box_of = [&](const HudDraw& draw) {
      return std::array{std::floor(draw.box[0] * static_cast<float>(width)), std::floor(draw.box[1] * static_cast<float>(height)),
                        std::floor(draw.box[2] * static_cast<float>(width)), std::floor(draw.box[3] * static_cast<float>(height))};
    };

    const auto frame = [&](const FrameOptions& options) {
      FrameResult result;
      // The output pass's picture: 2^-6 to under 2, no two neighbours alike.
      for (size_t index = 0; index < scene.size(); ++index) {
        scene[index] = static_cast<uint16_t>(index % 4 == 3 ? options.first_alpha : 0x2400u + ((index * 7919u) % 0x1C00u));
      }
      context->UpdateSubresource(picture.Get(), 0, nullptr, scene.data(), width * 8, 0);
      context->UpdateSubresource(other.Get(), 0, nullptr, scene.data(), width * 8, 0);
      ID3D11RenderTargetView* const named = (options.cloned ? game_view.Get() : nullptr);
      const auto shader_state = [&] {
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(quad_vertex.Get(), nullptr, 0);
        context->PSSetShader(quad_pixel.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, quad_constants.GetAddressOf());
      };
      const auto draw_quad = [&](const HudDraw& draw) {
        const auto box = box_of(draw);
        const D3D11_VIEWPORT viewport = {.TopLeftX = box[0], .TopLeftY = box[1], .Width = box[2] - box[0], .Height = box[3] - box[1], .MaxDepth = 1.f};
        context->RSSetViewports(1, &viewport);
        context->UpdateSubresource(quad_constants.Get(), 0, nullptr, draw.colour.data(), 0, 0);
        context->Draw(3, 0);
      };
      api::Update({.multiplier = 2, .hud_layer = options.layer, .hud_layer_shown = options.shown});
      bind_target(picture_view.Get(), named);
      bind_blend(NONE);
      api::KeepFrame(context, nullptr, {.width = width, .height = height});
      shader_state();
      api::KeepOutput(context, picture.Get());
      Blend last = NONE;
      for (size_t index = 0; index < DRAWS.size(); ++index) {
        const HudDraw& draw = DRAWS[index];
        if (index == DETOUR && options.unbound) {
          bind_target(nullptr, nullptr);
          result.open_before_end = fg::hud_picture.load() != nullptr;
          bind_target(picture_view.Get(), named);
        }
        if (index == DETOUR && options.detour) {
          // The state that is bound, and one bound there.
          bind_target(other_view.Get(), nullptr);
          draw_quad(DRAWS[2]);
          bind_blend(NONE);
          draw_quad(DRAWS[3]);
          bind_blend(last);
          bind_target(picture_view.Get(), named);
        }
        // The game binds its state where it changes.
        if (index == 0 || draw.blend != last) {
          bind_blend(draw.blend);
          last = draw.blend;
        }
        if (draw.effect) {
          api::KeepAlpha(context);
        }
        draw_quad(draw);
        if (draw.effect) {
          api::KeepOutput(context, picture.Get());
        }
      }
      if (options.by_picture_alpha) {
        bind_blend(BY_PICTURE_ALPHA);
        draw_quad(DRAWS[4]);
      }
      if (options.cleared) {
        clear_state();
        shader_state();
        bind_target(picture_view.Get(), named);
        draw_quad(AFTER_CLEAR);
      }
      if (!options.unbound) {
        result.open_before_end = fg::hud_picture.load() != nullptr;
      }
      if (options.copied) {
        api::EndHud();
        result.own_state = own_state_bound();
      }
      if (options.view_lost) {
        fg::OnDestroySwapchain(nullptr, true);
      }
      const int before = requests;
      fg::OnReshadePresent(&runtime);
      CHECK(requests == before + 1);
      CHECK(SUCCEEDED(context4->Signal(bridge.fence.Get(), shared.done_value)));
      result.own_state = own_state_bound() && (result.own_state || !options.copied);
      result.sent = shared.fg_hud_alpha_written == 1;
      result.whole = fg::state.hud.whole && fg::state.hud.counted;
      result.exchanged = fg::state.hud.exchanged;
      CHECK(shared.fg_hudless_valid == 1 && shared.fg_inputs == 1);
      result.picture = read(picture.Get(), 8);
      result.other = read(other.Get(), 8);
      result.opacity = read(bridge.fg_hud_alpha.texture.Get(), 1);
      if (options.shown) {
        result.hudless = read(bridge.fg_hudless.Get(), 4);
      }
      return result;
    };
    const auto colours_unlike = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
      size_t unlike = 0;
      for (size_t texel = 0; texel < a.size(); texel += 8) unlike += (std::memcmp(a.data() + texel, b.data() + texel, 6) != 0) ? 1 : 0;
      return unlike;
    };
    // T1b's rule, worked out here from the draws.
    const auto opacity_unlike = [&](const FrameResult& result, bool cleared = false) {
      std::vector<HudDraw> draws(DRAWS.begin(), DRAWS.end());
      if (cleared) {
        draws.push_back(AFTER_CLEAR);
      }
      std::vector<float> wanted(size_t{width} * height);
      for (const HudDraw& draw : draws) {
        if (draw.effect || (draw.blend != ALPHA && draw.blend != PREMULTIPLIED && draw.blend != NONE)) continue;
        const auto box = box_of(draw);
        for (auto y = static_cast<size_t>(box[1]); y < static_cast<size_t>(box[3]); ++y) {
          for (auto x = static_cast<size_t>(box[0]); x < static_cast<size_t>(box[2]); ++x) {
            float& one = wanted[(y * width) + x];
            one = (draw.blend == NONE ? 1.f : draw.colour[3] + ((1.f - draw.colour[3]) * one));
          }
        }
      }
      size_t unlike = 0;
      for (size_t pixel = 0; pixel < wanted.size(); ++pixel) {
        unlike += (std::abs((static_cast<float>(result.opacity[pixel]) / 255.f) - std::clamp(wanted[pixel], 0.f, 1.f)) > 1.f / 255.f) ? 1 : 0;
      }
      return unlike;
    };

    const FrameResult off = frame({.layer = false});
    bar("T1g row off: no event registered, no state exchanged, nothing sent" + size,
        event_lists[addon_event::bind_pipeline].empty() && event_lists[addon_event::bind_render_targets_and_depth_stencil].empty() && !off.open_before_end && off.own_state
            && off.exchanged == 0 && !off.sent && fg::state.objects.blend_twins.empty());
    const FrameResult on = frame({});
    bar("T1a colours with the layer on: " + std::to_string(colours_unlike(on.picture, off.picture)) + " pixels unlike" + size,
        colours_unlike(on.picture, off.picture) == 0 && event_lists[addon_event::bind_pipeline].size() == 1);
    bar("T1b opacity: " + std::to_string(opacity_unlike(on)) + " pixels wrong, " + std::to_string(on.exchanged) + " states exchanged" + size,
        opacity_unlike(on) == 0 && on.sent && on.open_before_end && on.exchanged > DRAWS.size() / 2);
    bar("T1f the game's own state behind the copy and the present" + size, on.own_state);
    const FrameResult full = frame({.first_alpha = 0x3C00});
    bar("CONTROL T1b, the output pass leaves alpha 1: " + std::to_string(opacity_unlike(full)) + " pixels wrong" + size, opacity_unlike(full) > size_t{width} * height / 2);
    const FrameResult cloned = frame({.cloned = true, .unbound = true});
    bar("T1c the events name the 8-bit picture: " + std::to_string(opacity_unlike(cloned)) + " pixels wrong" + size,
        cloned.open_before_end && cloned.sent && opacity_unlike(cloned) == 0 && cloned.whole && colours_unlike(cloned.picture, off.picture) == 0);
    const FrameResult present = frame({.copied = false});
    bar("T1f closed by the present" + size, present.own_state && present.sent && opacity_unlike(present) == 0);
    for (const uint32_t backend : {twattila::dlaa_bridge::FG_BACKEND_FSR, twattila::dlaa_bridge::FG_BACKEND_XESS}) {
      const bool opens = backend == twattila::dlaa_bridge::FG_BACKEND_FSR;
      shared.fg_running = backend;
      const FrameResult other_maker = frame({});
      bar(std::string("T1k ") + twattila::dlaa_bridge::FG_BACKEND_NAMES[backend] + ": the HUD's opacity " + (opens ? "sent" : "not sent") + size,
          other_maker.open_before_end == opens && other_maker.sent == opens && (!opens || opacity_unlike(other_maker) == 0));
    }
    shared.fg_running = twattila::dlaa_bridge::FG_BACKEND_DLSS;
    const FrameResult cleared_off = frame({.layer = false, .cleared = true});
    for (const bool copied : {true, false}) {
      const FrameResult cleared = frame({.cleared = true, .copied = copied});
      bar("T1f the game clears its whole state in between, closed by the " + std::string(copied ? "copy" : "present") + ": " + std::to_string(opacity_unlike(cleared, true))
              + " pixels wrong, " + std::to_string(colours_unlike(cleared.picture, cleared_off.picture)) + " colours unlike" + size,
          cleared.open_before_end && cleared.sent && cleared.own_state && opacity_unlike(cleared, true) == 0 && colours_unlike(cleared.picture, cleared_off.picture) == 0);
    }
    const FrameResult unbound = frame({.unbound = true});
    bar("T1d no target bound for a moment closes nothing" + size, unbound.open_before_end && unbound.sent && opacity_unlike(unbound) == 0);
    const FrameResult lost = frame({.view_lost = true});
    bar("T1h the picture's view lost before the present: no opacity sent" + size, !lost.sent && lost.own_state);

    const FrameResult detour_off = frame({.layer = false, .detour = true});
    const FrameResult detour = frame({.detour = true});
    const FrameResult detour_again = frame({.detour = true, .copied = false});
    bar("T1d another target in between: its bytes as without the layer, the picture's colours too, no opacity sent" + size,
        detour.other == detour_off.other && detour_again.other == detour_off.other && detour_off.other != off.other && colours_unlike(detour.picture, detour_off.picture) == 0
            && !detour.sent && !detour_again.sent && !detour.whole && detour.own_state && detour_again.own_state);
    bar("T1d its one log line", lines_with("draws into another target") == 1);

    const auto refusals = lines_with("cannot be counted");
    const FrameResult refused = frame({.by_picture_alpha = true});
    const bool off_now = fg::state.hud.refused && !api::HudLayerWanted();
    const FrameResult after_off = frame({.layer = false, .by_picture_alpha = true});
    const FrameResult after = frame({.by_picture_alpha = true});
    bar("T1e a draw that blends by the picture's alpha: the layer off, one log line, the next frame's bytes as with the row off" + size,
        off_now && !refused.sent && refused.own_state && !after.sent && after.exchanged == 0 && after.picture == after_off.picture && lines_with("cannot be counted") == refusals + 1);
    fg::state.hud.refused = false;
    const FrameResult again = frame({});
    bar("T1b once more: " + std::to_string(opacity_unlike(again)) + " pixels wrong" + size, again.sent && opacity_unlike(again) == 0);

    // T1j.
    std::vector<uint8_t> hdr10_opacity;
    for (const Chain& chain_kind : CHAINS) {
      ShaderInjectData chain_constants = {.peak_white_nits = PEAK_NITS, .diffuse_white_nits = UI_NITS, .graphics_white_nits = UI_NITS,
                                          .gamma_correction = chain_kind.gamma_correction, .swap_chain_encoding = chain_kind.encoding, .hdr = 1.f};
      const bool sdr = chain_kind.encoding == 2.f;
      chain_constants.sdr_linear_output = ((sdr && chain_kind.scrgb) ? 1.f : 0.f);
      api::Uninstall();
      api::Install(code_of(chain_vertex_code.Get()), code_of(chain_pixel_code.Get()), &chain_constants, sizeof(chain_constants), code_of(to_hdr10_code.Get()),
                   fg::INJECTION_SLOT, code_of(to_sdr_code.Get()), &chain_constants.sdr_linear_output);
      api::InstallHudLayer(code_of(opacity_code.Get()), code_of(shown_opacity_code.Get()));
      fg::state.scrgb = chain_kind.scrgb;
      runtime.back_buffer = (chain_kind.scrgb ? float_back_buffer : back_buffer).Get();
      const FrameResult matched = frame({.shown = true});
      const Matched rule = {.sdr = sdr, .gamma = (chain_kind.gamma_correction != 0.f ? 2.2 : 2.)};
      size_t judged = 0;
      size_t own_wrong = 0;
      size_t wrong = 0;
      double worst = 0.;
      for (size_t pixel = 0; pixel < matched.opacity.size(); ++pixel) {
        std::array<uint16_t, 4> halves = {};
        uint32_t ten_bits = 0;
        std::memcpy(halves.data(), matched.picture.data() + (pixel * 8), 8);
        std::memcpy(&ten_bits, matched.hudless.data() + (pixel * 4), 4);
        const auto value = [&halves](size_t channel) { return static_cast<double>(DirectX::PackedVector::XMConvertHalfToFloat(halves[channel])); };
        const auto shown = [ten_bits](int shift) { return static_cast<double>((ten_bits >> shift) & 1023u) / 1023.; };
        const double own = std::clamp(value(3), 0., 1.);
        const double wanted = rule.Opacity({value(0), value(1), value(2)}, value(3), {shown(0), shown(10), shown(20)});
        const double off = std::abs((matched.opacity[pixel] / 255.) - wanted);
        judged += ((own > 0. && own < 1.) ? 1 : 0);
        own_wrong += (std::abs(own - wanted) > 2. / 255. ? 1 : 0);
        wrong += (off > 1. / 255. ? 1 : 0);
        worst = std::max(worst, off);
      }
      const std::string where = std::string(chain_kind.name) + size;
      bar("T1j matched, " + where + ": " + std::to_string(wrong) + " of " + std::to_string(judged) + " pixels over 1 / 255 off, at most " + std::to_string(worst * 255.) + " / 255",
          matched.sent && judged > matched.opacity.size() / 20 && wrong * 10000 <= judged && worst <= 3. / 255.);
      if (!sdr || chain_kind.gamma_correction == 0.f) {
        bar("CONTROL T1j the draws' own number, " + where + ": " + std::to_string(own_wrong) + " pixels wrong", own_wrong > judged / 2);
      }
      if (hdr10_opacity.empty()) {
        hdr10_opacity = matched.opacity;
      } else if (!sdr && chain_kind.scrgb) {
        size_t unlike = 0;
        for (size_t pixel = 0; pixel < hdr10_opacity.size(); ++pixel) unlike += (std::abs(hdr10_opacity[pixel] - matched.opacity[pixel]) > 1 ? 1 : 0);
        bar("T1j scRGB against HDR10" + size + ": " + std::to_string(unlike) + " pixels more than 1 / 255 apart", unlike * 100 <= judged);
      }
      const FrameResult nvidia = frame({});
      bar("T1j back at NVIDIA, " + where + ": " + std::to_string(opacity_unlike(nvidia)) + " pixels wrong", nvidia.sent && opacity_unlike(nvidia) == 0);
    }
    api::Uninstall();
    install();
    runtime.back_buffer = back_buffer.Get();
    bar("T1j its log lines, one a choice", lines_with("matched to the shown picture") == 1 && lines_with("as its draws left it") == 1);
    store::shared.data->resource_infos.erase(reinterpret_cast<uint64_t>(game_picture.Get()));

    if (height == 2160u) {
      // Open when it all goes: Uninstall gives the game's state back, a lost device's context is never called.
      const auto open = [&] {
        api::Update({.multiplier = 2, .hud_layer = true});
        bind_target(picture_view.Get(), nullptr);
        api::KeepFrame(context, nullptr, {.width = width, .height = height});
        api::KeepOutput(context, picture.Get());
        bind_blend(ALPHA);
        return fg::hud_picture.load() != nullptr && !own_state_bound();
      };
      const bool open_first = open();
      api::Uninstall();
      bar("T1f Uninstall: the game's own state, no event left", open_first && own_state_bound() && fg::hud_picture.load() == nullptr
                                                                    && event_lists[addon_event::bind_pipeline].empty()
                                                                    && event_lists[addon_event::bind_render_targets_and_depth_stencil].empty());
      bar("T1f its reference counts as before", references() == references_before);
      install();
      const bool open_again = open();
      api::OnDestroyDevice(device);
      const bool untouched = !own_state_bound();
      bar("T1f the device's end: let go, no call on its context", open_again && untouched && fg::hud_picture.load() == nullptr && fg::state.hud.context == nullptr
                                                                      && !fg::state.hud.game && !fg::state.objects.device);
      api::Uninstall();
      bind_blend(ALPHA);
      bar("T1f and its reference counts", references() == references_before);
    }
  }
  stop = true;
  helper.join();
  context->ClearState();
  store::shared.UnregisterModule();
  bridge.shared = nullptr;
  bridge.options = {};
  for (HANDLE* handle : {&bridge.request, &bridge.done, &bridge.process}) {
    CloseHandle(std::exchange(*handle, nullptr));
  }
  bridge.fence.Reset();
  bridge.device.Reset();
  bridge.fg_frame.Reset();
  bridge.fg_frame_rtv.Reset();
  bridge.fg_hudless.Reset();
  bridge.fg_hudless_rtv.Reset();
  bridge.fg_hud_alpha = {};
  std::printf("HUD LAYER: %d bars failed\n", failures);
  return failures;
}

}  // namespace hud_layer
