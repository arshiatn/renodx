// The trace motion bit (dlaa_bridge::RT_SCENE_TRACE_MOTION; the motion design's 3.10, R-1022, R-1814): the real
// anti_aliasing Update / OnSunDraw / WriteTraceMotion and dlaa_bridge TraceScene / TraceBounce / TraceReflections / TraceDi
// over a mock command list and a fake helper thread, at 3840 x 2160, on WARP (run.ps1 -Warp) or the GPU.
// 60 frames, each with its own camera (a whole number of pixels in x and y from the last one's, never the same twice in a
// row), so a motion of another frame is told from this frame's by its value. SEQUENCE has their kinds:
//   P a frame with DLSS: the sun light draws (depth and camera), then its trace requests, then the upscaler runs
//   S no trace request, so nothing written (DLSS runs)      T TAA instead of DLSS
//   D no sun light draw: no depth (the upscaler cannot run)  G neither DLSS nor TAA ran (a frame without the tone mapper)
//   C a camera cut (the position 1000 m on)                  N the bridge has no motion target
//   A a trace request before the sun light draws (the game's AO pass), another after them
// The requests of a frame, in turn: the scene; the scene and the bounce; the bounce alone; the reflections and the DI: each
// is asked for its own flags. DLSS's or TAA's run is the host's `applied_frame` set by the test (Apply needs the game's
// tone mapper).
// The bars, written before any data (12-19 23:4x), the design's section 5 T-TRACE:
//   T1 the bit is on <=> this frame's motion against last frame's camera was written before the request: DLSS, a depth and a
//      camera by then, a target, the last frame applied (DLSS or TAA ran), no cut.
//   T2 wherever the bit is on, the bridge's motion at the request is this frame's: within 0.05 px of the two cameras' at five
//      pixels.
//   T3 the request's other scene flags are the last scene request's.
//   T4 a host without past_compute_shader (object_motion::KnowsPast false): the bit never on, its motion written as before
//      (the same requests with this frame's motion as in the first run).
// CONTROLS, other rules on the same requests, each must give the bit to a motion that is not this frame's:
//   C1 the bit always on: wrong under TAA, without a depth and without a target, each.
//   C2 "WriteMotion wrote this frame" alone: wrong on the frame after a gap (its motion is 0), and nowhere else.
// KNOWN, told by the A rows and no bar of this step: a request before the frame's first sun light draw finds no depth
// (Runtime::scene_depth is that draw's), so nothing is written and its bit is off.
#include <windows.h>

#include <d3d11_4.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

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
constexpr std::string_view SEQUENCE = "PPPSPPTTPPDPPGPPCPPAPPNPPSSPTPDDPGGPCPPAPSGPTGPDTPPGPAPCNTPP";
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

