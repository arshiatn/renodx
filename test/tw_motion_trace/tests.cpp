// The trace motion bit (dlaa_bridge::RT_SCENE_TRACE_MOTION; the motion design's 3.10, R-1022, R-1814): the real
// anti_aliasing Update / OnSunDraw / WriteTraceMotion and dlaa_bridge TraceScene / TraceBounce / TraceReflections / TraceDi
// over a mock command list and a fake helper thread, at 3840 x 2160, on the GPU.
// 60 frames, each with its own camera (a whole number of pixels in x and y from the last one's, never the same twice in a
// row), so a motion of another frame is told from this frame's by its value. SEQUENCE has their kinds:
//   P a frame with DLSS: the sun light draws (depth and camera), then its trace requests, then the upscaler runs
//   S no trace request, so nothing written (DLSS runs)      T TAA instead of DLSS
//   D no sun light draw: no depth (the upscaler cannot run)  G neither DLSS nor TAA ran (a frame without the tone mapper)
//   C a camera cut (1000 m on along the view)                N the bridge has no motion target
//   A a trace request at the game's AO pass, before the sun light draws: the camera noted by the first moving draw, the game's
//     copy of the depth made; another request after them
//   B as A, the camera not seen yet (no moving draw before)  K as A, without the game's copy of the depth
// The requests of a frame, in turn: the scene; the scene and the bounce; the bounce alone; the reflections and the DI: each
// is asked for its own flags. DLSS's or TAA's run is the host's `applied_frame` set by the test (Apply needs the game's
// tone mapper).
// The bars, written before any data (12-19 23:4x, A, B, K and T5 12-20 04:2x), the design's section 5 T-TRACE:
//   T1 the bit is on <=> this frame's motion against last frame's camera was written before the request: DLSS, a depth (the
//      sun light draws', or before them the kept one with the game's copy made) and a camera by then, a target, the last
//      frame applied (DLSS or TAA ran), no cut.
//   T2 wherever the bit is on, the bridge's motion at the request is this frame's: within 0.05 px of the two cameras' at five
//      pixels.
//   T3 the request's other scene flags are the last scene request's.
//   T4 a host without past_compute_shader (object_motion::KnowsPast false): the bit never on, and nothing written for a request.
//   T5 what is drawn between the AO pass and the first request after the sun light draws is in that request's motion (a
//      patch of moving pixels appears in between), and a third request of the frame writes nothing again. Its CONTROL: the
//      first request's motion does not have the patch, so one write alone would miss it.
//   T6 water drawn over the ground after the frame's last trace request, its depth with it: the late request's motion (WriteLateGuides,
//      TraceLate) is the water's at five pixels, 10 pixels from the ground's, the bit on, and a second late request writes nothing again.
//      Its CONTROL: a late request without WriteLateGuides finds the ground's motion.
// T7 AMD's reflections (anti_aliasing WriteReflectionMotion, ssr_amd.hpp) after each frame's sun light draws: known exactly where an upscaler
//      ran the frame before, and then this frame's at five pixels. CONTROL: its writer alone (WriteMotionOf, the answer before) also says
//      yes after a gap, with a motion that is not this frame's.
// T8 (R-3190; written before its data): a later request writes the motion again exactly where a draw wrote the scene's depth or can have written the
//      objects' motion since the last write, a copy went into that depth, a deferred context drew or its list ran, or the depth texture or the camera
//      is another; at every request, not at the second alone. Kept, it is to the bit what the write would have made. Its planted faults (a second
//      program with changed copies of the two headers, run.ps1) must each change their own rows and no other.
// T9 under Ray Reconstruction a reflections and a late request write no motion and carry no bit (nobody reads it), a bounce request does both.
//      Its CONTROL: the same two requests without Ray Reconstruction write it.
// T10 the view depth's change in the motion's z (RT_SCENE_MOTION_DEPTH, R-2381), a set asked for with it (PrepareOptions::motion_depth):
//      with nothing drawn that moves the bit is on and z is last frame's w less this one's at five pixels; in-draw targets of four
//      channels: on, z the patch's own inside it and the camera's round it; in-draw targets of two channels (the frame rays are turned
//      on in): the motion's bit alone; a camera cut: neither; once water was drawn into the depth, the reflections' request writes the
//      water's z, and its motion with it; a set without it: the motion's bit alone. x and y as ever each time.
//      CONTROL: the frame of two channels holds no such z in the patch, so its bit would be wrong.
//      A motion that is kept (T8) keeps its bit.
// T11 no room for in-draw targets of four channels (object_motion.hpp MakeMotionTargets, both pairs; the first or the second pair's refused):
//      both pairs in two channels and four never asked for again; the patch's own motion in x and y, the camera's round it, the motion's
//      bit alone. CONTROL: none refused, four channels and both bits. Planted fault: run.ps1's third program, whose object_motion.hpp has
//      no way back to two: T11 fails there and nothing else.
// CONTROLS, other rules on the same requests, each must give the bit to a motion that is not this frame's:
//   C1 the bit always on: wrong under TAA, without a depth and without a target, each.
//   C2 "WriteMotion wrote this frame" alone: wrong on the frame after a gap (its motion is 0), and nowhere else.
#include <windows.h>

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(PLANTED)
static int planted = 0;
static bool Planted(int fault) { return planted == fault; }
#endif

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Trace motion bit test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

namespace {

using Microsoft::WRL::ComPtr;
namespace aa = twattila::anti_aliasing;
namespace bridge_ns = twattila::dlaa_bridge;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr std::string_view SEQUENCE = "PPPSPPTTPPDPPGPPCPPAPBNPKSSPTAPDDPGAPCPPAPSGPTADTPPGAPBCNTKP";
static_assert(SEQUENCE.size() == 60);
constexpr uint32_t SCENE_FLAGS = bridge_ns::RT_SCENE_AO_HALF | bridge_ns::RT_SCENE_LIGHT_BITS;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// One trace request as the helper saw it.
struct Asked {
  size_t index;  // of its frame in SEQUENCE
  char kind;
  bool early;         // before the frame's sun light draws
  bool after_gap;     // neither DLSS nor TAA ran the frame before
  bool expected;      // T1
  bool bit;
  bool written;       // the host wrote the motion this frame (C2's rule)
  bool right;         // the bridge's motion is this frame's (T2)
  uint32_t others;    // the other scene flags
  uint32_t scene_flags;  // what the last scene request sent
};

ComPtr<ID3D11Texture2D> MakeTexture(DXGI_FORMAT format, UINT bind) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
  return texture;
}

// The bridge's motion at one pixel within 0.05 px of `expected`.
bool TexelIs(ID3D11Texture2D* motion, ID3D11Texture2D* texel, const std::array<UINT, 2>& pixel, const std::array<float, 2>& expected) {
  const D3D11_BOX box = {.left = pixel[0], .top = pixel[1], .front = 0, .right = pixel[0] + 1, .bottom = pixel[1] + 1, .back = 1};
  context->CopySubresourceRegion(texel, 0, 0, 0, 0, motion, 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(texel, 0, D3D11_MAP_READ, 0, &mapped))) return false;
  const auto* halves = static_cast<const DirectX::PackedVector::HALF*>(mapped.pData);
  const std::array<float, 2> found = {DirectX::PackedVector::XMConvertHalfToFloat(halves[0]),
                                      DirectX::PackedVector::XMConvertHalfToFloat(halves[1])};
  context->Unmap(texel, 0);
  return std::abs(found[0] - expected[0]) <= 0.05f && std::abs(found[1] - expected[1]) <= 0.05f;
}

// The same at five pixels.
bool MotionIs(ID3D11Texture2D* motion, ID3D11Texture2D* texel, const std::array<float, 2>& expected) {
  constexpr std::array<std::array<UINT, 2>, 5> PIXELS = {{{0, 0}, {W - 1, H - 1}, {W / 2, H / 2}, {1234, 567}, {3001, 1999}}};
  return std::ranges::all_of(PIXELS, [&](const auto& pixel) { return TexelIs(motion, texel, pixel, expected); });
}

}  // namespace

int main() {
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock::Device mock_device;
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = W;
  mock_device.back_buffer.texture.height = H;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;

  // The main view's camera buffer (the sun draws' b0), their depth-stencil buffer, the bridge's motion and its reader.
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 16 * 36, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> camera;
  device->CreateBuffer(&camera_desc, nullptr, camera.GetAddressOf());
  const ComPtr<ID3D11Texture2D> depth = MakeTexture(DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Texture2D> depth_copy = MakeTexture(DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Texture2D> motion = MakeTexture(DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Texture2D> traced = MakeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const D3D11_TEXTURE2D_DESC texel_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> texel;
  device->CreateTexture2D(&texel_desc, nullptr, texel.GetAddressOf());
  // The depth as the sun light draws have it: read-only, beside its shader view as the G-buffer's channel 4.
  D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  ComPtr<ID3D11DepthStencilView> clear_dsv;
  const HRESULT clear_made = device->CreateDepthStencilView(depth.Get(), &dsv_desc, clear_dsv.GetAddressOf());
  dsv_desc.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
  const D3D11_SHADER_RESOURCE_VIEW_DESC depth_view_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
                                                           .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                           .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> depth_view;
  const HRESULT view_made = device->CreateShaderResourceView(depth.Get(), &depth_view_desc, depth_view.GetAddressOf());
  ComPtr<ID3D11DepthStencilView> dsv;
  ComPtr<ID3D11UnorderedAccessView> motion_uav;
  ComPtr<ID3D11Device5> device5;
  auto& bridge = bridge_ns::bridge;
  if (!camera || !depth || !depth_copy || !motion || !traced || !texel || FAILED(clear_made) || FAILED(view_made) || FAILED(device->CreateDepthStencilView(depth.Get(), &dsv_desc, dsv.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(motion.Get(), nullptr, motion_uav.GetAddressOf())) || FAILED(device.As(&device5))
      || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf())))) {
    std::printf("FAIL setup: the test's objects\n");
    return 1;
  }
  context->ClearDepthStencilView(clear_dsv.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);

  // The bridge and a helper that answers each request at once (tw_trace_guides' R1).
  static bridge_ns::Shared shared = {};
  shared.ready = 1;
  bridge.width = W;
  bridge.height = H;
  bridge.input_width = W;
  bridge.input_height = H;
  bridge.ray_tracing = true;
  bridge.rt_bounce.texture = traced;
  bridge.rt_reflection.texture = traced;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge_ns::before_trace.store(aa::internal::WriteTraceMotion);
  twattila::object_motion::internal::draws_watched.store(true);  // as Install: this test hands OnAnyDraw its draws
  aa::depth_change_shader = __aa_dlaa_prepare_depth;
  std::atomic<bool> stop = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      shared.evaluated = 1;
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });

  auto& runtime = aa::internal::runtime;
  static const twattila::light_bounce::SunDraw SUN = {.gbuffer_slot = 0, .camera_slot = 0};
  aa::internal::Camera main_camera = {.valid = true};
  for (size_t index = 0; index < 4; ++index) {
    main_camera.view_projection[index * 5] = 1.f;
    main_camera.inverse_view_projection[index * 5] = 1.f;
    main_camera.projection[index * 5] = 1.f;
    main_camera.inverse_projection[index * 5] = 1.f;
  }

  const auto sun_draw = [&] {
    context->OMSetRenderTargets(0, nullptr, dsv.Get());
    const std::array<ID3D11ShaderResourceView*, 4> views = {nullptr, nullptr, nullptr, depth_view.Get()};
    context->PSSetShaderResources(0, 4, views.data());
    context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
    aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    constexpr std::array<ID3D11ShaderResourceView*, 4> NONE = {};
    context->PSSetShaderResources(0, 4, NONE.data());
    context->OMSetRenderTargets(0, nullptr, nullptr);
  };
  // The game's copy of its depth for the AO pass.
  const auto copy_depth = [&] {
    aa::internal::OnCopyResource(&commands, {reinterpret_cast<uint64_t>(depth.Get())}, {reinterpret_cast<uint64_t>(depth_copy.Get())});
    context->CopyResource(depth_copy.Get(), depth.Get());
  };
  // The present before a frame, and its camera's upload. Update lets the shared set go under TAA (no ray tracing without
  // DLSS's): it is looked away from meanwhile.
  const auto present = [&](aa::Method method) {
    bridge.shared = nullptr;
    aa::Update(&swapchain, {.method = method});
    bridge.shared = &shared;
    const std::unique_lock lock(runtime.mutex);
    runtime.uploads.clear();
    runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
    return aa::internal::PrepareDevice(device.Get()) && aa::internal::PrepareSize(device.Get(), W, H, method);
  };
  // The camera a step of (x, y) pixels on from `place`. Clip space is the world's, moved: a point's motion is the camera's
  // step back, whatever its depth.
  const auto move_camera = [&](std::array<int, 2>* place, const std::array<int, 2>& step) {
    *place = {(*place)[0] + step[0], (*place)[1] + step[1]};
    main_camera.view_projection[3] = 2.f * static_cast<float>((*place)[0]) / static_cast<float>(W);
    main_camera.view_projection[7] = 2.f * static_cast<float>((*place)[1]) / static_cast<float>(H);
    main_camera.inverse_view_projection[3] = -main_camera.view_projection[3];
    main_camera.inverse_view_projection[7] = -main_camera.view_projection[7];
    return std::array<float, 2>{static_cast<float>(-step[0]), static_cast<float>(step[1])};
  };

  std::array<int, 3> reflections = {};  // T7's frames: known, not known, not known where WriteMotionOf says yes with another motion
  const auto run = [&](bool knows_past) {
    twattila::object_motion::internal::by_past.store(knows_past);
    std::vector<Asked> all;
    bool applied_before = false;
    std::array<int, 2> place = {};  // the camera's, in pixels
    uint32_t scene_flags = shared.rt_scene_flags & ~bridge_ns::RT_SCENE_TRACE_MOTION;
    // A frame no upscaler runs in first: the second run comes right after T6, whose last frame one ran in.
    CHECK("setup", present(aa::Method::DLAA));
    for (size_t index = 0; index < SEQUENCE.size(); ++index) {
      const char kind = SEQUENCE[index];
      const int number = static_cast<int>(index);
      const std::array<int, 2> step = {3 + ((number * 7) % 23), -(2 + ((number * 5) % 17))};
      const std::array<float, 2> expected_motion = move_camera(&place, step);
      if (kind == 'C') {
        main_camera.position[2] += 1000.f;
        main_camera.view_projection[11] = -main_camera.position[2];
        main_camera.inverse_view_projection[11] = main_camera.position[2];
      }

      const aa::Method method = (kind == 'T' ? aa::Method::TAA : aa::Method::DLAA);
      if (!present(method)) {
        std::printf("FAIL setup: the anti-aliasing's objects\n");
        ++failures;
        break;
      }
      bridge.motion = {.texture = motion, .uav = (kind == 'N' ? nullptr : motion_uav)};

      bool drawn = false;
      const bool at_ao_pass = kind == 'A' || kind == 'B' || kind == 'K';
      const auto ask = [&](bridge_ns::RequestKind request) {
        bool answered = false;
        const auto frame = static_cast<uint32_t>(index);
        switch (request) {
          case bridge_ns::TRACE_SCENE:
            scene_flags = SCENE_FLAGS | ((index & 1) != 0 ? bridge_ns::RT_SCENE_TLAS_FAST_BUILD : 0u);
            answered = bridge_ns::TraceScene(context.Get(), {.frame = frame, .width = W, .height = H, .scene_flags = scene_flags});
            break;
          case bridge_ns::TRACE_BOUNCE: answered = bridge_ns::TraceBounce(context.Get(), {.frame = frame, .width = W, .height = H}); break;
          case bridge_ns::TRACE_REFLECTIONS: answered = bridge_ns::TraceReflections(context.Get(), {.frame = frame, .width = W, .height = H}); break;
          default: answered = bridge_ns::TraceDi(context.Get(), {.frame = frame, .width = W, .height = H}); break;
        }
        CHECK("setup", answered);
        all.push_back({
            .index = index,
            .kind = kind,
            .early = !drawn && at_ao_pass,
            .after_gap = !applied_before,
            .expected = knows_past && method == aa::Method::DLAA && (drawn || kind == 'A') && kind != 'N' && kind != 'C' && applied_before,
            .bit = (shared.rt_scene_flags & bridge_ns::RT_SCENE_TRACE_MOTION) != 0,
            .written = runtime.objects.trace_motion_frame == runtime.frame,
            .right = MotionIs(motion.Get(), texel.Get(), expected_motion),
            .others = shared.rt_scene_flags & ~bridge_ns::RT_SCENE_TRACE_MOTION,
            .scene_flags = scene_flags | bridge_ns::RT_SCENE_JITTER,  // every scene request carries its frame's jitter
        });
      };

      if (kind == 'A' || kind == 'K') aa::NoteMainCamera(camera.Get());
      if (kind == 'A' || kind == 'B') copy_depth();
      if (at_ao_pass) ask(bridge_ns::TRACE_SCENE);
      if (kind != 'D') {
        sun_draw();
        drawn = true;
      }
      if (drawn && kind != 'N') {
        const bool known = aa::WriteReflectionMotion(context.Get(), depth_view.Get(), motion_uav.Get());
        CHECK("T7", known == (method == aa::Method::DLAA && applied_before));
        CHECK("T7", !known || MotionIs(motion.Get(), texel.Get(), expected_motion));
        ++reflections[known ? 0 : 1];
        if (!known) {
          const std::unique_lock lock(runtime.mutex);
          const bool written = aa::internal::WriteMotionOf(context.Get(), depth_view.Get(), motion_uav.Get());
          reflections[2] += (written && !MotionIs(motion.Get(), texel.Get(), expected_motion)) ? 1 : 0;
        }
      }
      if (kind == 'C') CHECK("setup", twattila::camera_cut::frame_cut.load());
      if (kind != 'C') CHECK("setup", !twattila::camera_cut::frame_cut.load());
      if (kind != 'S') {
        constexpr std::array<std::array<bridge_ns::RequestKind, 2>, 4> REQUESTS = {{
            {bridge_ns::TRACE_SCENE, bridge_ns::REQUEST_KINDS},
            {bridge_ns::TRACE_SCENE, bridge_ns::TRACE_BOUNCE},
            {bridge_ns::TRACE_BOUNCE, bridge_ns::REQUEST_KINDS},
            {bridge_ns::TRACE_REFLECTIONS, bridge_ns::TRACE_DI},
        }};
        for (const auto request : REQUESTS[index % 4]) {
          if (request != bridge_ns::REQUEST_KINDS) ask(request);
        }
      }
      // DLSS or TAA at the tone mapper: not without this frame's depth and camera, nor in a gap.
      applied_before = kind != 'D' && kind != 'G';
      if (applied_before) {
        const std::unique_lock lock(runtime.mutex);
        runtime.applied_frame = runtime.frame;
      }
    }
    return all;
  };

  const std::vector<Asked> known = run(true);
  size_t on = 0;
  std::map<char, int> always_wrong;
  int written_wrong_after_gap = 0;
  int written_wrong_elsewhere = 0;
  std::map<char, std::array<int, 2>> early;  // of the requests before the sun light draws: the bit off, on
  for (const Asked& asked : known) {
    if (asked.bit != asked.expected || (asked.bit && !asked.right) || asked.others != asked.scene_flags) {
      std::printf("  frame %zu (%c%s): bit %d, expected %d, its motion %s, other flags 0x%X of 0x%X\n", asked.index, asked.kind,
                  asked.early ? ", before the sun" : "", asked.bit ? 1 : 0, asked.expected ? 1 : 0, asked.right ? "this frame's" : "NOT this frame's",
                  asked.others, asked.scene_flags);
    }
    CHECK("T1", asked.bit == asked.expected);
    CHECK("T2", !asked.bit || asked.right);
    CHECK("T3", asked.others == asked.scene_flags);
    on += (asked.bit ? 1 : 0);
    if (!asked.right) ++always_wrong[asked.kind];
    if (asked.written && !asked.right) ++(asked.after_gap ? written_wrong_after_gap : written_wrong_elsewhere);
    if (asked.early) ++early[asked.kind][asked.bit ? 1 : 0];
  }
  std::printf("T1-T3: %zu requests over %zu frames, the bit on in %zu\n", known.size(), SEQUENCE.size(), on);
  CHECK("T1", on > 0 && on < known.size());
  std::printf("before the sun light draws: A on %d, off %d (after a gap); B, its camera not seen yet, on %d, off %d; K, no copy of the depth, on %d, off %d\n",
              early['A'][1], early['A'][0], early['B'][1], early['B'][0], early['K'][1], early['K'][0]);
  CHECK("T1", early['A'][1] > 0 && early['B'][0] > 0 && early['B'][1] == 0 && early['K'][0] > 0 && early['K'][1] == 0);
  std::printf("T7 AMD's reflections: the motion known in %d frames, not known in %d; CONTROL, the writer's own answer: wrong in %d of those (must be above 0)\n",
              reflections[0], reflections[1], reflections[2]);
  CHECK("T7", reflections[0] > 0 && reflections[2] > 0);
  std::printf("CONTROL C1 always on, requests with another motion: TAA %d, no depth %d, no target %d (each must be above 0)\n",
              always_wrong['T'], always_wrong['D'], always_wrong['N']);
  CHECK("C1", always_wrong['T'] > 0 && always_wrong['D'] > 0 && always_wrong['N'] > 0);
  std::printf("CONTROL C2 written alone, requests with another motion: after a gap %d (must be above 0), elsewhere %d (must be 0)\n",
              written_wrong_after_gap, written_wrong_elsewhere);
  CHECK("C2", written_wrong_after_gap > 0 && written_wrong_elsewhere == 0);

  // T5: a P frame, then one with a patch of moving pixels drawn after its AO pass: this test's own textures as the in-draw
  // motion's (object_motion.hpp Target), empty at the AO pass.
  {
    twattila::object_motion::internal::by_past.store(true);
    constexpr std::array<UINT, 2> INSIDE = {1000, 700};
    constexpr std::array<UINT, 2> OUTSIDE = {100, 100};
    constexpr std::array<float, 2> OBJECT = {5.f, -7.f};
    std::array<int, 2> place = {};
    const auto frame = [&](const std::array<int, 2>& step) {
      const std::array<float, 2> expected = move_camera(&place, step);
      CHECK("setup", present(aa::Method::DLAA));
      bridge.motion = {.texture = motion, .uav = motion_uav};
      return expected;
    };
    frame({4, -3});
    sun_draw();
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.applied_frame = runtime.frame;
    }
    const std::array<float, 2> expected = frame({9, -6});
    // The in-draw targets as object_motion.hpp makes them (V27: the motion in 32 bits).
    const ComPtr<ID3D11Texture2D> drawn_motion = MakeTexture(DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const ComPtr<ID3D11Texture2D> drawn_depth = MakeTexture(DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    ComPtr<ID3D11RenderTargetView> motion_target;
    ComPtr<ID3D11RenderTargetView> depth_target;
    auto& object_state = twattila::object_motion::internal::state;
    const std::array<ComPtr<ID3D11ShaderResourceView>, 2> kept_views = {object_state.objects.drawn_motion_srv, object_state.objects.drawn_depth_srv};
    CHECK("setup", drawn_motion && drawn_depth && SUCCEEDED(device->CreateRenderTargetView(drawn_motion.Get(), nullptr, motion_target.GetAddressOf()))
                       && SUCCEEDED(device->CreateRenderTargetView(drawn_depth.Get(), nullptr, depth_target.GetAddressOf()))
                       && SUCCEEDED(device->CreateShaderResourceView(drawn_motion.Get(), nullptr, object_state.objects.drawn_motion_srv.ReleaseAndGetAddressOf()))
                       && SUCCEEDED(device->CreateShaderResourceView(drawn_depth.Get(), nullptr, object_state.objects.drawn_depth_srv.ReleaseAndGetAddressOf())));
    constexpr std::array<float, 4> NOTHING = {};
    context->ClearRenderTargetView(motion_target.Get(), NOTHING.data());
    context->ClearRenderTargetView(depth_target.Get(), NOTHING.data());
    object_state.objects.motion_frame = runtime.frame;
    const auto is = [&](const std::array<UINT, 2>& pixel, const std::array<float, 2>& value) {
      return TexelIs(motion.Get(), texel.Get(), pixel, value);
    };
    const auto bit = [&] { return (shared.rt_scene_flags & bridge_ns::RT_SCENE_TRACE_MOTION) != 0; };

    aa::NoteMainCamera(camera.Get());
    copy_depth();
    CHECK("T5", bridge_ns::TraceScene(context.Get(), {.width = W, .height = H, .scene_flags = SCENE_FLAGS}) && bit());
    const bool first_without = is(INSIDE, expected) && is(OUTSIDE, expected);
    std::printf("T5 at the AO pass: the camera's motion at both pixels %d; CONTROL: the patch is not in it, so one write alone misses it\n", first_without ? 1 : 0);
    CHECK("T5", first_without && !is(INSIDE, OBJECT));
    // Drawn after it: the patch, its depth the scene's.
    const std::vector<std::array<float, 2>> patch(64 * 64, OBJECT);
    const std::vector<float> patch_depth(64 * 64, 0.5f);
    const D3D11_BOX box = {.left = INSIDE[0] - 32, .top = INSIDE[1] - 32, .front = 0, .right = INSIDE[0] + 32, .bottom = INSIDE[1] + 32, .back = 1};
    context->UpdateSubresource(drawn_motion.Get(), 0, &box, patch.data(), 64 * 8, 0);
    context->UpdateSubresource(drawn_depth.Get(), 0, &box, patch_depth.data(), 64 * 4, 0);
    context->OMSetRenderTargets(0, nullptr, clear_dsv.Get());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> patch_draw = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
    twattila::object_motion::internal::OnAnyDraw(patch_draw);
    sun_draw();
    CHECK("T5", bridge_ns::TraceBounce(context.Get(), {.width = W, .height = H}) && bit());
    const bool second = is(INSIDE, OBJECT) && is(OUTSIDE, expected);
    constexpr std::array<float, 4> MARK = {99.f, 99.f, 0.f, 0.f};
    context->ClearUnorderedAccessViewFloat(motion_uav.Get(), MARK.data());
    CHECK("T5", bridge_ns::TraceReflections(context.Get(), {.width = W, .height = H}) && bit());
    const bool once = is(INSIDE, {99.f, 99.f}) && is(OUTSIDE, {99.f, 99.f});
    std::printf("T5 after the sun light draws: the patch's own motion and the camera's round it %d; a third request writes nothing again %d\n",
                second ? 1 : 0, once ? 1 : 0);
    CHECK("T5", second && once);
    object_state.objects.drawn_motion_srv = kept_views[0];
    object_state.objects.drawn_depth_srv = kept_views[1];
    object_state.objects.motion_frame = UINT64_MAX;
    const std::unique_lock lock(runtime.mutex);
    runtime.applied_frame = runtime.frame;
  }

  // T6: the picture shifts by its depth here (x += shear x depth), so that the ground's motion and the water's differ.
  {
    constexpr float GROUND = 0.5f;
    constexpr float WATER = 0.25f;
    constexpr float SHIFT = 40.f;  // pixels a unit of depth between the two frames
    const aa::internal::Camera kept_camera = main_camera;
    std::array<int, 2> place = {};
    const auto frame = [&](const std::array<int, 2>& step, float shift) {
      const std::array<float, 2> moved = move_camera(&place, step);
      const float shear = 2.f * shift / static_cast<float>(W);
      main_camera.view_projection[2] = shear;
      main_camera.view_projection[3] -= shear * main_camera.position[2];  // the depth is the way from the camera's place
      main_camera.inverse_view_projection[2] = -shear;
      CHECK("setup", present(aa::Method::DLAA));
      bridge.motion = {.texture = motion, .uav = motion_uav};
      sun_draw();
      return moved;
    };
    frame({4, -3}, 0.f);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.applied_frame = runtime.frame;
    }
    const std::array<float, 2> moved = frame({9, -6}, SHIFT);
    const auto motion_of = [&](float at_depth) {
      return MotionIs(motion.Get(), texel.Get(), {moved[0] - (SHIFT * at_depth), moved[1]});
    };
    const auto late = [&] {
      return bridge_ns::TraceLate(context.Get(), {.size = {W, H}}) && (shared.rt_scene_flags & bridge_ns::RT_SCENE_TRACE_MOTION) != 0;
    };
    bridge.rt_late_tint.texture = traced;
    const bool ground = bridge_ns::TraceScene(context.Get(), {.width = W, .height = H, .scene_flags = SCENE_FLAGS}) && motion_of(GROUND);
    context->ClearDepthStencilView(clear_dsv.Get(), D3D11_CLEAR_DEPTH, WATER, 0);
    const bool missed = late() && motion_of(GROUND);
    aa::WriteLateGuides(context.Get(), false);
    const bool water = late() && motion_of(WATER);
    constexpr std::array<float, 4> MARK = {99.f, 99.f, 0.f, 0.f};
    context->ClearUnorderedAccessViewFloat(motion_uav.Get(), MARK.data());
    const bool once = late() && MotionIs(motion.Get(), texel.Get(), {99.f, 99.f});
    std::printf("T6 late light: the ground's motion at the trace %d; CONTROL: a late request alone finds the ground's %d; after WriteLateGuides the water's "
                "%d; a second one writes nothing again %d\n",
                ground ? 1 : 0, missed ? 1 : 0, water ? 1 : 0, once ? 1 : 0);
    CHECK("T6", ground && missed && water && once);
    bridge.rt_late_tint.texture.Reset();
    context->ClearDepthStencilView(clear_dsv.Get(), D3D11_CLEAR_DEPTH, GROUND, 0);
    main_camera = kept_camera;
    const std::unique_lock lock(runtime.mutex);
    runtime.applied_frame = runtime.frame;
  }

  // T8: a request's motion is written again only where something was drawn since the last write (R-3190).
  {
    auto& undrawn_depth = twattila::object_motion::internal::undrawn_depth;
    auto& draws_watched = twattila::object_motion::internal::draws_watched;
    auto& moving_shaders = twattila::object_motion::internal::state.shaders.shaders;
    const std::array<twattila::object_motion::MotionShader, 1> moving = {};  // the hash 0, which the mock's draws have
    const auto depth_state = [&](BOOL enabled, D3D11_DEPTH_WRITE_MASK mask) {
      const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = enabled, .DepthWriteMask = mask, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
      ComPtr<ID3D11DepthStencilState> state;
      device->CreateDepthStencilState(&desc, state.GetAddressOf());
      return state;
    };
    const ComPtr<ID3D11DepthStencilState> writes = depth_state(TRUE, D3D11_DEPTH_WRITE_MASK_ALL);
    const ComPtr<ID3D11DepthStencilState> tests_alone = depth_state(TRUE, D3D11_DEPTH_WRITE_MASK_ZERO);
    const ComPtr<ID3D11DepthStencilState> off = depth_state(FALSE, D3D11_DEPTH_WRITE_MASK_ALL);
    const ComPtr<ID3D11Texture2D> other_depth = MakeTexture(DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    const D3D11_DEPTH_STENCIL_VIEW_DESC other_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    ComPtr<ID3D11DepthStencilView> other_dsv;
    ComPtr<ID3D11DeviceContext> deferred_context;
    const D3D11_TEXTURE2D_DESC staging_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16_FLOAT,
                                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> staging;
    if (!writes || !tests_alone || !off || !other_depth || FAILED(device->CreateDepthStencilView(other_depth.Get(), &other_desc, other_dsv.GetAddressOf()))
        || FAILED(device->CreateDeferredContext(0, deferred_context.GetAddressOf())) || FAILED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))) {
      std::printf("FAIL setup: T8's objects\n");
      ++failures;
    } else {
      context->ClearDepthStencilView(other_dsv.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);
      mock::CommandList deferred_commands;
      deferred_commands.owner = &mock_device;
      deferred_commands.native = deferred_context;
      const auto draw = [&](mock::CommandList* list, ID3D11DepthStencilView* view, ID3D11DepthStencilState* state) {
        list->native->OMSetRenderTargets(0, nullptr, view);
        list->native->OMSetDepthStencilState(state, 0);
        renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
            .cmd_list = list, .arguments = {.vertex_count = 3, .instance_count = 1}};
        twattila::object_motion::internal::OnAnyDraw(command);
        list->native->OMSetDepthStencilState(nullptr, 0);
        list->native->OMSetRenderTargets(0, nullptr, nullptr);
      };
      const auto pixels = [&] {
        std::vector<uint8_t> bytes(size_t{W} * H * 4);
        context->CopyResource(staging.Get(), motion.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return std::vector<uint8_t>{};
        for (size_t y = 0; y < H; ++y) {
          std::memcpy(bytes.data() + (y * W * 4), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), size_t{W} * 4);
        }
        context->Unmap(staging.Get(), 0);
        return bytes;
      };
      std::array<int, 2> place = {};
      const auto frame = [&](const std::array<int, 2>& step) {
        const std::array<float, 2> expected = move_camera(&place, step);
        CHECK("setup", present(aa::Method::DLAA));
        bridge.motion = {.texture = motion, .uav = motion_uav};
        return expected;
      };
      const auto applied = [&] {
        const std::unique_lock lock(runtime.mutex);
        runtime.applied_frame = runtime.frame;
      };
      constexpr std::array<float, 2> MARK = {99.f, 99.f};
      const auto mark = [&] {
        constexpr std::array<float, 4> VALUE = {MARK[0], MARK[1], 0.f, 0.f};
        context->ClearUnorderedAccessViewFloat(motion_uav.Get(), VALUE.data());
      };
      // 'k' the next request keeps the marked motion, 'w' it writes `expected`, '?' neither. The bit is on either way.
      const auto asked = [&](const std::array<float, 2>& expected) {
        mark();
        const bool bit = bridge_ns::TraceBounce(context.Get(), {.width = W, .height = H}) && (shared.rt_scene_flags & bridge_ns::RT_SCENE_TRACE_MOTION) != 0;
        if (bit && MotionIs(motion.Get(), texel.Get(), MARK)) return 'k';
        return (bit && MotionIs(motion.Get(), texel.Get(), expected)) ? 'w' : '?';
      };
      // The rows' answers, a letter each, and whether the first request's motion is the one a write after the sun light draws makes.
      const auto rows = [&](bool* same) {
        std::string found;
        frame({4, -3});
        sun_draw();
        applied();
        const std::array<float, 2> expected = frame({9, -6});
        aa::NoteMainCamera(camera.Get());
        copy_depth();
        CHECK("setup", bridge_ns::TraceScene(context.Get(), {.width = W, .height = H, .scene_flags = SCENE_FLAGS}));
        const std::vector<uint8_t> first = pixels();
        sun_draw();
        found += asked(expected);  // 1 nothing drawn since the request at the AO pass
        undrawn_depth.store(nullptr);
        found += asked(expected);  // 2 the write today's code makes there
        const std::vector<uint8_t> second = pixels();
        *same = !first.empty() && first == second;
        draw(&commands, nullptr, writes.Get());
        draw(&commands, other_dsv.Get(), writes.Get());
        found += asked(expected);  // 3 draws without a depth and into another one
        draw(&commands, clear_dsv.Get(), tests_alone.Get());
        draw(&commands, clear_dsv.Get(), off.Get());
        found += asked(expected);  // 4 draws over the scene's depth that do not write it
        draw(&commands, clear_dsv.Get(), writes.Get());
        found += asked(expected);  // 5 one that does (the ocean)
        found += asked(expected);  // 6 nothing since that write
        draw(&commands, clear_dsv.Get(), nullptr);
        found += asked(expected);  // 7 written at every later request: a second one that writes, by D3D11's default state
        moving_shaders = moving;
        draw(&commands, clear_dsv.Get(), tests_alone.Get());
        moving_shaders = {};
        found += asked(expected);  // 8 a moving draw that does not write the depth
        aa::internal::OnCopyResource(&commands, {reinterpret_cast<uint64_t>(other_depth.Get())}, {reinterpret_cast<uint64_t>(depth.Get())});
        found += asked(expected);  // 9 a copy into it
        draw(&deferred_commands, nullptr, nullptr);
        found += asked(expected);  // 10 a draw on a deferred context
        twattila::object_motion::internal::OnExecuteList(&commands, &deferred_commands);
        found += asked(expected);  // 11 a list executed
        draws_watched.store(false);
        undrawn_depth.store(nullptr);
        found += asked(expected);
        found += asked(expected);  // 12, 13 no draw seen by the add-on: always written
        draws_watched.store(true);
        found += asked(expected);  // 14 written once more, watched from here
        const ComPtr<ID3D11Texture2D> scene_depth = runtime.scene_depth;
        runtime.scene_depth = other_depth;
        found += asked(expected);  // 15 another depth texture
        runtime.scene_depth = scene_depth;
        found += asked(expected);  // 16 and back
        applied();
        // The camera of the sun light draws is another than the one noted at the AO pass.
        frame({5, -8});
        aa::NoteMainCamera(camera.Get());
        copy_depth();
        CHECK("setup", bridge_ns::TraceScene(context.Get(), {.width = W, .height = H, .scene_flags = SCENE_FLAGS}));
        move_camera(&place, {2, -4});
        {
          const std::unique_lock lock(runtime.mutex);
          runtime.uploads.front().camera = main_camera;
        }
        sun_draw();
        found += asked({-7.f, -12.f});  // 17 this camera's, both steps
        applied();
        return found;
      };
      constexpr std::string_view RIGHT = "kwkkwkwwwwwwwwwww";
      bool same = false;
      const std::string found = rows(&same);
      std::printf("T8 kept (k) or written again (w): %s, must be %s; the first request's motion is the later write's to the bit %d\n", found.c_str(),
                  std::string(RIGHT).c_str(), same ? 1 : 0);
      CHECK("T8", found == RIGHT && same);