// The bridge's motion at five pixels against `expected`.
bool MotionIs(ID3D11Texture2D* motion, ID3D11Texture2D* texel, const std::array<float, 2>& expected) {
  constexpr std::array<std::array<UINT, 2>, 5> PIXELS = {{{0, 0}, {W - 1, H - 1}, {W / 2, H / 2}, {1234, 567}, {3001, 1999}}};
  for (const auto& [x, y] : PIXELS) {
    const D3D11_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
    context->CopySubresourceRegion(texel, 0, 0, 0, 0, motion, 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(texel, 0, D3D11_MAP_READ, 0, &mapped))) return false;
    const auto* halves = static_cast<const DirectX::PackedVector::HALF*>(mapped.pData);
    const std::array<float, 2> found = {DirectX::PackedVector::XMConvertHalfToFloat(halves[0]),
                                        DirectX::PackedVector::XMConvertHalfToFloat(halves[1])};
    context->Unmap(texel, 0);
    if (!(std::abs(found[0] - expected[0]) <= 0.05f && std::abs(found[1] - expected[1]) <= 0.05f)) return false;
  }
  return true;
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
  const ComPtr<ID3D11Texture2D> motion = MakeTexture(DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Texture2D> traced = MakeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const D3D11_TEXTURE2D_DESC texel_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> texel;
  device->CreateTexture2D(&texel_desc, nullptr, texel.GetAddressOf());
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  ComPtr<ID3D11DepthStencilView> dsv;
  ComPtr<ID3D11UnorderedAccessView> motion_uav;
  ComPtr<ID3D11Device5> device5;
  auto& bridge = bridge_ns::bridge;
  if (!camera || !depth || !motion || !traced || !texel || FAILED(device->CreateDepthStencilView(depth.Get(), &dsv_desc, dsv.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(motion.Get(), nullptr, motion_uav.GetAddressOf())) || FAILED(device.As(&device5))
      || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf())))) {
    std::printf("FAIL setup: the test's objects\n");
    return 1;
  }
  context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);

  // The bridge and a helper that answers each request at once (tw_trace_guides' R1).
  static bridge_ns::Shared shared = {};
  shared.ready = 1;
  bridge.width = W;
  bridge.height = H;
  bridge.ray_tracing = true;
  bridge.rt_bounce.texture = traced;
  bridge.rt_reflection.texture = traced;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge_ns::before_trace.store(aa::internal::WriteTraceMotion);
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

  const auto run = [&](bool knows_past) {
    twattila::object_motion::internal::by_past.store(knows_past);
    std::vector<Asked> all;
    bool applied_before = false;
    std::array<int, 2> place = {};  // the camera's, in pixels
    uint32_t scene_flags = shared.rt_scene_flags & ~bridge_ns::RT_SCENE_TRACE_MOTION;
    for (size_t index = 0; index < SEQUENCE.size(); ++index) {
      const char kind = SEQUENCE[index];
      const int number = static_cast<int>(index);
      const std::array<int, 2> step = {3 + ((number * 7) % 23), -(2 + ((number * 5) % 17))};
      place = {place[0] + step[0], place[1] + step[1]};
      // Clip space is the world's, moved: a point's motion is the camera's step back, whatever its depth.
      main_camera.view_projection[3] = 2.f * static_cast<float>(place[0]) / static_cast<float>(W);
      main_camera.view_projection[7] = 2.f * static_cast<float>(place[1]) / static_cast<float>(H);
      main_camera.inverse_view_projection[3] = -main_camera.view_projection[3];
      main_camera.inverse_view_projection[7] = -main_camera.view_projection[7];
      if (kind == 'C') main_camera.position[0] += 1000.f;
      const std::array<float, 2> expected_motion = {static_cast<float>(-step[0]), static_cast<float>(step[1])};

      // The present: the shared set looked away from, which Update would let go under TAA (no ray tracing without DLSS's).
      const aa::Method method = (kind == 'T' ? aa::Method::TAA : aa::Method::DLAA);
      bridge.shared = nullptr;
      aa::Update(&swapchain, {.method = method});
      bridge.shared = &shared;
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.uploads.clear();
        runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
        if (!aa::internal::PrepareDevice(device.Get()) || !aa::internal::PrepareSize(device.Get(), W, H, method)) {
          std::printf("FAIL setup: the anti-aliasing's objects\n");
          ++failures;
          break;
        }
      }
      bridge.motion = {.texture = motion, .uav = (kind == 'N' ? nullptr : motion_uav)};

      bool drawn = false;
      const auto sun_draw = [&] {
        context->OMSetRenderTargets(0, nullptr, dsv.Get());
        context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
        renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
            .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
        aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        drawn = true;
      };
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
            .early = !drawn && kind == 'A',
            .after_gap = !applied_before,
            .expected = knows_past && method == aa::Method::DLAA && drawn && kind != 'N' && kind != 'C' && applied_before,
            .bit = (shared.rt_scene_flags & bridge_ns::RT_SCENE_TRACE_MOTION) != 0,
            .written = runtime.objects.trace_motion_frame == runtime.frame,
            .right = MotionIs(motion.Get(), texel.Get(), expected_motion),
            .others = shared.rt_scene_flags & ~bridge_ns::RT_SCENE_TRACE_MOTION,
            .scene_flags = scene_flags,
        });
      };

      if (kind == 'A') ask(bridge_ns::TRACE_SCENE);
      if (kind != 'D') sun_draw();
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
  int early_off = 0;
  int late_on = 0;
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
    if (asked.kind == 'A') {
      early_off += (asked.early && !asked.bit ? 1 : 0);
      late_on += (!asked.early && asked.bit ? 1 : 0);
    }
  }
  std::printf("T1-T3: %zu requests over %zu frames, the bit on in %zu\n", known.size(), SEQUENCE.size(), on);
  CHECK("T1", on > 0 && on < known.size());
  std::printf("A, before the frame's first sun light draw: off %d; after it: on %d (KNOWN: no depth there yet)\n", early_off, late_on);
  std::printf("CONTROL C1 always on, requests with another motion: TAA %d, no depth %d, no target %d (each must be above 0)\n",
              always_wrong['T'], always_wrong['D'], always_wrong['N']);
  CHECK("C1", always_wrong['T'] > 0 && always_wrong['D'] > 0 && always_wrong['N'] > 0);
  std::printf("CONTROL C2 written alone, requests with another motion: after a gap %d (must be above 0), elsewhere %d (must be 0)\n",
              written_wrong_after_gap, written_wrong_elsewhere);
  CHECK("C2", written_wrong_after_gap > 0 && written_wrong_elsewhere == 0);

  const std::vector<Asked> old = run(false);
  size_t old_on = 0;
  size_t same = 0;
  for (size_t index = 0; index < std::min(old.size(), known.size()); ++index) {
    old_on += (old[index].bit ? 1 : 0);
    same += (old[index].right == known[index].right && old[index].written == known[index].written ? 1 : 0);
  }
  std::printf("T4 a host without past_compute_shader: the bit on in %zu of %zu, the motion written as in the first run in %zu\n", old_on, old.size(), same);
  // The first frame's target holds the last run's last motion, not nothing: told by its value all the same.
  CHECK("T4", old_on == 0 && old.size() == known.size() && same == known.size());

  stop.store(true);
  helper.join();
  bridge.shared = nullptr;
  bridge_ns::before_trace.store(nullptr);
  context->ClearState();
  std::printf("%s: %d failed\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return (failures == 0 ? 0 : 1);
}