#if defined(PLANTED)
      // Fault, the rows (from 1) it must change; no other.
      const std::array<std::pair<int, std::vector<size_t>>, 3> FAULTS = {{
          {1, {17}},                              // the cameras not compared
          {2, {2, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}},  // the draws' answer not asked for
          {3, {4}},                               // every draw over the depth counts
      }};
      for (const auto& [fault, changes] : FAULTS) {
        planted = fault;
        const std::string wrong = rows(&same);
        planted = 0;
        bool caught = wrong.size() == RIGHT.size();
        for (size_t row = 0; caught && row < RIGHT.size(); ++row) {
          caught = (wrong[row] != RIGHT[row]) == (std::ranges::find(changes, row + 1) != changes.end());
        }
        std::printf("CONTROL T8 fault %d: %s, %s\n", fault, wrong.c_str(), caught ? "fails as it must" : "NOT CAUGHT");
        CHECK("T8", caught);
      }
#endif
      // T9: a draw into the depth before each request, so that one that writes at all writes here.
      bridge.rt_late_tint.texture = traced;
      const std::array<float, 2> expected = frame({6, 3});
      sun_draw();
      const auto written = [&](bool reconstructing, bool late) {
        bridge.reconstructing = reconstructing;
        draw(&commands, clear_dsv.Get(), writes.Get());
        mark();
        const bool answered = late ? bridge_ns::TraceLate(context.Get(), {.size = {W, H}}) : bridge_ns::TraceReflections(context.Get(), {.width = W, .height = H});
        bridge.reconstructing = false;
        const bool bit = (shared.rt_scene_flags & bridge_ns::RT_SCENE_TRACE_MOTION) != 0;
        if (answered && bit && MotionIs(motion.Get(), texel.Get(), expected)) return 'w';
        return (answered && !bit && MotionIs(motion.Get(), texel.Get(), MARK)) ? '-' : '?';
      };
      const std::string reconstructed = {written(true, false), written(true, true)};
      bridge.reconstructing = true;
      draw(&commands, clear_dsv.Get(), writes.Get());
      const char bounce = asked(expected);
      bridge.reconstructing = false;
      const std::string control = {written(false, false), written(false, true)};
      std::printf("T9 Ray Reconstruction, reflections and late: %s (must be --), bounce %c (w); CONTROL without it: %s (ww)\n", reconstructed.c_str(), bounce,
                  control.c_str());
      CHECK("T9", reconstructed == "--" && bounce == 'w' && control == "ww");
      applied();
      bridge.rt_late_tint.texture.Reset();
    }
  }

  // T10: clip space is the world's times a number of the frame's (every w is it), so all else is as before.
  {
    twattila::object_motion::internal::by_past.store(true);
    constexpr std::array<UINT, 2> INSIDE = {1000, 700};
    constexpr std::array<UINT, 2> OUTSIDE = {100, 100};
    constexpr std::array<float, 4> OBJECT = {5.f, -7.f, 0.75f, 0.f};
    const aa::internal::Camera kept_camera = main_camera;
    const ComPtr<ID3D11Texture2D> motion4 = MakeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    ComPtr<ID3D11UnorderedAccessView> motion4_uav;
    CHECK("setup", motion4 && SUCCEEDED(device->CreateUnorderedAccessView(motion4.Get(), nullptr, motion4_uav.GetAddressOf())));
    D3D11_TEXTURE2D_DESC texel4_desc = texel_desc;
    texel4_desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    ComPtr<ID3D11Texture2D> texel4;
    device->CreateTexture2D(&texel4_desc, nullptr, texel4.GetAddressOf());
    std::array<int, 2> place = {};
    float last_w = 1.f;
    float further = 0.f;  // the camera's own change of the view depth
    const auto ask = [&] { return bridge_ns::TraceScene(context.Get(), {.width = W, .height = H, .scene_flags = SCENE_FLAGS}); };
    // A frame whose every w is `w` (and `deeper` more a unit of depth), its sun light drawn; `early`: behind a trace at the game's AO pass.
    const auto frame = [&](const std::array<int, 2>& step, float w, float deeper = 0.f, bool early = false) {
      main_camera = kept_camera;
      const std::array<float, 2> moved = move_camera(&place, step);
      for (float& value : main_camera.view_projection) value *= w;
      for (float& value : main_camera.inverse_view_projection) value /= w;
      main_camera.view_projection[14] = deeper;
      main_camera.view_projection[15] -= deeper * main_camera.position[2];
      further = last_w - w;
      last_w = w;
      CHECK("setup", present(aa::Method::DLAA));
      bridge.motion = {.texture = motion4, .uav = motion4_uav};
      bridge.options.motion_depth = true;
      if (early) {
        aa::NoteMainCamera(camera.Get());
        copy_depth();
        CHECK("setup", ask());
      }
      sun_draw();
      return moved;
    };
    const auto applied = [&] {
      const std::unique_lock lock(runtime.mutex);
      runtime.applied_frame = runtime.frame;
    };
    const auto flags = [&] { return shared.rt_scene_flags & (bridge_ns::RT_SCENE_TRACE_MOTION | bridge_ns::RT_SCENE_MOTION_DEPTH); };
    constexpr uint32_t BOTH = bridge_ns::RT_SCENE_TRACE_MOTION | bridge_ns::RT_SCENE_MOTION_DEPTH;
    const auto z_is = [&](const std::array<UINT, 2>& pixel, float value) {
      const D3D11_BOX box = {.left = pixel[0], .top = pixel[1], .front = 0, .right = pixel[0] + 1, .bottom = pixel[1] + 1, .back = 1};
      context->CopySubresourceRegion(texel4.Get(), 0, 0, 0, 0, motion4.Get(), 0, &box);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(context->Map(texel4.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
      const float found = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<const DirectX::PackedVector::HALF*>(mapped.pData)[2]);
      context->Unmap(texel4.Get(), 0);
      return std::abs(found - value) <= 1e-3f;
    };
    const auto camera_everywhere = [&](const std::array<float, 2>& moved) {
      return MotionIs(motion4.Get(), texel4.Get(), moved) && z_is({0, 0}, further) && z_is({W - 1, H - 1}, further) && z_is(INSIDE, further) && z_is(OUTSIDE, further);
    };
    const auto is = [&](const std::array<UINT, 2>& pixel, const std::array<float, 2>& value) { return TexelIs(motion4.Get(), texel4.Get(), pixel, value); };

    frame({4, -3}, 1.f);
    applied();
    const std::array<float, 2> nothing_moves = frame({9, -6}, 1.25f);
    const bool alone = ask() && flags() == BOTH && camera_everywhere(nothing_moves);
    applied();

    auto& object_state = twattila::object_motion::internal::state;
    auto& moving = object_state.objects;
    const ComPtr<ID3D11Texture2D> kept_drawn = moving.drawn_motion;
    const DXGI_FORMAT kept_format = moving.drawn_motion_format;
    const std::array<ComPtr<ID3D11ShaderResourceView>, 2> kept_views = {moving.drawn_motion_srv, moving.drawn_depth_srv};
    const ComPtr<ID3D11Texture2D> drawn_depth = MakeTexture(DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    // A patch that moves, in the in-draw motion's target and `patch_depth`, cleared before.
    const auto draw_patch = [&](ID3D11Texture2D* patch_depth) {
      const size_t channels = (moving.drawn_motion_format == DXGI_FORMAT_R32G32_FLOAT ? 2 : 4);
      std::vector<float> texels;
      for (size_t index = 0; index < 64 * 64; ++index) texels.insert(texels.end(), OBJECT.begin(), OBJECT.begin() + static_cast<ptrdiff_t>(channels));
      const std::vector<float> depths(64 * 64, 0.5f);
      const D3D11_BOX box = {.left = INSIDE[0] - 32, .top = INSIDE[1] - 32, .front = 0, .right = INSIDE[0] + 32, .bottom = INSIDE[1] + 32, .back = 1};
      context->UpdateSubresource(moving.drawn_motion.Get(), 0, &box, texels.data(), static_cast<UINT>(64 * channels * sizeof(float)), 0);
      context->UpdateSubresource(patch_depth, 0, &box, depths.data(), 64 * sizeof(float), 0);
      moving.motion_frame = runtime.frame;
    };
    // The in-draw targets with it, as object_motion.hpp makes them.
    const auto patch = [&](DXGI_FORMAT format) {
      moving.drawn_motion = MakeTexture(format, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
      moving.drawn_motion_format = format;
      ComPtr<ID3D11RenderTargetView> motion_target;
      ComPtr<ID3D11RenderTargetView> depth_target;
      CHECK("setup", moving.drawn_motion && drawn_depth
                         && SUCCEEDED(device->CreateRenderTargetView(moving.drawn_motion.Get(), nullptr, motion_target.GetAddressOf()))
                         && SUCCEEDED(device->CreateRenderTargetView(drawn_depth.Get(), nullptr, depth_target.GetAddressOf()))
                         && SUCCEEDED(device->CreateShaderResourceView(moving.drawn_motion.Get(), nullptr, moving.drawn_motion_srv.ReleaseAndGetAddressOf()))
                         && SUCCEEDED(device->CreateShaderResourceView(drawn_depth.Get(), nullptr, moving.drawn_depth_srv.ReleaseAndGetAddressOf())));
      constexpr std::array<float, 4> NOTHING = {};
      context->ClearRenderTargetView(motion_target.Get(), NOTHING.data());
      context->ClearRenderTargetView(depth_target.Get(), NOTHING.data());
      draw_patch(drawn_depth.Get());
    };
    const std::array<float, 2> round_it = frame({5, 4}, 1.f);
    patch(DXGI_FORMAT_R32G32B32A32_FLOAT);
    const bool four = ask() && flags() == BOTH && is(INSIDE, {OBJECT[0], OBJECT[1]}) && z_is(INSIDE, OBJECT[2]) && is(OUTSIDE, round_it) && z_is(OUTSIDE, further);
    applied();
    const std::array<float, 2> round_two = frame({-6, 5}, 1.25f);
    patch(DXGI_FORMAT_R32G32_FLOAT);
    const bool two = ask() && flags() == bridge_ns::RT_SCENE_TRACE_MOTION && is(INSIDE, {OBJECT[0], OBJECT[1]}) && is(OUTSIDE, round_two);
    const bool two_control = !z_is(INSIDE, OBJECT[2]);
    applied();
    moving.drawn_motion = kept_drawn;
    moving.drawn_motion_format = kept_format;
    moving.drawn_motion_srv = kept_views[0];
    moving.drawn_depth_srv = kept_views[1];
    moving.motion_frame = UINT64_MAX;

    // T11: the targets of object_motion.hpp's own making; `allowed`: how many of four channels there is room for.
    using CreateTexture = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
    static CreateTexture create_texture = nullptr;
    static int room = 0;
    static int asked_for = 0;
    renodx::utils::vtable::Slot<CreateTexture> create_texture_slot = {
        .object = device.Get(), .index = 5, .original = &create_texture,
        .replacement = [](ID3D11Device* of, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) -> HRESULT {
          const bool four_channels = desc->Format == DXGI_FORMAT_R32G32B32A32_FLOAT || desc->Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
          if (four_channels && (desc->BindFlags & D3D11_BIND_RENDER_TARGET) != 0 && ++asked_for > room) return E_OUTOFMEMORY;
          return create_texture(of, desc, data, texture);
        }};
    ComPtr<ID3DBlob> vertex_code;
    ComPtr<ID3D11VertexShader> vertex_shader;
    constexpr std::string_view VERTEX = "float4 main() : SV_Position { return 0.f; }";
    CHECK("setup", SUCCEEDED(D3DCompile(VERTEX.data(), VERTEX.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_code.GetAddressOf(), nullptr))
                       && SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
    const auto own_targets = [&](int allowed, bool wide) {
      const std::array<float, 2> round_own = frame({7, -4}, (last_w == 1.f ? 1.25f : 1.f));
      moving = {};
      moving.device = device;
      moving.past.compute = runtime.objects.dlaa_prepare;  // the word is there, and the sea's pass: a second pair
      moving.sea.pixels = runtime.objects.dlaa_prepare;
      moving.draw_shaders = {vertex_shader};
      twattila::object_motion::SetDepthChange(twattila::object_motion::DEPTH_CHANGE_RAYS, true);
      room = allowed;
      asked_for = 0;
      const D3D11_TEXTURE2D_DESC size = {.Width = W, .Height = H};
      renodx::utils::vtable::Install(&create_texture_slot);
      const bool made = twattila::object_motion::internal::MakeMotionTargets(size, runtime.frame);
      const int asked_first = asked_for;
      const ID3D11Texture2D* const first_made = moving.drawn_motion.Get();
      const bool stays = made && twattila::object_motion::internal::MakeMotionTargets(size, runtime.frame + 1) && asked_for == asked_first
                         && moving.drawn_motion.Get() == first_made;
      renodx::utils::vtable::Uninstall(&create_texture_slot);
      twattila::object_motion::SetDepthChange(twattila::object_motion::DEPTH_CHANGE_RAYS, false);
      bool pairs = false;
      bool plane = false;
      bool told = false;
      if (made && moving.drawn_motion && moving.drawn_other.motion && moving.drawn_depth_format == DXGI_FORMAT_R32_FLOAT) {
        const DXGI_FORMAT format = (wide ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32G32_FLOAT);
        D3D11_TEXTURE2D_DESC first_pair = {};
        D3D11_TEXTURE2D_DESC second_pair = {};
        moving.drawn_motion->GetDesc(&first_pair);
        moving.drawn_other.motion->GetDesc(&second_pair);
        pairs = first_pair.Format == format && second_pair.Format == format && moving.drawn_motion_format == format;
        twattila::object_motion::internal::ClearMotion(context.Get(), &moving);
        draw_patch(moving.drawn_depth.Get());
      }
      const bool answered = ask();
      told = answered && flags() == (wide ? BOTH : uint32_t{bridge_ns::RT_SCENE_TRACE_MOTION});
      plane = answered && is(INSIDE, {OBJECT[0], OBJECT[1]}) && is(OUTSIDE, round_own) && (!wide || (z_is(INSIDE, OBJECT[2]) && z_is(OUTSIDE, further)));
      applied();
      moving = {};
      std::printf("T11 room for %d motion targets of four channels: made %d, both pairs in %s channels %d, not asked for again %d; the patch's own motion and the camera's round it %d; "
                  "%s %d\n",
                  allowed, made ? 1 : 0, wide ? "four" : "two", pairs ? 1 : 0, stays ? 1 : 0, plane ? 1 : 0, wide ? "both bits" : "the motion's bit alone", told ? 1 : 0);
      return made && pairs && stays && plane && told;
    };
    CHECK("T11", own_targets(0, false));
    CHECK("T11", own_targets(1, false));
    CHECK("T11 CONTROL", own_targets(std::numeric_limits<int>::max(), true));

    // The water over the bed: last frame's w grows with the depth, so both z and the motion differ between them.
    constexpr float GROUND = 0.5f;
    constexpr float WATER = 0.25f;
    constexpr float DEEPER = 0.5f;  // of w a unit of depth
    frame({4, -3}, 1.f, DEEPER);
    applied();
    const std::array<float, 2> was = {main_camera.view_projection[3], main_camera.view_projection[7]};
    frame({9, -6}, 1.f);
    const auto surface_is = [&](float at_depth) {
      return std::ranges::all_of(std::array<std::array<UINT, 2>, 3>{{{W / 2, H / 2}, {(W / 2) + 100, (H / 2) + 60}, {(W / 2) - 120, (H / 2) - 50}}}, [&](const auto& pixel) {
        const float x = ((static_cast<float>(pixel[0]) + 0.5f) / W * 2.f) - 1.f;
        const float y = 1.f - ((static_cast<float>(pixel[1]) + 0.5f) / H * 2.f);
        const float w = 1.f + (DEEPER * at_depth);
        return z_is(pixel, w - 1.f)
               && is(pixel, {(((x - main_camera.view_projection[3] + was[0]) / w) - x) * 0.5f * W, (((y - main_camera.view_projection[7] + was[1]) / w) - y) * -0.5f * H});
      });
    };
    const bool bed = ask() && flags() == BOTH && surface_is(GROUND);
    context->ClearDepthStencilView(clear_dsv.Get(), D3D11_CLEAR_DEPTH, WATER, 0);
    const bool bed_still = bridge_ns::TraceReflections(context.Get(), {.width = W, .height = H}) && surface_is(GROUND);
    context->OMSetRenderTargets(0, nullptr, clear_dsv.Get());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> water_draw = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
    twattila::object_motion::internal::OnAnyDraw(water_draw);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    const bool water = bridge_ns::TraceReflections(context.Get(), {.width = W, .height = H}) && flags() == BOTH && surface_is(WATER);
    applied();

    // Nothing drawn since the trace at the AO pass: its motion is kept, and its bit with it.
    frame({-5, 3}, 1.25f, 0.f, true);
    constexpr std::array<float, 4> MARK = {99.f, 99.f, 0.f, 0.f};
    context->ClearUnorderedAccessViewFloat(motion4_uav.Get(), MARK.data());
    const bool kept = bridge_ns::TraceReflections(context.Get(), {.width = W, .height = H}) && flags() == BOTH && is(INSIDE, {99.f, 99.f}) && is(OUTSIDE, {99.f, 99.f});
    context->ClearDepthStencilView(clear_dsv.Get(), D3D11_CLEAR_DEPTH, GROUND, 0);
    applied();

    frame({3, 3}, 1.f);
    bridge.options.motion_depth = false;
    const bool flat = ask() && flags() == bridge_ns::RT_SCENE_TRACE_MOTION;
    applied();

    // The camera stays where the cut took it.
    main_camera = kept_camera;
    main_camera.position[2] += 1000.f;
    main_camera.view_projection[11] = -main_camera.position[2];
    main_camera.inverse_view_projection[11] = main_camera.position[2];
    CHECK("setup", present(aa::Method::DLAA));
    bridge.motion = {.texture = motion4, .uav = motion4_uav};
    bridge.options.motion_depth = true;
    sun_draw();
    const bool cut = twattila::camera_cut::frame_cut.load() && ask() && flags() == 0;
    applied();
    bridge.options.motion_depth = false;
    std::printf("T10 the view depth's change: nothing moves %d; what moves in four channels %d; in two, the motion's bit alone %d; the bed %d, the water once it is drawn %d; kept with its bit %d; "
                "a set without it %d; a cut %d; CONTROL: two channels hold no such z %d, until the water is drawn the bed's stays %d\n",
                alone ? 1 : 0, four ? 1 : 0, two ? 1 : 0, bed ? 1 : 0, water ? 1 : 0, kept ? 1 : 0, flat ? 1 : 0, cut ? 1 : 0, two_control ? 1 : 0, bed_still ? 1 : 0);
    CHECK("T10", alone && four && two && bed && water && kept && flat && cut);
    CHECK("T10 CONTROL", two_control && bed_still);
  }

  const std::vector<Asked> old = run(false);
  const auto old_on = std::ranges::count_if(old, &Asked::bit);
  const auto old_written = std::ranges::count_if(old, &Asked::written);
  std::printf("T4 a host without past_compute_shader: the bit on in %zd of %zu requests, the motion written for %zd\n", old_on, old.size(), old_written);
  CHECK("T4", old_on == 0 && old_written == 0 && old.size() == known.size());

  stop.store(true);
  helper.join();
  bridge.shared = nullptr;
  bridge_ns::before_trace.store(nullptr);
  context->ClearState();
  std::printf("%s: %d failed\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return (failures == 0 ? 0 : 1);
}
