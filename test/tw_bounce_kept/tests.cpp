// twattila/rt_core.hpp's kept Light Bounce (R-052: design d_r052_1207, fix round r052c_1207) and its held one (R-907:
// d_r907_1209 section 10, FIX2, + recheck2 SHOULD 1's S20): a missed rays' bounce keeps the caller's last one
// (TraceLightBounce `traced_kept`), and within PATHS_KEPT_FRAMES (1 = the helper's PATH_KEEP_LIGHT_FRAMES 2, minus 1) of
// the last trace counts as the paths' (applied_bounce_frame); where the paths' sky starts while this frame's readers kept
// the game's ambient, a caller whose history was resolved last frame at this layout and holds no paths' sky for
// HeldAfterSkyFrames of it (SunDraw::history_frames) shows that history again (`held`), the sky with the readers at the next present. On the GPU at
// 4K (render 3840 x 2160, a Half bounce 1920 x 1080 RGBA16F).
// Part 1: the real rt_scene::Update, TraceLightBounce, PathsReplaceAmbientNow, RaysBounceLately, ao_skip::GameSsaoOut
// and rt_scene::AmbientReplaced (RENODX_TW_STATE_CHECK=1) over a fake helper on this process's own thread: TRACE clears
// rt_bounce to the frame's number and answers evaluated 1, REFUSE clears it to the poison 4096 (exact in fp16) and
// answers evaluated 0 (the helper writing on a refused request); never steady; each request's RT_PATH_AMBIENT bit
// recorded. A caller stand-in: its own `traced` texture, `traced_rays` flag and `held` (in: its target not made this
// frame), A(F) its texel (960, 540) after the frame (-1: the screen-space stand-in). Frames 1-1699 (frame 0 never
// traced; W = 151 the warm-up's last).
//   S1 200 REFUSE. S2 250 no rays this frame (traced_frame != frame). S3 300-301 REFUSE (the counted keep, then the
//   uncounted one); 350 REFUSE, 351 no rays, 352 REFUSE (the third miss: not kept). S4 400-403 REFUSE. S5 450-469 REFUSE.
//   S6 520 the caller's target made again (flag false, cleared to 0), REFUSE. S11 540 the bounce 1600 x 900 (the render
//   scale), REFUSE; 541 on traced at 1600 x 900; 545 REFUSE at scale 3 (the scale alone differs). S7 560-599
//   Path-Traced Ambient off, 570 REFUSE (kept: no sky in it), 600 on again. S8 650 a new helper scene (W2 = 799). S0 799 REFUSE (the
//   warm-up's last frame). S10 900 REFUSE through the direct callers' 6-argument call (traced_kept false). S13 902
//   REFUSE. S14 910, 911, 912, 914, 916, 918 REFUSE. S15 row off 950-969, 970 on with the target made. S16 row off
//   1050-1069, 1070 on at 1280 x 720 from 1070. S17 row off 1150-1169, no call at 1169, 1170 on. S18a row off
//   1250-1263, 1264 on (15 frames after the last sky). S18b row off 1350-1364, 1365 on (16). S19 1450-1465 REFUSE, 1466
//   back. S20 no call 1550-1565 (16 presents), 1566 REFUSE, 1567 a sky request; S21 no call 1650-1663 (14), 1664
//   REFUSE, 1665 a sky request (recheck2: the window counts the caller's resolves, its calls, not presents).
// Bars (design 10.4, set from the model before data; with S20 / S21 from r907a_model_s20.py: the model with the call
// count and both steps): H1 held, R1 the answer, R2 the request, R3 the picture (the 0.95 resolve on the CPU over the rows, against
// today's: the old live expression after the call, never held), R4 the steps, R5 the sky requests, B1-B10 re-based.
// Part 1b: the plan through the 6-argument call throughout (R6: the direct callers as today).
// Part 1c (B11): no bounce kept from `traced` as the denoiser goes off where the last one was resolved at every pixel (M41).
// Part 1d (R-2433): Torch and Fire Light from Path Tracing without Path-Traced Ambient, frames 1-60: while the rays'
// bounce came the frame before, the trace makes the torches dark for the game's light draws (Trace's lights_in_bounce 1,
// set here as it sets it). 10 REFUSE; 20-22 REFUSE; 30 no rays; 40-49 their shadow alone (3), 40 and 45 REFUSE. T1: a frame with
// dark torches shows a rays' bounce, at most two frames old. T2: the misses with lit torches take the screen-space bounce:
// 22, 30 and 40, no others (45: the last bounce has none of their light, so it is kept). T3: the first miss counted, the second not. T4: no paths' sky counted from a bounce without it.
// Part 1f (N1): 1 to 20 missed frames in a row, then traced again: how often the sky is in a frame's first sun draws (the game's, where
// it stays in, and the share of the paths' in the history shown). Under Ray Reconstruction, and where the caller forgets the rays'
// bounce as fast (SunDraw::forgets_rays): once, but for the frame after exactly two misses (the last one still showed the sky: twice).
// The same with NRD at Half, whose bounce comes resolved at every pixel (ResolvedBounce) and never enters the caller's history, or at
// texels, averaged over frames, the average begun anew where the stand-in and the rays take over from each other (light_bounce.hpp).
// Else the first traced frame is held from 17 misses on where the caller's history holds 19 frames, from 22 where it holds 25
// (HeldAfterSkyFrames resolves behind two kept ones).
// N2: where it forgets, no frame without any sky (the game's out and no paths' in the bounce shown).
// N3: a resolved bounce on screen is this frame's, or in a miss the last traced one's, also right after a held frame.
// Part 1g (C1): a missed bounce on a camera cut keeps nothing of the old view's: the game's ambient light stays.
// Part 1h (N4): Path-Traced Ambient off for some frames while the rays' bounce goes on, then on again: that frame is held where the caller's
// history holds no more than 46 % of the sky any more: behind 15 frames without it at 19 frames of history, 20 at 25, 39 at 50.
// Part 1i (Q1): three misses (refused, no rays, refused) behind a bounce without the paths' sky: it stands for the first two, path traced
// or ray traced; not one with the sky as its row goes off, nor any as the Light Bounce goes off.
// Part 2 (P2): the twattila caller (light_bounce.hpp OnSunDraw, a mock command list, a 4K G-buffer, a stub trace) hands
// `traced_kept` and `held` (in) as KEPT_ARGS / HELD_INPUTS, and shows the held history: the light bit-exact as the frame
// before's look at the held calls 13, 16 and 20 (scale 4, Denoiser, Directional; 12's and 19's screen-space histories,
// bounce-less on this flat G-buffer, given content and shown by a non-standard draw first; 19 and 20 with leaning
// normals), with must-differ controls;
// the held 22 with both on (21's screen-space history and SH given content the same way) smooths 21's SH, not its own
// resolve's (empty: its rays have none; fq1798 S2, M39): its smoothed SH differs from the held 24's, whose 23 had the
// same history with an empty SH (an empty SH smooths to the same texels whatever the frame); 25 a camera cut: nothing to hold;
// the frame after a held one's non-standard draw on the resolve's own output, and the frame after that (no standard draw
// between: from call 17 each call's frame is one later) the same (r907fx2: the `smoothed` F+2 case, M37).
// Part 3 (P3, Ryse's caller): tests_ryse.cpp.
// Part 4 (P4, r907fx): the RENODX_TW_BOUNCE_STEP readout's mean against the light's own on an R11G11B10 checkerboard.
// Part 6 (P6): Directional Light Bounce's block normal in the prepared geometry with the rays' hook installed, as in the
// game: there while the screen-space trace runs, the top-left pixel's while the rays trace.
// Part 7 (P7, R-1652): two stand-ins for the games whose own passes call TraceLightBounce, 700 frames (no trace 300, 330-332;
// refused 360, 390-392; Path-Traced Ambient off 450-479), each with one denoiser (the resolve holds one frame) and with the
// resolve's average of 24: Divinity's order (the game's sky passes, then the bounce) and Expeditions' (the bounce, then the
// sky passes; the 6-argument call; no call in a frame without a trace). The light a frame shows = the game's sky (1 where its
// passes draw it) + the share of the paths' sky in the resolve: twice above 1.02, dark below .98, from frame 149 (151 the
// warm-up's last). Bars: Divinity's twice in 333 and 393 alone (the first frame back after three misses), never dark;
// Expeditions' never. Controls, each with its exact frames: the resolve's average not started again; the held frame shows the
// new resolve; the sky's passes ask for this frame's trace. The games' own lines: run.ps1's S7.
// Part 8 (P8): the twattila caller behind a bounce resolved at every pixel (ResolvedBounce, NRD's SH mode): A traced and resolved, B a miss
// (the stand-in), C traced and held, D traced and resolved. B's last history is empty, whatever stood in it before A; C shows B's look
// bit exact; D shows its own bounce.
// run.ps1 runs this exe twice: without the switch (parts 1-2 on the player's path, P4 skipped) and with it.
// Every CHECK names its bar (run.ps1 kills a mutant only by a FAIL line naming one of its Kills bars).
#include <windows.h>

#include <DirectXPackedVector.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/ao_skip.hpp"
#include "src/games/twattila/light_bounce.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Bounce kept test";

static std::atomic<uint32_t> published_mismatches = 0;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  if (std::strstr(message, "published answer") != nullptr) ++published_mismatches;
}

namespace {

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene::internal;
namespace bounce = twattila::light_bounce;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

constexpr uint64_t LAST = 1699;
constexpr UINT RENDER_WIDTH = 3840;
constexpr UINT RENDER_HEIGHT = 2160;
constexpr float POISON = 4096.f;  // fp16 holds it exactly (9999 would be stored as 10000)
// Part 2's stub: its answer, the caller's `traced_kept` and `held` (in) per call, the calls it holds.
constexpr std::array<bool, 26> STUB_ANSWERS = {true, false, true, true, true, true, false, true, true, true, true, false, true,
                                               true, true, true, true, false, false, true, false, true, false, true, true, true};
constexpr std::array<bool, 26> KEPT_ARGS = {false, true, false, true, false, true, false, false, true, true, true, true, false,
                                            true, true, true, true, false, false, false, true, false, true, false, true, true};
constexpr std::array<bool, 26> HELD_INPUTS = {false, true, true, true, false, true, false, true, true, true, true, true, true,
                                              true, true, true, true, false, true, true, true, true, true, true, false, true};
constexpr uint64_t CUT_CALL = 25;  // a camera cut in its frame alone
// Every pixel's view distance in part 2's G-buffer (inverse projection and view the identity, the viewport's size 0:
// each pixel at NDC (-1, 1, depth 0.5)): the stub's rays bounce there, so the apply weighs it in (its depth test).
constexpr float STUB_DISTANCE = 1.5f;

enum class Answer : uint8_t { TRACE, REFUSE };
std::atomic<Answer> next_answer = Answer::TRACE;
std::atomic<int> request_sky = -1;  // the last request's RT_PATH_AMBIENT bit (-1: none since reset)
std::vector<bool> kept_args;
std::vector<bool> held_inputs;

std::set<uint64_t> Frames(std::initializer_list<std::array<uint64_t, 2>> ranges) {
  std::set<uint64_t> frames;
  for (const auto& [first, last] : ranges) {
    for (uint64_t frame = first; frame <= last; ++frame) frames.insert(frame);
  }
  return frames;
}

// A phase's wall-clock time (to the millisecond), to line the run up with the System log's driver events.
void Mark(const char* phase) {
  SYSTEMTIME now = {};
  GetLocalTime(&now);
  std::printf("  [%02u:%02u:%02u.%03u] %s\n", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, phase);
}

void Print(const char* name, const std::set<uint64_t>& frames) {
  std::printf("  %s (%zu):", name, frames.size());
  for (const uint64_t frame : frames) std::printf(" %llu", frame);
  std::printf("\n");
}

ComPtr<ID3D11Texture2D> Texture(ID3D11Device* device, UINT width, UINT height, UINT bind,
                                DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) return nullptr;
  return texture;
}

}  // namespace

int main() {
  SetEnvironmentVariableA("RENODX_TW_STATE_CHECK", "1");
  Mark("start");
  // RENODX_TW_TEST_DEBUG=1 (run.ps1 -Debug): the D3D11 debug layer; any corruption, error or warning fails the run.
  char debug_value[2] = {};
  const bool debug = GetEnvironmentVariableA("RENODX_TW_TEST_DEBUG", debug_value, sizeof(debug_value)) == 1 && debug_value[0] == '1';
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (adapter == nullptr
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, debug ? D3D11_CREATE_DEVICE_DEBUG : 0u,
                                  nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL: no D3D11 device%s\n", debug ? " (with the debug layer)" : "");
    return 1;
  }
  ComPtr<ID3D11InfoQueue> info_queue;
  if (debug && FAILED(device.As(&info_queue))) {
    std::printf("FAIL: no D3D11 info queue\n");
    return 1;
  }
  // After a part: the GPU drained (an event query) and the device not removed; the debug layer's messages so far.
  const auto settle = [&](const char* part) {
    context->Flush();
    const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_EVENT};
    ComPtr<ID3D11Query> query;
    HRESULT drained = device->CreateQuery(&query_desc, query.GetAddressOf());
    if (SUCCEEDED(drained)) {
      context->End(query.Get());
      BOOL done = FALSE;
      while ((drained = context->GetData(query.Get(), &done, sizeof(done), 0)) == S_FALSE) SwitchToThread();
    }
    const HRESULT removed = device->GetDeviceRemovedReason();
    std::printf("  %s: GPU drained 0x%08X, device removed reason 0x%08X\n", part, static_cast<uint32_t>(drained),
                static_cast<uint32_t>(removed));
    CHECK("debug", drained == S_OK && removed == S_OK);
    if (info_queue == nullptr) return;
    uint64_t messages = 0;
    for (UINT64 index = 0; index < info_queue->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      info_queue->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      if (FAILED(info_queue->GetMessage(index, message, &size)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      ++messages;
      std::printf("  debug layer (severity %d, id %d): %.*s\n", static_cast<int>(message->Severity), static_cast<int>(message->ID),
                  static_cast<int>(message->DescriptionByteLength), message->pDescription);
    }
    info_queue->ClearStoredMessages();
    std::printf("  %s: debug layer corruptions / errors / warnings %llu\n", part, messages);
    CHECK("debug", messages == 0);
  };
  ComPtr<ID3D11Device5> device5;
  if (FAILED(device.As(&device5))) {
    std::printf("FAIL: no D3D11.4 device\n");
    return 1;
  }
  const auto make_rtv = [&](ID3D11Texture2D* texture) {
    ComPtr<ID3D11RenderTargetView> view;
    if (texture != nullptr) device->CreateRenderTargetView(texture, nullptr, view.GetAddressOf());
    return view;
  };

  // Part 1.
  auto& bridge = twattila::dlaa_bridge::bridge;
  static twattila::dlaa_bridge::Shared shared = {};
  shared.ready = 1;
  bridge.shared = &shared;
  bridge.width = RENDER_WIDTH;
  bridge.height = RENDER_HEIGHT;
  bridge.input_width = RENDER_WIDTH;
  bridge.input_height = RENDER_HEIGHT;
  bridge.ray_tracing = true;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
  bridge.rt_light.texture = Texture(device.Get(), 1920, 1080, D3D11_BIND_SHADER_RESOURCE);
  bridge.rt_bounce.texture = Texture(device.Get(), 1920, 1080, D3D11_BIND_RENDER_TARGET);
  const ComPtr<ID3D11Texture2D> prepared = Texture(device.Get(), 1920, 1080, D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Texture2D> traced = Texture(device.Get(), 1920, 1080, D3D11_BIND_RENDER_TARGET);
  const ComPtr<ID3D11RenderTargetView> bounce_rtv = make_rtv(bridge.rt_bounce.texture.Get());
  const ComPtr<ID3D11RenderTargetView> traced_rtv = make_rtv(traced.Get());
  const D3D11_TEXTURE2D_DESC staging_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1,
                                             .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  if (!bridge.rt_light.texture || !bounce_rtv || !prepared || !traced_rtv || bridge.request == nullptr || bridge.done == nullptr
      || bridge.process == nullptr || FAILED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))
      || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf())))) {
    std::printf("FAIL: the test's textures, fence or events\n");
    return 1;
  }
  settle("setup");
  core::host.guides_written = [] { return false; };
  {
    const std::unique_lock lock(core::runtime.mutex);
    core::runtime.traced_size = {RENDER_WIDTH, RENDER_HEIGHT};
  }

  // The fake helper: the answer the main thread chose, on the game's immediate context while the main thread waits in
  // Answer (the two never use it at once).
  std::atomic<bool> helper_stop = false;
  std::thread helper([&] {
    while (!helper_stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      request_sky.store((shared.rt_path_flags & twattila::dlaa_bridge::RT_PATH_AMBIENT) != 0 ? 1 : 0);
      const bool trace = (next_answer.load() == Answer::TRACE);
      const float value = (trace ? static_cast<float>(shared.rt_frame) : POISON);
      const std::array<float, 4> colour = {value, value, value, value};
      context->ClearRenderTargetView(bounce_rtv.Get(), colour.data());
      shared.evaluated = (trace ? 1u : 0u);
      shared.done_value = shared.value;  // not value + 1: never steady
      SetEvent(bridge.done);
    }
  });

  const std::set<uint64_t> refused = [] {
    std::set<uint64_t> frames = Frames({{400, 403}, {450, 469}, {1450, 1465}});
    frames.insert({200, 300, 301, 350, 352, 520, 540, 545, 570, 799, 900, 902, 910, 911, 912, 914, 916, 918, 1566, 1664});
    return frames;
  }();
  const std::set<uint64_t> no_rays = {250, 351};
  const std::set<uint64_t> made = {520, 970};
  std::set<uint64_t> no_call = Frames({{1550, 1565}, {1650, 1663}});
  no_call.insert(1169);
  const std::array<std::array<uint64_t, 2>, 6> row_off = {{{560, 599}, {950, 969}, {1050, 1069}, {1150, 1169}, {1250, 1263}, {1350, 1364}}};
  const auto read_texel = [&](ID3D11Resource* source = nullptr) {
    const D3D11_BOX texel = {.left = 960, .top = 540, .front = 0, .right = 961, .bottom = 541, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, (source != nullptr ? source : traced.Get()), 0, &texel);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return -2.f;
    uint16_t half = 0;
    std::memcpy(&half, mapped.pData, sizeof(half));
    context->Unmap(staging.Get(), 0);
    return DirectX::PackedVector::XMConvertHalfToFloat(half);
  };
  const auto clear_traced = [&](float value) {
    const std::array<float, 4> colour = {value, value, value, value};
    context->ClearRenderTargetView(traced_rtv.Get(), colour.data());
  };

  struct Row {
    bool pre = false;        // R_pre: PathsReplaceAmbientNow before the bounce
    bool post = false;       // R_post: after it
    bool old_pre = false;    // the old window (bounced_frame + 1 >= frame) before the bounce
    bool old_start = false;  // the old frame-start expression (the row, path_ambient_on, RaysBounceLately) before it
    bool live = false;       // the old live expression after it (today's R_post)
    bool lately = false;     // RaysBounceLately before the bounce
    bool old_lately = false;
    bool ssao_out = false;
    bool replaced = false;
    bool call = false;       // the Light Bounce called this frame
    bool made = false;       // the caller's target made again this frame
    bool rays = false;
    bool held = false;       // TraceLightBounce's `held` out
    bool on_post = false;    // path_ambient_on after the call
    int request = -1;        // the request's RT_PATH_AMBIENT bit (-1: no request)
    float a = 0.f;
    uint64_t bounced = UINT64_MAX;
    uint64_t applied = UINT64_MAX;
  };
  // The plan (the caller's 8-argument call, or with `direct` the 6-argument one throughout); B9's violations out.
  const auto run_plan = [&](bool direct, uint64_t* b9_violations) {
    std::vector<Row> rows(LAST + 1);
    bool traced_rays = false;
    uint64_t last_traced = UINT64_MAX;
    clear_traced(0.f);
    for (uint64_t frame = 1; frame <= LAST; ++frame) {
      if (frame == 650) ++shared.rt_device;
      twattila::rt_scene::Settings settings = {};
      settings.light_bounce = true;
      settings.path_tracing = true;
      settings.path_ambient = std::ranges::none_of(row_off, [&](const auto& range) { return frame >= range[0] && frame <= range[1]; });
      twattila::rt_scene::Update(settings);
      Row& row = rows[frame];
      {
        const std::unique_lock lock(core::runtime.mutex);
        CHECK("plan", core::runtime.frame == frame);
        if (!no_rays.contains(frame)) core::runtime.traced_frame = frame;  // as Trace would
        row.pre = core::PathsReplaceAmbientNow();
        row.old_pre = settings.path_ambient && core::runtime.path_ambient_on && core::runtime.bounced_frame != UINT64_MAX
                      && core::runtime.bounced_frame + 1 >= frame;
        row.old_start = settings.path_ambient && core::runtime.path_ambient_on && core::RaysBounceLately();
        row.lately = core::RaysBounceLately();
        row.old_lately = core::runtime.bounced_frame + 1 == frame;
      }
      row.ssao_out = twattila::ao_skip::GameSsaoOut();
      row.replaced = twattila::rt_scene::AmbientReplaced();
      // The caller stand-in: its target made again at 520 and 970; its bounce's texels and scale (the render scale at
      // 540 and 1070, the scale alone at 545).
      row.made = made.contains(frame);
      if (row.made) {
        clear_traced(0.f);
        traced_rays = false;
      }
      row.call = !no_call.contains(frame);
      if (row.call) {
        const UINT width = (frame < 540 ? 1920 : (frame < 1070 ? 1600 : 1280));
        const UINT height = (frame < 540 ? 1080 : (frame < 1070 ? 900 : 720));
        const UINT scale = (frame == 545 ? 3 : 2);
        next_answer.store(refused.contains(frame) ? Answer::REFUSE : Answer::TRACE);
        request_sky.store(-1);
        if (direct || frame == 900) {
          row.rays = core::TraceLightBounce(context.Get(), prepared.Get(), width, height, scale, traced.Get());
        } else {
          bool held = !row.made;
          row.rays = core::TraceLightBounce(context.Get(), prepared.Get(), width, height, scale, traced.Get(), traced_rays, &held);
          row.held = held;
        }
        row.request = request_sky.load();
        traced_rays = row.rays;
        if (!row.rays) clear_traced(-1.f);
        row.a = read_texel();
      } else {
        row.a = -2.f;  // no call: neither the rays' nor the screen-space stand-in's
      }
      {
        const std::unique_lock lock(core::runtime.mutex);
        row.post = core::PathsReplaceAmbientNow();
        row.live = (row.call ? (settings.path_ambient && core::runtime.path_ambient_on && core::RaysBounceLately()) : row.post);
        row.on_post = core::runtime.path_ambient_on;
        row.bounced = core::runtime.bounced_frame;
        row.applied = core::runtime.applied_bounce_frame;
      }
      twattila::rt_scene::AmbientReplaced();
      if (row.rays && row.a == static_cast<float>(frame)) last_traced = frame;
      if (row.bounced != last_traced) ++*b9_violations;
    }
    return rows;
  };
  uint64_t b9_violations = 0;
  const std::vector<Row> rows = run_plan(false, &b9_violations);
  const uint32_t part1_mismatches = published_mismatches.load();
  settle("part 1");
  Mark("part 1 done");

  // Part 1b: rt_scene's runtime back to its start, the plan again through the direct callers' call.
  const auto start_again = [] {
    const std::unique_lock lock(core::runtime.mutex);
    core::runtime.frame = 0;
    core::runtime.path_frames = 0;
    core::runtime.path_ambient_on = false;
    core::runtime.paths_replace = false;
    core::runtime.traced_frame = UINT64_MAX;
    core::runtime.bounced_frame = UINT64_MAX;
    core::runtime.applied_bounce_frame = UINT64_MAX;
    core::runtime.bounce_scale = 1;
    core::runtime.bounce_size = {};
    core::runtime.plain_resolves = UINT64_MAX;
    core::runtime.bounce_call_frame = UINT64_MAX;
    core::runtime.bounce_call_layout = {};
    core::runtime.held_history_frame = UINT64_MAX;
    core::runtime.bounced_plain = false;
  };
  start_again();
  uint64_t direct_b9 = 0;
  const std::vector<Row> direct_rows = run_plan(true, &direct_b9);

  // Part 1c (B11): the denoiser off (Update) and no rays that very frame. The rays' last bounce was in `traced`: kept; it was
  // resolved at every pixel (NRD's SH mode), so `traced` is older than it: not kept.
  std::array<bool, 2> kept_after_denoiser = {};
  for (const size_t resolved : {size_t{0}, size_t{1}}) {
    {
      const std::unique_lock lock(core::runtime.mutex);
      core::runtime.bounce_resolved = (resolved != 0);
    }
    twattila::rt_scene::Settings settings = {};
    settings.light_bounce = true;
    settings.path_tracing = true;
    settings.path_ambient = true;
    twattila::rt_scene::Update(settings);
    bool held = true;
    kept_after_denoiser[resolved] = core::TraceLightBounce(context.Get(), prepared.Get(), 1280, 720, 2, traced.Get(), true, &held);
  }
  std::printf("Part 1c: a miss as the denoiser goes off: kept %d from `traced`, %d after a resolved bounce\n",
              kept_after_denoiser[0], kept_after_denoiser[1]);
  CHECK("B11", kept_after_denoiser[0]);
  CHECK("B11", !kept_after_denoiser[1]);

  // Part 1d.
  start_again();
  {
    const std::set<uint64_t> torches_refused = {10, 20, 21, 22, 40, 45};
    std::set<uint64_t> dark_unlit;
    std::set<uint64_t> screen_space;
    uint64_t dark_frames = 0;
    uint64_t sky_counted = 0;
    std::array<uint64_t, 3> applied_after = {};  // frames 10, 20, 21
    bool traced_rays = false;
    clear_traced(-1.f);
    for (uint64_t frame = 1; frame <= 60; ++frame) {
      twattila::rt_scene::Settings settings = {};
      settings.light_bounce = true;
      settings.path_tracing = true;
      settings.lights_in_bounce = true;
      settings.light_ratio = frame >= 40 && frame <= 49;
      twattila::rt_scene::Update(settings);
      bool dark = false;
      {
        const std::unique_lock lock(core::runtime.mutex);
        CHECK("plan", core::runtime.frame == frame);
        if (frame != 30) {
          core::runtime.traced_frame = frame;
          core::runtime.lights_in_bounce = (core::RaysBounceLately() ? (settings.light_ratio ? 3u : 1u) : 0u);
          dark = core::runtime.lights_in_bounce == 1;
        }
      }
      next_answer.store(torches_refused.contains(frame) ? Answer::REFUSE : Answer::TRACE);
      bool held = true;
      traced_rays = core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get(), traced_rays, &held);
      if (!traced_rays) {
        clear_traced(-1.f);
        screen_space.insert(frame);
      }
      const float shown = read_texel();
      dark_frames += dark ? 1 : 0;
      if (dark && !(shown <= static_cast<float>(frame) && shown + 2.f >= static_cast<float>(frame))) {
        dark_unlit.insert(frame);
      }
      const std::unique_lock lock(core::runtime.mutex);
      sky_counted += (core::runtime.plain_resolves != UINT64_MAX) ? 1 : 0;
      if (frame == 10) applied_after[0] = core::runtime.applied_bounce_frame;
      if (frame == 20) applied_after[1] = core::runtime.applied_bounce_frame;
      if (frame == 21) applied_after[2] = core::runtime.applied_bounce_frame;
    }
    std::printf("Part 1d: %llu frames with dark torches; the rays' bounce counted at 10, 20, 21: %llu %llu %llu; %llu frames with a sky counted\n",
                dark_frames, applied_after[0], applied_after[1], applied_after[2], sky_counted);
    Print("T1 dark torches without their light", dark_unlit);
    CHECK("T1", dark_unlit.empty() && dark_frames >= 40);
    Print("T2 the screen-space bounce shown", screen_space);
    CHECK("T2", screen_space == (std::set<uint64_t>{22, 30, 40}));
    CHECK("T3", applied_after == (std::array<uint64_t, 3>{10, 20, 20}));
    CHECK("T4", sky_counted == 0);
  }
  // Part 1e: the torches of a kept bounce in a frame without a trace. K1: with Path-Traced Ambient replacing the game's ambient,
  // BindLocalLights binds the kept bounce's lights (their count, no tiles' row) and a mask that is 0. K2: not replacing, or no
  // torch in the last bounce: nothing bound (the game's light).
  {
    const auto bound_dark = [&](bool replacing, bool torches) {
      {
        const std::unique_lock lock(core::runtime.mutex);
        core::PrepareDevice(device.Get());
        core::runtime.traced_frame = core::runtime.frame - 1;
        core::runtime.bounced_frame = core::runtime.frame - 1;
        core::runtime.objects.kept_lights_frame = UINT64_MAX;
        core::runtime.paths_replace = replacing;
        core::runtime.bounced_lights.clear();
        if (torches) core::runtime.bounced_lights = {{1.f, 2.f, 3.f, 40.f}, {5.f, 6.f, 7.f, 80.f}};
      }
      context->ClearState();
      if (!twattila::rt_scene::BindLocalLights(context.Get())) return false;
      ComPtr<ID3D11ShaderResourceView> mask;
      context->PSGetShaderResources(42, 1, &mask);
      return mask && mask == core::runtime.objects.no_lit_bits;
    };
    CHECK("K1", bound_dark(true, true));
    CHECK("K2", !bound_dark(false, true) && !bound_dark(true, false));
    context->ClearState();
  }
  // Part 1f.
  struct Route {
    const char* name;
    bool reconstructing;
    bool forgets_rays;
    bool resolved;
    bool averaged = false;
    float history_frames = 19.f;
  };
  for (const Route& route : {Route{"Ray Reconstruction", true, false, false}, Route{"NRD's finished bounce", false, true, false},
                             Route{"our average", false, false, false}, Route{"our average of 25", false, false, false, false, 25.f},
                             Route{"NRD's bounce resolved at every pixel", false, false, true},
                             Route{"NRD's bounce at texels, averaged", false, true, false, true}}) {
    start_again();
    {
      const std::unique_lock lock(core::runtime.mutex);
      core::runtime.lights_in_bounce = 0;
      core::runtime.bounced_lights.clear();
      core::runtime.path_frames = core::PATH_AMBIENT_FRAMES;
      core::runtime.bounced_frame = 0;  // the warm-up behind it (PathFrames)
      if (route.resolved) core::runtime.traced_size = {1920, 1080};  // the fake helper's texture holds no more
    }
    clear_traced(0.f);
    const bool forgets = route.reconstructing || route.forgets_rays || route.resolved;
    uint64_t frame = 0;
    bool traced_rays = false;
    float raw = 0.f;      // the sky in the caller's `traced`
    float history = 0.f;  // and in its history
    bool held = false;
    bool was_resolved = false;
    uint64_t last_traced = 0;
    std::set<uint64_t> old_bounce;  // the frames that showed another resolved bounce than the last traced one
    const auto sky_shown = [&](Answer answer) {
      ++frame;
      twattila::rt_scene::Settings settings = {};
      settings.light_bounce = true;
      settings.path_tracing = true;
      settings.path_ambient = true;
      settings.nrd = route.resolved;
      twattila::rt_scene::Update(settings);
      bridge.reconstructing = route.reconstructing;
      {
        const std::unique_lock lock(core::runtime.mutex);
        CHECK("plan", core::runtime.frame == frame);
        core::runtime.traced_frame = frame;
        core::runtime.bounce_sh_asked = route.resolved;  // as Trace would
      }
      const float game_sky = twattila::rt_scene::PathsReplaceAmbient() ? 0.f : 1.f;
      next_answer.store(answer);
      held = frame != 1;
      const bool last_rays = traced_rays;
      traced_rays = core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get(), traced_rays, &held,
                                           {.history_frames = route.history_frames, .forgets_rays = route.forgets_rays});
      CHECK("N2", answer != Answer::TRACE || request_sky.load() == 1);  // `raw` below counts on it
      if (route.resolved) {
        // As light_bounce.hpp takes it: shown as it is, the passes and their history left alone; emptied where the screen-space trace takes over.
        if (answer == Answer::TRACE) last_traced = frame;
        const ComPtr<ID3D11ShaderResourceView> resolved = (traced_rays ? core::ResolvedBounce() : nullptr);
        if (std::exchange(was_resolved, resolved != nullptr) && !resolved) history = 0.f;
        if (resolved) {
          ComPtr<ID3D11Resource> texture;
          resolved->GetResource(texture.GetAddressOf());
          if (read_texel(texture.Get()) != static_cast<float>(last_traced)) old_bounce.insert(frame);
          return game_sky + 1.f;
        }
      } else if (!traced_rays) {
        raw = 0.f;
      } else if (answer == Answer::TRACE) {
        raw = 1.f;
      }
      const float last = std::exchange(history, (forgets && (!route.averaged || traced_rays != last_rays)) ? raw : history + ((raw - history) / (route.history_frames + 1.f)));
      return game_sky + (held ? last : history);
    };
    for (int start = 0; start < 5; ++start) sky_shown(Answer::TRACE);
    std::set<uint64_t> twice;
    std::set<uint64_t> dark;
    std::set<uint64_t> held_after;
    for (const uint64_t misses : {1, 2, 3, 4, 8, 15, 16, 17, 20, 21, 22}) {
      const auto show = [&](Answer answer) {
        const float sky = sky_shown(answer);
        if (sky > 1.02f) twice.insert(misses);
        if (sky < 0.98f) dark.insert(misses);
      };
      for (uint64_t miss = 0; miss < misses; ++miss) show(Answer::REFUSE);
      show(Answer::TRACE);
      if (held) held_after.insert(misses);
      if (route.resolved) show(Answer::REFUSE);  // the held frame's own bounce, kept
      for (int behind = 0; behind < 3; ++behind) show(Answer::TRACE);
    }
    std::printf("Part 1f: %s\n", route.name);
    Print("N1 misses in a row with the sky twice in a frame", twice);
    Print("N1 misses in a row with a held frame after them", held_after);
    Print("N2 misses in a row with too little sky in a frame", dark);
    if (forgets) {
      CHECK("N1", twice == (std::set<uint64_t>{2}));
      CHECK("N1", held_after == (std::set<uint64_t>{3, 4, 8, 15, 16, 17, 20, 21, 22}));
      CHECK("N2", dark.empty());
      Print("N3 frames with an older resolved bounce", old_bounce);
      CHECK("N3", old_bounce.empty());
    } else {
      CHECK("N1", held_after == (route.history_frames == 19.f ? std::set<uint64_t>{17, 20, 21, 22} : std::set<uint64_t>{22}));
    }
  }
  bridge.reconstructing = false;
  {
    const std::unique_lock lock(core::runtime.mutex);
    core::runtime.traced_size = {RENDER_WIDTH, RENDER_HEIGHT};
    core::runtime.bounce_sh_asked = false;
  }
  // Part 1g (C1): a refused request on a camera cut: the last bounce is the old view's, so it is not kept and the game's ambient light stays
  // for the draws after it. The same frame without a cut keeps it (the control).
  for (const bool cut : {false, true}) {
    start_again();
    {
      const std::unique_lock lock(core::runtime.mutex);
      core::runtime.lights_in_bounce = 0;
      core::runtime.bounced_lights.clear();
      core::runtime.path_frames = core::PATH_AMBIENT_FRAMES;
      core::runtime.bounced_frame = 0;
    }
    clear_traced(0.f);
    bool traced_rays = false;
    for (uint64_t frame = 1; frame <= 6; ++frame) {
      twattila::rt_scene::Settings settings = {};
      settings.light_bounce = true;
      settings.path_tracing = true;
      settings.path_ambient = true;
      twattila::rt_scene::Update(settings);
      {
        const std::unique_lock lock(core::runtime.mutex);
        core::runtime.traced_frame = frame;
      }
      twattila::camera_cut::frame_cut.store(cut && frame == 6);
      next_answer.store(frame == 6 ? Answer::REFUSE : Answer::TRACE);
      bool held = frame != 1;
      traced_rays = core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get(), traced_rays, &held);
    }
    CHECK("C1", traced_rays == !cut && twattila::rt_scene::PathsReplaceAmbient() == !cut);
    twattila::camera_cut::frame_cut.store(false);
  }
  // Part 1h.
  for (const auto& [history_frames, first_held] : {std::pair{19.f, uint64_t{15}}, std::pair{25.f, uint64_t{20}}, std::pair{50.f, uint64_t{39}}}) {
    for (const uint64_t off : {first_held - 1, first_held}) {
      start_again();
      {
        const std::unique_lock lock(core::runtime.mutex);
        core::runtime.lights_in_bounce = 0;
        core::runtime.bounced_lights.clear();
        core::runtime.path_frames = core::PATH_AMBIENT_FRAMES;
        core::runtime.bounced_frame = 0;
      }
      clear_traced(0.f);
      constexpr uint64_t WITH_SKY = 5;
      bool traced_rays = false;
      bool held = false;
      next_answer.store(Answer::TRACE);
      for (uint64_t frame = 1; frame <= WITH_SKY + off + 1; ++frame) {
        const bool sky = frame <= WITH_SKY || frame > WITH_SKY + off;
        twattila::rt_scene::Settings settings = {};
        settings.light_bounce = true;
        settings.path_tracing = true;
        settings.path_ambient = sky;
        twattila::rt_scene::Update(settings);
        {
          const std::unique_lock lock(core::runtime.mutex);
          core::runtime.traced_frame = frame;
        }
        held = frame != 1;
        traced_rays = core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get(), traced_rays, &held, {.history_frames = history_frames});
        CHECK("N4", traced_rays && request_sky.load() == (sky ? 1 : 0));
      }
      std::printf("Part 1h: a history of %.0f frames, %llu without the sky: held %d\n", history_frames, off, held ? 1 : 0);
      CHECK("N4", held == (off >= first_held));
    }
  }
  // Part 1i (Q1).
  struct NoSky {
    const char* name;
    bool path_tracing;
    bool sky_before;             // the paths' sky in the bounces before the misses, its row off from the first miss on
    bool bounce_off;             // the Light Bounce's row off in the misses
    std::array<float, 3> shown;  // frames 6 to 8: the traced frame shown, -1 the screen-space stand-in
  };
  for (const NoSky& play : {NoSky{"path traced", true, false, false, {5.f, 5.f, -1.f}}, NoSky{"ray traced", false, false, false, {5.f, 5.f, -1.f}},
                            NoSky{"the sky's row goes off", true, true, false, {-1.f, -1.f, -1.f}},
                            NoSky{"the Light Bounce goes off", true, false, true, {-1.f, -1.f, -1.f}}}) {
    start_again();
    {
      const std::unique_lock lock(core::runtime.mutex);
      core::runtime.lights_in_bounce = 0;
      core::runtime.bounced_lights.clear();
      if (play.sky_before) {
        core::runtime.path_frames = core::PATH_AMBIENT_FRAMES;
        core::runtime.bounced_frame = 0;
      }
    }
    clear_traced(-1.f);
    bool traced_rays = false;
    std::array<float, 3> shown = {};
    for (uint64_t frame = 1; frame <= 8; ++frame) {
      const bool miss = frame >= 6;
      twattila::rt_scene::Settings settings = {};
      settings.light_bounce = !(play.bounce_off && miss);
      settings.path_tracing = play.path_tracing;
      settings.path_ambient = play.sky_before && !miss;
      twattila::rt_scene::Update(settings);
      if (frame != 7) {
        const std::unique_lock lock(core::runtime.mutex);
        core::runtime.traced_frame = frame;
      }
      next_answer.store(miss ? Answer::REFUSE : Answer::TRACE);
      request_sky.store(-1);
      bool held = frame != 1;
      traced_rays = core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get(), traced_rays, &held);
      if (!traced_rays) clear_traced(-1.f);
      if (miss) {
        shown[frame - 6] = read_texel();
      } else {
        CHECK("Q1", traced_rays && request_sky.load() == (play.sky_before ? 1 : 0));
      }
    }
    std::printf("Part 1i: %s: the misses show %.0f %.0f %.0f\n", play.name, shown[0], shown[1], shown[2]);
    CHECK("Q1", shown == play.shown);
  }
  // Part 7 (P7, R-1652): the paths' sky and the game's, both or none, for the games whose own passes call TraceLightBounce.
  {
    enum class Order : uint8_t { SKY_FIRST, BOUNCE_FIRST };
    enum class Fault : uint8_t { NONE, NO_RESTART, SHOWS_NEW, ASKS_TRACE };
    struct Play {
      const char* name;
      Order order;
      uint32_t average;
      Fault fault;
      std::set<uint64_t> twice;
      std::set<uint64_t> dark;
    };
    const std::vector<Play> plays = {
        {"sky first, one denoiser", Order::SKY_FIRST, 1, Fault::NONE, {333, 393}, {}},
        {"sky first, our average", Order::SKY_FIRST, 24, Fault::NONE, {333, 393}, {}},
        {"bounce first, one denoiser", Order::BOUNCE_FIRST, 1, Fault::NONE, {}, {}},
        {"bounce first, our average", Order::BOUNCE_FIRST, 24, Fault::NONE, {}, {}},
        {"CONTROL sky first, no restart", Order::SKY_FIRST, 24, Fault::NO_RESTART, Frames({{333, 333}, {393, 393}, {450, 480}}),
         Frames({{152, 241}, {481, 563}})},
        {"CONTROL bounce first, no restart", Order::BOUNCE_FIRST, 24, Fault::NO_RESTART, Frames({{450, 479}}), Frames({{151, 241}, {480, 563}})},
        {"CONTROL the held frame shows the new bounce", Order::SKY_FIRST, 1, Fault::SHOWS_NEW, {151, 333, 393, 480}, {}},
        {"CONTROL the sky's passes ask for this frame's trace", Order::SKY_FIRST, 1, Fault::ASKS_TRACE, {300, 330, 331, 333, 393}, {}},
    };
    const std::set<uint64_t> no_trace = {300, 330, 331, 332};
    const std::set<uint64_t> refused_frames = {360, 390, 391, 392};
    for (const Play& play : plays) {
      start_again();
      {
        const std::unique_lock lock(core::runtime.mutex);
        core::runtime.lights_in_bounce = 0;
        core::runtime.bounced_lights.clear();
      }
      clear_traced(0.f);
      std::array<float, 701> sky_of = {};  // the paths' sky in the bounce traced in a frame (its texel holds the frame's number)
      bool traced_rays = false;
      bool history_sky = false;
      uint64_t resolved_frame = UINT64_MAX;
      uint32_t count = 0;
      float resolved = 0.f;
      std::set<uint64_t> twice;
      std::set<uint64_t> dark;
      for (uint64_t frame = 1; frame <= 700; ++frame) {
        twattila::rt_scene::Settings settings = {};
        settings.light_bounce = true;
        settings.path_tracing = true;
        settings.path_ambient = frame < 450 || frame > 479;
        twattila::rt_scene::Update(settings);
        const bool no_rays_here = no_trace.contains(frame);
        if (!no_rays_here) {
          const std::unique_lock lock(core::runtime.mutex);
          core::runtime.traced_frame = frame;
        }
        // The game's sky passes before the bounce (Divinity).
        bool game_sky = play.order == Order::BOUNCE_FIRST || !twattila::rt_scene::PathsReplaceAmbient()
                        || (play.fault == Fault::ASKS_TRACE && no_rays_here);
        const bool history_stands = resolved_frame + 1 == frame;
        bool held = history_stands;
        bool rays = false;
        next_answer.store(refused_frames.contains(frame) ? Answer::REFUSE : Answer::TRACE);
        request_sky.store(-1);
        if (play.order == Order::SKY_FIRST) {
          rays = core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get(), traced_rays, &held);
        } else {
          held = false;
          // Its bounce hangs on the frame's trace: no call without one.
          rays = !no_rays_here && core::TraceLightBounce(context.Get(), prepared.Get(), 1920, 1080, 2, traced.Get());
        }
        if (request_sky.load() == 1) sky_of[frame] = 1.f;
        traced_rays = rays;
        float shown = 0.f;
        if (rays) {
          bool paths_sky = false;
          {
            const std::shared_lock lock(core::runtime.mutex);
            paths_sky = core::runtime.path_ambient_on;
          }
          const bool history_continues = history_stands && (paths_sky == history_sky || play.fault == Fault::NO_RESTART);
          history_sky = paths_sky;
          const float texel = read_texel();
          CHECK("P7", texel >= 1.f && texel <= static_cast<float>(frame));
          const float light = sky_of[static_cast<size_t>(std::clamp(texel, 0.f, 700.f))];
          const float previous = resolved;
          count = std::min((history_continues ? count : 0u) + 1u, play.average);
          resolved = (count == 1 ? light : (previous + ((light - previous) / static_cast<float>(count))));
          resolved_frame = frame;
          shown = (held && play.fault != Fault::SHOWS_NEW ? previous : resolved);
          // The game's sky passes after the bounce (Expeditions).
          if (play.order == Order::BOUNCE_FIRST && paths_sky) game_sky = false;
        }
        if (frame < 149) continue;
        const float sky = (game_sky ? 1.f : 0.f) + shown;
        if (sky > 1.02f) twice.insert(frame);
        if (sky < 0.98f) dark.insert(frame);
      }
      std::printf("Part 7: %s\n", play.name);
      Print("P7 the sky twice", twice);
      Print("P7 too dark", dark);
      CHECK("P7", twice == play.twice && dark == play.dark);
    }
    start_again();
  }
  helper_stop.store(true);
  helper.join();
  settle("part 1b");
  Mark("part 1b done");

  // The bars.
  const auto at = [&](uint64_t frame) -> const Row& { return rows[frame]; };
  const std::set<uint64_t> ends = {560, 650, 950, 1050, 1150, 1250, 1350};  // an end on purpose: the row off, a new scene
  std::set<uint64_t> b1_frames;
  std::set<uint64_t> b1_violations;
  std::set<uint64_t> old_violations;
  std::set<uint64_t> kept;
  std::set<uint64_t> not_kept;
  std::set<uint64_t> held;
  std::set<uint64_t> post_not_pre;
  std::set<uint64_t> live_not_post;
  std::set<uint64_t> pre_not_post;
  std::set<uint64_t> sky_not_pre;
  std::set<uint64_t> dark_before;
  std::set<uint64_t> dark_after;
  std::set<uint64_t> game;
  std::set<uint64_t> lately_differs;
  uint64_t poison_seen = 0;
  uint64_t one_window_off = 0;
  uint64_t request_mismatches = 0;
  uint64_t sky_requests = 0;
  for (uint64_t frame = 1; frame <= LAST; ++frame) {
    const Row& row = at(frame);
    if (row.call && row.a != -1.f && row.post && frame - row.bounced <= core::PATHS_KEPT_FRAMES && frame + 1 <= LAST
        && !ends.contains(frame + 1)) {
      b1_frames.insert(frame);
      if (!at(frame + 1).pre) b1_violations.insert(frame);
      if (!at(frame + 1).old_pre) old_violations.insert(frame);
    }
    const bool miss = refused.contains(frame) || no_rays.contains(frame);
    if (miss && row.a != -1.f) kept.insert(frame);
    if (miss && row.a == -1.f) not_kept.insert(frame);
    if (row.held) held.insert(frame);
    if (row.post != row.pre) {
      post_not_pre.insert(frame);
      CHECK("R1", row.post);
    }
    if (row.call && row.live != row.post) live_not_post.insert(frame);
    if (row.pre && !row.post) pre_not_post.insert(frame);
    if (row.request != -1) {
      if ((row.request == 1) != row.on_post) ++request_mismatches;
      if (row.request == 1) ++sky_requests;
      if (row.request == 1 && !row.pre) sky_not_pre.insert(frame);
    }
    if (row.pre && row.a == -1.f) dark_before.insert(frame);
    if (row.post && row.a == -1.f) dark_after.insert(frame);
    if (frame > 151 && !row.pre) game.insert(frame);
    if (row.lately != row.old_lately) {
      lately_differs.insert(frame);
      CHECK("B10", row.lately);
    }
    if (row.a == POISON) ++poison_seen;
    if (row.ssao_out != row.pre || row.replaced != row.pre) ++one_window_off;
  }
  // The bars below are these values'; re-derive them with them. Their own bar name: a changed value (M24 / M25:
  // HeldAfterSkyFrames(19) 14 / 16) must die on the sets below, not on this pin.
  CHECK("PIN", core::PATHS_KEPT_FRAMES == 1);
  CHECK("PIN", core::HeldAfterSkyFrames(twattila::torch_pair::SunDraw{}.history_frames) == 15);
  std::printf("Part 1 (PATHS_KEPT_FRAMES %llu, HeldAfterSkyFrames(19) %llu):\n", core::PATHS_KEPT_FRAMES, core::HeldAfterSkyFrames(19.f));
  const std::set<uint64_t> expected_held = {151, 470, 521, 600, 800, 1365};
  Print("H1 held", held);
  CHECK("H1", held == expected_held);
  Print("R1 R_post off R_pre", post_not_pre);
  Print("R1 CONTROL the old live expression off R_post", live_not_post);
  CHECK("R1", post_not_pre == (std::set<uint64_t>{302, 353, 404, 541, 546, 901, 913, 970, 1070, 1170, 1264, 1466, 1567, 1665}));
  CHECK("R1", live_not_post == (std::set<uint64_t>{151, 470, 521, 600, 799, 800, 1365}));
  std::printf("  R2 requests whose RT_PATH_AMBIENT is not path_ambient_on: %llu\n", request_mismatches);
  Print("R2 CONTROL sky requests with R_pre false", sky_not_pre);
  CHECK("R2", request_mismatches == 0);
  std::set<uint64_t> expected_sky_not_pre = Frames({{352, 353}, {402, 404}, {452, 470}, {799, 800}, {912, 913}, {1452, 1466}, {1566, 1567}, {1664, 1665}});
  expected_sky_not_pre.insert({151, 302, 521, 541, 546, 600, 901, 970, 1070, 1170, 1264, 1365});
  CHECK("R2", sky_not_pre == expected_sky_not_pre && sky_not_pre.size() == 59);

  // R3: the 0.95 resolve (light_bounce_resolve.hlsli:90-104) over the rows, one texel, in units of the plain bounce P = 1
  // (the paths' sky S = 1 + 0.5; the screen-space raw P; a kept one the last traced raw). A cleared history takes the raw
  // with frames 1, else min(frames / (frames + 1), 0.95) of the history clamped to raw +- 0.1 raw (smooth) or not
  // (noisy / thin). Errors against S: before the trace (R_pre, the last history), the first standard draw (R_pre, the
  // bounce shown), the later draws (R_post, the bounce shown); shown = the last history on a held frame. Today: the old
  // live expression as R_post, never held.
  using Errors = std::vector<std::array<double, 3>>;
  const auto picture = [&](bool today, bool smooth, bool held_ignored) {
    constexpr double PLAIN = 1.0, SKY = 0.5, FULL = PLAIN + SKY;
    Errors errors(LAST + 1);
    bool has_history = false;
    double history = 0.0, frames = 0.0, last_raw = PLAIN;
    for (uint64_t frame = 1; frame <= LAST; ++frame) {
      const Row& row = at(frame);
      if (row.made) has_history = false;
      const double previous = (has_history ? history : 0.0);
      const bool traced_now = row.call && row.rays && row.a == static_cast<float>(frame);
      const bool kept_now = row.call && row.rays && !traced_now;
      if (traced_now) last_raw = ((row.request == 1) ? FULL : PLAIN);
      if (row.call) {
        const double raw = ((traced_now || kept_now) ? last_raw : PLAIN);
        if (has_history) {
          const double share = std::min(frames / (frames + 1.0), 0.95);
          const double width = (smooth ? 0.1 * raw : 1e30);
          history = raw + (std::clamp(history, raw - width, raw + width) - raw) * share;
          frames = std::min(frames + 1.0, 32.0);
        } else {
          history = raw;
          frames = 1.0;
          has_history = true;
        }
      }
      const bool hold = !today && !held_ignored && row.held;
      const double shown = ((hold || !row.call) ? previous : history);
      const auto ambient = [&](bool replacing) { return replacing ? 0.0 : SKY; };
      errors[frame] = {ambient(row.pre) + previous - FULL, ambient(row.pre) + shown - FULL,
                       ambient(today ? row.live : row.post) + shown - FULL};
    }
    return errors;
  };
  const auto flashes = [&](const Errors& errors, size_t kind) {
    std::set<uint64_t> frames;
    for (uint64_t frame = 2; frame < LAST; ++frame) {
      const double error = errors[frame][kind];
      if (error > std::max(errors[frame - 1][kind], errors[frame + 1][kind]) + 1e-6 && error > 1e-6) frames.insert(frame);
    }
    return frames;
  };
  std::set<uint64_t> expected_later = expected_held;
  expected_later.insert(799);
  for (const bool smooth : {true, false}) {
    const Errors fix = picture(false, smooth, false);
    const Errors today = picture(true, smooth, false);
    const Errors ignored = picture(false, smooth, true);
    std::array<std::set<uint64_t>, 3> differs;
    std::set<uint64_t> worse;
    std::set<uint64_t> brighter_first;
    std::set<uint64_t> control;
    for (uint64_t frame = 1; frame <= LAST; ++frame) {
      for (size_t kind = 0; kind < 3; ++kind) {
        if (std::abs(fix[frame][kind] - today[frame][kind]) > 1e-9) differs[kind].insert(frame);
        if (std::abs(fix[frame][kind]) > std::abs(today[frame][kind]) + 1e-9) worse.insert(frame);
      }
      if (fix[frame][1] > std::max(today[frame][1], 0.0) + 1e-9) brighter_first.insert(frame);
      if (std::abs(ignored[frame][1]) > std::abs(fix[frame][1]) + 1e-9) control.insert(frame);
    }
    std::set<uint64_t> new_flashes;
    for (size_t kind = 0; kind < 3; ++kind) {
      for (const uint64_t frame : flashes(fix, kind)) {
        if (!flashes(today, kind).contains(frame)) new_flashes.insert(frame);
      }
    }
    std::printf(" R3 %s:\n", smooth ? "smooth" : "noisy");
    Print("R3 before-trace draws off today's", differs[0]);
    Print("R3 first draws off today's", differs[1]);
    Print("R3 later draws off today's", differs[2]);
    Print("R3 |error| above today's", worse);
    Print("R3 first draws brighter than max(today's, 0)", brighter_first);
    Print("R3 flashes today lacks", new_flashes);
    Print("R3 CONTROL first draws worse with the held apply ignored", control);
    for (const uint64_t frame : expected_held) {
      std::printf("    %llu: first %+.3f (today %+.3f), later %+.3f (today %+.3f)\n", frame, fix[frame][1], today[frame][1],
                  fix[frame][2], today[frame][2]);
    }
    CHECK("R3", differs[0].empty() && differs[1] == expected_held && differs[2] == expected_later);
    CHECK("R3", worse.empty() && brighter_first.empty() && new_flashes.empty());
    CHECK("R3", control == expected_held);
  }

  std::printf("  R4 902 a %.0f, 912 a %.0f, 971 R_pre %d\n", at(902).a, at(912).a, at(971).pre ? 1 : 0);
  CHECK("R4", at(902).a == 901.f && at(912).a == -1.f && at(971).pre);
  for (const uint64_t frame : {913, 970, 1070, 1170, 1264, 1466, 1567, 1665}) {
    const Row& row = at(frame);
    std::printf("  R4 %llu: traced %d, sky request %d, R_pre %d, held %d\n", static_cast<uint64_t>(frame),
                row.a == static_cast<float>(frame) ? 1 : 0, row.request, row.pre ? 1 : 0, row.held ? 1 : 0);
    CHECK("R4", row.a == static_cast<float>(frame) && row.request == 1 && !row.pre && !row.held);
  }
  std::printf("  R5 sky requests %llu\n", sky_requests);
  CHECK("R5", sky_requests == 1239);

  Print("B1 frames' violations", b1_violations);
  Print("B1 CONTROL (the old window) violations", old_violations);
  const auto control_s1_s3 = std::ranges::count_if(old_violations, [](uint64_t frame) { return frame <= 352; });
  std::printf("  B1 frames %zu; CONTROL %lld in S1-S3, %zu in all\n", b1_frames.size(), static_cast<long long>(control_s1_s3),
              old_violations.size());
  CHECK("B1", b1_frames.size() == 1178 && b1_violations.empty());
  CHECK("B1", control_s1_s3 == 4 && old_violations == (std::set<uint64_t>{200, 250, 300, 350, 400, 450, 902, 910, 914, 916, 918, 1450}));
  Print("B2 kept", kept);
  Print("B2 not kept", not_kept);
  std::set<uint64_t> expected_kept = Frames({{300, 301}, {350, 351}, {400, 401}, {450, 451}, {910, 911}, {1450, 1451}});
  expected_kept.insert({200, 250, 570, 902, 914, 916, 918});
  CHECK("B2", kept == expected_kept && kept.size() == 19);
  for (const uint64_t frame : kept) {
    CHECK("B2", at(frame).a == static_cast<float>(at(frame).bounced));
  }
  std::set<uint64_t> expected_not_kept = Frames({{402, 403}, {452, 469}, {1452, 1465}});
  expected_not_kept.insert({352, 520, 540, 545, 799, 900, 912, 1566, 1664});
  CHECK("B2", not_kept == expected_not_kept && not_kept.size() == 43);
  std::printf("  B2 poison seen %llu\n", poison_seen);
  CHECK("B2", poison_seen == 0);
  Print("B3 dark before", dark_before);
  Print("B3 dark after", dark_after);
  CHECK("B3", pre_not_post.empty());
  CHECK("B3", dark_before == (std::set<uint64_t>{520, 540, 545, 900}));
  CHECK("B3", dark_after == dark_before);
  std::set<uint64_t> expected_game = Frames({{352, 353}, {402, 404}, {452, 470}, {560, 600}, {650, 800}, {912, 913}, {950, 970},
                                             {1050, 1070}, {1150, 1170}, {1250, 1264}, {1350, 1365}, {1452, 1466}, {1551, 1567},
                                             {1651, 1665}});
  expected_game.insert({302, 521, 541, 546, 901});
  std::printf("  B4 the game's ambient after W: %zu frames\n", game.size());
  CHECK("B4", game == expected_game && game.size() == 364);
  std::printf("  B5 frames GameSsaoOut or AmbientReplaced off R_pre: %llu\n", one_window_off);
  CHECK("B5", one_window_off == 0);
  std::printf("  B6 S10: rays %d, applied %llu, bounced %llu\n", at(900).rays ? 1 : 0, at(900).applied, at(900).bounced);
  CHECK("B6", !at(900).rays && at(900).applied == 899 && at(900).bounced == 899);
  std::printf("  B8 published answer mismatches %u (part 1), %u (with part 1b)\n", part1_mismatches, published_mismatches.load());
  CHECK("B8", published_mismatches.load() == 0);
  std::printf("  B9 frames whose bounced_frame is not the last traced one: %llu\n", b9_violations);
  CHECK("B9", b9_violations == 0);
  Print("B10 RaysBounceLately off the old rule", lately_differs);
  CHECK("B10", lately_differs == (std::set<uint64_t>{201, 251, 301, 351, 401, 451, 571, 903, 911, 915, 917, 919, 1451}));

  // R6, part 1b: the direct callers' request, R_pre and R_post as today's.
  uint64_t direct_request_mismatches = 0;
  uint64_t direct_pre_mismatches = 0;
  std::set<uint64_t> direct_live_not_post;
  for (uint64_t frame = 1; frame <= LAST; ++frame) {
    const Row& row = direct_rows[frame];
    if (row.request != -1 && (row.request == 1) != row.on_post) ++direct_request_mismatches;
    if (row.pre != row.old_start) ++direct_pre_mismatches;
    if (row.call && row.live != row.post) direct_live_not_post.insert(frame);
  }
  // (`held` is never written for them: the 6-argument call has none.)
  std::printf("Part 1b: request mismatches %llu, R_pre off the old frame-start expression %llu, B9 %llu\n",
              direct_request_mismatches, direct_pre_mismatches, direct_b9);
  Print("R6 R_post off the old live expression", direct_live_not_post);
  CHECK("R6", direct_request_mismatches == 0 && direct_pre_mismatches == 0);
  CHECK("R6", direct_live_not_post == (std::set<uint64_t>{799}));
  bridge.fence.Reset();
  bridge.rt_light = {};
  bridge.rt_bounce = {};
  bridge.shared = nullptr;

  // Part 2: a 4K G-buffer in the sun draw's formats (upfake: format-87 channels 1-3, the format-44 depth) at t0-t3, a
  // camera at b0 (view and inverse projection the identity).
  const auto gbuffer_channel = [&](const std::array<float, 4>& value) {
    ComPtr<ID3D11ShaderResourceView> view;
    const ComPtr<ID3D11Texture2D> texture = Texture(device.Get(), RENDER_WIDTH, RENDER_HEIGHT,
                                                    D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, DXGI_FORMAT_B8G8R8A8_UNORM);
    if (const ComPtr<ID3D11RenderTargetView> target = make_rtv(texture.Get()); target) {
      context->ClearRenderTargetView(target.Get(), value.data());
      device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
    }
    return view;
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer = {
      gbuffer_channel({0.5f, 0.5f, 1.f, 0.5f}),   // world normal (0, 0, 1) x 0.5 + 0.5
      gbuffer_channel({0.5f, 0.5f, 0.5f, 0.f}),   // albedo 0.25, metalness 0
      gbuffer_channel({0.f, 0.f, 0.f, 0.f}),
      nullptr};
  {
    const ComPtr<ID3D11Texture2D> depth = Texture(device.Get(), RENDER_WIDTH, RENDER_HEIGHT,
                                                  D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, DXGI_FORMAT_R24G8_TYPELESS);
    const D3D11_DEPTH_STENCIL_VIEW_DESC depth_view = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    const D3D11_SHADER_RESOURCE_VIEW_DESC depth_read = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
                                                        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    ComPtr<ID3D11DepthStencilView> depth_target;
    if (depth && SUCCEEDED(device->CreateDepthStencilView(depth.Get(), &depth_view, depth_target.GetAddressOf()))) {
      context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);
      device->CreateShaderResourceView(depth.Get(), &depth_read, gbuffer[3].GetAddressOf());
    }
  }
  // The leaning normals (calls 19 and 20, part 6): 15 degrees to +x and -x in turn, column by column.
  ComPtr<ID3D11ShaderResourceView> normals_view;
  {
    std::vector<uint32_t> leaning(size_t{RENDER_WIDTH} * RENDER_HEIGHT);
    for (size_t index = 0; index < leaning.size(); ++index) {
      leaning[index] = ((index & 1u) == 0u) ? 0x80A080FBu : 0x805F80FBu;  // B8G8R8A8: x 160 or 95, y 128, z 251
    }
    const D3D11_TEXTURE2D_DESC normal_desc = {.Width = RENDER_WIDTH, .Height = RENDER_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                              .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = {.Count = 1},
                                              .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA normal_data = {.pSysMem = leaning.data(), .SysMemPitch = RENDER_WIDTH * 4};
    ComPtr<ID3D11Texture2D> normals;
    CHECK("setup", SUCCEEDED(device->CreateTexture2D(&normal_desc, &normal_data, normals.GetAddressOf())));
    CHECK("setup", normals && SUCCEEDED(device->CreateShaderResourceView(normals.Get(), nullptr, normals_view.GetAddressOf())));
  }
  std::array<float, 4 * 32> camera_values = {};
  for (const size_t row : {size_t{1}, size_t{17}}) {  // view (c1-c4), inv_projection (c17-c20)
    for (size_t index = 0; index < 4; ++index) camera_values[(row + index) * 4 + index] = 1.f;
  }
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = sizeof(camera_values), .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA camera_data = {.pSysMem = camera_values.data()};
  ComPtr<ID3D11Buffer> camera;
  CHECK("setup", SUCCEEDED(device->CreateBuffer(&camera_desc, &camera_data, camera.GetAddressOf())));
  CHECK("setup", gbuffer[0] && gbuffer[1] && gbuffer[2] && gbuffer[3]);
  const std::array<ID3D11ShaderResourceView*, 4> gbuffer_views = {gbuffer[0].Get(), gbuffer[1].Get(), gbuffer[2].Get(), gbuffer[3].Get()};
  context->PSSetShaderResources(0, 4, gbuffer_views.data());
  context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
  // The light read back to RAM (0 bytes to disk): its texels' FNV-1a hash (bit-exact comparisons).
  const auto light_hash = [&](ID3D11Texture2D* light) {
    D3D11_TEXTURE2D_DESC desc = {};
    light->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    uint64_t hash = 14695981039346656037ull;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()))) return uint64_t{0};
    context->CopyResource(copy.Get(), light);
    if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return uint64_t{0};
    for (UINT y = 0; y < desc.Height; ++y) {
      const auto* row = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch);
      for (size_t index = 0; index < size_t{desc.Width} * 8; ++index) hash = (hash ^ row[index]) * 1099511628211ull;
    }
    context->Unmap(copy.Get(), 0);
    return hash;
  };

  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  // The stub: on rays calls `traced` filled with the call's number at STUB_DISTANCE; held at calls 13, 16, 20 and 22.
  bounce::SetRayTracedTrace([](ID3D11DeviceContext* native, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D* traced_target,
                               bool traced_kept, bool* held, const twattila::torch_pair::SunDraw&) {
    kept_args.push_back(traced_kept);
    held_inputs.push_back(*held);
    const size_t call = kept_args.size();
    const bool rays = call <= STUB_ANSWERS.size() && STUB_ANSWERS[call - 1];
    if (rays) {
      ComPtr<ID3D11Device> stub_device;
      native->GetDevice(stub_device.GetAddressOf());
      ComPtr<ID3D11RenderTargetView> view;
      if (SUCCEEDED(stub_device->CreateRenderTargetView(traced_target, nullptr, view.GetAddressOf()))) {
        const std::array<float, 4> colour = {static_cast<float>(call), static_cast<float>(call), static_cast<float>(call), STUB_DISTANCE};
        native->ClearRenderTargetView(view.Get(), colour.data());
      }
      *held = (call == 13 || call == 16 || call == 20 || call == 22 || call == 24);
    }
    return rays;
  });
  static const bounce::SunDraw SUN = {.standard = true};
  static const bounce::SunDraw OTHER_SUN = {.standard = false};
  // The game's sun draw state the apply draws again with (DrawAgain): a full-screen triangle's vertex shader (the
  // add-on's own) and topology, no input layout. Without them the draw had no vertex shader and no topology (the debug
  // layer's errors 341 / 362 / 365), which on the RTX 5090 logged nvlddmkm Event 153 (22:49:07, 22:50:05).
  ComPtr<ID3D11VertexShader> sun_vertex_shader;
  CHECK("setup", SUCCEEDED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr,
                                             sun_vertex_shader.GetAddressOf())));
  context->VSSetShader(sun_vertex_shader.Get(), nullptr, 0);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  CHECK("setup", bounce::internal::DIRECTIONAL_BUILT);  // calls 18-20 need Directional Light Bounce's shaders
  std::map<uint64_t, uint64_t> lights;
  std::map<uint64_t, float> texel_centres;
  std::map<uint64_t, uint64_t> other_draws;  // frames 17 and 18's non-standard draws (the frames after held 16)
  std::map<uint64_t, uint64_t> shown_looks;  // 12's, 19's and 21's histories given content, shown by a non-standard draw
  std::map<uint64_t, uint64_t> held_smoothed_sh;  // 22's and 24's denoised SH (Directional's direction)
  const auto sun_draw = [&](const bounce::SunDraw* draw) {
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = draw};
    bounce::OnSunDraw.template operator()<bounce::SunDraw>(command);
  };
  for (uint64_t call = 1; call <= STUB_ANSWERS.size(); ++call) {
    const UINT width = (call < 5 ? RENDER_WIDTH : 3200);
    const UINT height = (call < 5 ? RENDER_HEIGHT : 1800);
    const ComPtr<ID3D11Texture2D> light = Texture(device.Get(), width, height, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const ComPtr<ID3D11RenderTargetView> light_rtv = make_rtv(light.Get());
    CHECK("setup", light_rtv != nullptr);
    constexpr std::array<float, 4> GAME_LIGHT = {0.25f, 0.25f, 0.25f, 1.f};
    context->ClearRenderTargetView(light_rtv.Get(), GAME_LIGHT.data());
    auto& light_bounce = bounce::internal::runtime;
    light_bounce.settings.strength = 1.f;
    light_bounce.settings.scale = (call < 7 ? 2.f : 4.f);
    light_bounce.frame = (call < 17 ? call : call + 1);
    twattila::camera_cut::frame_cut.store(call == CUT_CALL);
    light_bounce.display_width = width;
    light_bounce.display_height = height;
    light_bounce.denoise = ((call >= 15 && call <= 17) || call >= 21);
    light_bounce.directional = bounce::internal::DIRECTIONAL_BUILT && call >= 18;
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
    // 17: a non-standard sun draw alone in frame 17 (the frame after a held one), then one in frame 18 before the
    // standard one (two frames after it, no standard draw between).
    if (call == 17) {
      for (const uint64_t frame : {uint64_t{17}, uint64_t{18}}) {
        light_bounce.frame = frame;
        sun_draw(&OTHER_SUN);
        other_draws[frame] = light_hash(light.Get());
        context->ClearRenderTargetView(light_rtv.Get(), GAME_LIGHT.data());
        context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
      }
    }
    // Directional's held look (20) needs pixels that face away from their block's mean: on one plane with one normal its gain is
    // 1, with the texels' trace normals bound or not (M30).
    const auto& call_normals = ((call == 19 || call == 20) ? normals_view : gbuffer[0]);
    context->PSSetShaderResources(0, 1, call_normals.GetAddressOf());
    sun_draw(&SUN);
    lights[call] = light_hash(light.Get());
    texel_centres[call] = light_bounce.settings.texel_centre;
    if (call == 22 || call == 24) {
      held_smoothed_sh[call] = light_hash(light_bounce.objects.denoised_sh.direction.texture.Get());
    }
    // 12, 19, 21 and 23 (screen-space: no bounce on this flat G-buffer): their resolved history (and Directional's, 23's
    // empty) given non-zero content, then a non-standard sun draw shows it (the look the held calls 13 and 20 must
    // repeat; 21's with the Denoiser off for that draw, the content itself, as `denoised` was smoothed before it came).
    if (call == 12 || call == 19 || call == 21 || call == 23) {
      auto& objects = light_bounce.objects;
      constexpr std::array<float, 4> SHOWN = {7.f, 7.f, 7.f, STUB_DISTANCE};
      constexpr std::array<float, 4> SHOWN_SH = {0.3f, 0.2f, 0.9f, 0.4f};
      constexpr std::array<float, 4> SHOWN_ZONAL = {2.f, 0.f, 0.f, 0.f};
      constexpr std::array<float, 4> EMPTY = {};
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context->ClearRenderTargetView(objects.history[objects.history_index].rtv.Get(), SHOWN.data());
      if (const auto& sh = objects.history_sh[objects.history_index]; sh.direction.rtv) {
        const std::array<float, 4>& direction = (call == 23 ? EMPTY : SHOWN_SH);
        const std::array<float, 4>& zonal = (call == 23 ? EMPTY : SHOWN_ZONAL);
        context->ClearRenderTargetView(sh.direction.rtv.Get(), direction.data());
        context->ClearRenderTargetView(sh.zonal.rtv.Get(), zonal.data());
      }
      context->ClearRenderTargetView(light_rtv.Get(), GAME_LIGHT.data());
      context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
      light_bounce.denoise = false;
      sun_draw(&OTHER_SUN);
      shown_looks[call] = light_hash(light.Get());
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
  }
  bounce::SetRayTracedTrace(nullptr);
  settle("part 2");
  Mark("part 2 done");
  std::printf("Part 2: the twattila caller's traced_kept over %zu calls:", kept_args.size());
  for (const bool asked : kept_args) std::printf(" %d", asked ? 1 : 0);
  std::printf("\n  its held inputs:");
  for (const bool stands : held_inputs) std::printf(" %d", stands ? 1 : 0);
  const auto same = [](uint64_t first, uint64_t second) { return (first == second) ? "same" : "differ"; };
  std::printf("\n  light 10 vs 11 %s; 12 vs 12's shown %s, 12's shown vs 13 %s, 13 vs 14 %s; 14 vs 15 %s, 15 vs 16 %s,"
              " 16 vs 17's other draw %s, 17's vs 18's other draw %s; 19 vs 19's shown %s, 19's shown vs 20 %s;"
              " 21 vs 21's shown %s, 22's smoothed SH vs 24's %s; texel_centre after 13 %.1f, 14 %.1f\n",
              same(lights[10], lights[11]), same(lights[12], shown_looks[12]), same(shown_looks[12], lights[13]),
              same(lights[13], lights[14]), same(lights[14], lights[15]), same(lights[15], lights[16]),
              same(lights[16], other_draws[17]), same(other_draws[17], other_draws[18]),
              same(lights[19], shown_looks[19]), same(shown_looks[19], lights[20]),
              same(lights[21], shown_looks[21]), same(held_smoothed_sh[22], held_smoothed_sh[24]),
              texel_centres[13], texel_centres[14]);
  CHECK("P2", kept_args == std::vector<bool>(KEPT_ARGS.begin(), KEPT_ARGS.end()));
  CHECK("P2", held_inputs == std::vector<bool>(HELD_INPUTS.begin(), HELD_INPUTS.end()));
  // Must differ (the controls: each look a held call repeats carries a bounce of its own).
  CHECK("P2", lights[11] != lights[10]);
  CHECK("P2", shown_looks[12] != lights[12] && lights[14] != lights[13]);
  CHECK("P2", lights[15] != lights[14]);
  CHECK("P2", shown_looks[19] != lights[19]);
  CHECK("P2", shown_looks[21] != lights[21]);
  // The held calls repeat the frame before's look bit-exact.
  CHECK("P2", lights[13] == shown_looks[12]);
  CHECK("P2", texel_centres[13] == 0.f && texel_centres[14] == 2.f);
  CHECK("P2", lights[16] == lights[15]);
  CHECK("P2", other_draws[17] != lights[16]);
  CHECK("P2", other_draws[18] == other_draws[17]);
  CHECK("P2", lights[20] == shown_looks[19]);
  CHECK("P2", held_smoothed_sh[22] != held_smoothed_sh[24]);

  // Part 4 (P4, the readout: d_r907_1209 10.6 / 10.13, RENODX_TW_BOUNCE_STEP=1 from run.ps1): a 4K R11G11B10 light of
  // neighbouring values in a checkerboard (1 and 1 + 1/64 in R and G, 1 + 1/32 in B: each 2 x 2 mean falls between two
  // of the format's steps) through the sun draw (screen-space, the stub off), read a frame later (Update). Its mean
  // must equal the light's own (read back, added in double) within 4 x STEP_RELATIVE; the old readout (the format's own
  // 1 x 1 level) was half a step off: 0.8 % in R and G, 1.6 % in B.
  if (!bounce::internal::step_readout) {
    std::printf("Part 4: skipped (RENODX_TW_BOUNCE_STEP unset: parts 1-2 ran on the player's path)\n");
  } else {
    constexpr uint64_t FRAME = 30;
    const DirectX::PackedVector::XMFLOAT3PK low(1.f, 1.f, 1.f);
    const DirectX::PackedVector::XMFLOAT3PK high(1.f + (1.f / 64.f), 1.f + (1.f / 64.f), 1.f + (1.f / 32.f));
    std::vector<uint32_t> board(size_t{RENDER_WIDTH} * RENDER_HEIGHT);
    for (UINT y = 0; y < RENDER_HEIGHT; ++y) {
      for (UINT x = 0; x < RENDER_WIDTH; ++x) {
        board[(size_t{y} * RENDER_WIDTH) + x] = (((x ^ y) & 1u) != 0u ? high : low).v;
      }
    }
    D3D11_TEXTURE2D_DESC light_desc = {.Width = RENDER_WIDTH, .Height = RENDER_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R11G11B10_FLOAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA board_data = {.pSysMem = board.data(), .SysMemPitch = RENDER_WIDTH * 4};
    ComPtr<ID3D11Texture2D> light;
    CHECK("setup", SUCCEEDED(device->CreateTexture2D(&light_desc, &board_data, light.GetAddressOf())));
    const ComPtr<ID3D11RenderTargetView> light_rtv = make_rtv(light.Get());
    CHECK("setup", light_rtv != nullptr);
    auto& light_bounce = bounce::internal::runtime;
    light_bounce.settings.scale = 2.f;
    light_bounce.frame = FRAME;
    light_bounce.display_width = RENDER_WIDTH;
    light_bounce.display_height = RENDER_HEIGHT;
    light_bounce.denoise = false;
    light_bounce.directional = false;
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(RENDER_WIDTH), .Height = static_cast<float>(RENDER_HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
    sun_draw(&SUN);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    // The light's own mean (after the apply, whatever it added).
    light_desc.Usage = D3D11_USAGE_STAGING;
    light_desc.BindFlags = 0;
    light_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> light_copy;
    std::array<double, 3> own = {};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK("setup", SUCCEEDED(device->CreateTexture2D(&light_desc, nullptr, light_copy.GetAddressOf())));
    context->CopyResource(light_copy.Get(), light.Get());
    if (SUCCEEDED(context->Map(light_copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      for (UINT y = 0; y < RENDER_HEIGHT; ++y) {
        const auto* row = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch);
        for (UINT x = 0; x < RENDER_WIDTH; ++x) {
          DirectX::PackedVector::XMFLOAT3PK texel;
          std::memcpy(&texel.v, row + (size_t{x} * 4), 4);
          DirectX::XMFLOAT3 value;
          DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&texel));
          own[0] += value.x;
          own[1] += value.y;
          own[2] += value.z;
        }
      }
      context->Unmap(light_copy.Get(), 0);
    }
    for (double& channel : own) {
      channel /= static_cast<double>(RENDER_WIDTH) * RENDER_HEIGHT;
    }
    light_bounce.frame = FRAME + 1;
    bounce::Update(nullptr, bounce::Sliders{});  // strength 0: no swapchain read; the readout, then its objects let go
    settle("part 4");
    const bounce::internal::StepMean& step = light_bounce.step_means[FRAME % bounce::internal::STEP_RING];
    std::printf("Part 4: the readout's frame %llu, mean %.9f %.9f %.9f; the light's own %.9f %.9f %.9f (step %.3g x the mean)\n",
                step.frame, step.mean[0], step.mean[1], step.mean[2], own[0], own[1], own[2], bounce::internal::STEP_RELATIVE);
    CHECK("P4", step.frame == FRAME && own[0] >= 1.0 && own[1] >= 1.0 && own[2] >= 1.0);
    for (size_t channel = 0; channel < own.size(); ++channel) {
      CHECK("P4", std::abs(step.mean[channel] - own[channel]) <= 4.0 * bounce::internal::STEP_RELATIVE * own[channel]);
    }
  }

  // Part 5 (P5): the Denoiser beside NRD: Update's setting (the row on), then two sun draws whose rays give a bounce or none.
  // Only a bounce of the rays that NRD cleans goes without our smoothing; the screen-space trace in their place keeps it.
  static bool part5_rays = false;
  static bool part5_held = false;
  bounce::SetRayTracedTrace([](ID3D11DeviceContext* native, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D* traced_target, bool, bool* held,
                               const twattila::torch_pair::SunDraw&) {
    *held = part5_rays && part5_held;
    ComPtr<ID3D11Device> stub_device;
    ComPtr<ID3D11RenderTargetView> view;
    native->GetDevice(stub_device.GetAddressOf());
    if (part5_rays && SUCCEEDED(stub_device->CreateRenderTargetView(traced_target, nullptr, view.GetAddressOf()))) {
      constexpr std::array<float, 4> COLOUR = {1.f, 1.f, 1.f, STUB_DISTANCE};
      native->ClearRenderTargetView(view.Get(), COLOUR.data());
    }
    return part5_rays;
  });
  for (const bool nrd : {false, true}) {
    for (const bool rays : {false, true}) {
      part5_rays = rays;
      auto& light_bounce = bounce::internal::runtime;
      auto& bridge = twattila::dlaa_bridge::bridge;
      bridge.nrd_bounce = nrd;
      bounce::Update(nullptr, bounce::Sliders{.strength = 0.f, .denoise = 1.f});
      const ComPtr<ID3D11Texture2D> light = Texture(device.Get(), RENDER_WIDTH, RENDER_HEIGHT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
      const ComPtr<ID3D11RenderTargetView> light_rtv = make_rtv(light.Get());
      light_bounce.settings.strength = 1.f;
      light_bounce.settings.scale = 2.f;
      light_bounce.display_width = RENDER_WIDTH;
      light_bounce.display_height = RENDER_HEIGHT;
      light_bounce.directional = false;
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(RENDER_WIDTH), .Height = static_cast<float>(RENDER_HEIGHT), .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      constexpr std::array<float, 4> UNTOUCHED = {9.f, 9.f, 9.f, 9.f};
      uint64_t untouched = 0;
      for (int draw = 0; draw < 2; ++draw) {
        ++light_bounce.frame;
        context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
        sun_draw(&SUN);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        // Made by the first frame that draws it: never under NRD's bounce of the rays, where the test's own stands in.
        CHECK("P5", (light_bounce.objects.denoised.rtv != nullptr) == !(nrd && rays) || draw != 0);
        if (!light_bounce.objects.denoised.rtv) {
          D3D11_TEXTURE2D_DESC traced = {};
          light_bounce.objects.traced.texture->GetDesc(&traced);
          CHECK("setup", twattila::frame_history::MakeTarget(device.Get(), traced.Width, traced.Height, traced.Format, &light_bounce.objects.denoised));
        }
        if (draw == 0 && light_bounce.objects.denoised.rtv) {
          context->ClearRenderTargetView(light_bounce.objects.denoised.rtv.Get(), UNTOUCHED.data());
          untouched = light_hash(light_bounce.objects.denoised.texture.Get());
        }
      }
      const bool smoothed = light_hash(light_bounce.objects.denoised.texture.Get()) != untouched;
      std::printf("Part 5: NRD %d, the rays' bounce %d: smoothed %d\n", nrd ? 1 : 0, rays ? 1 : 0, smoothed ? 1 : 0);
      CHECK("P5", smoothed == !(nrd && rays));
      // P5L: what the light shows. The smoothed target given two contents, a second sun draw of the same frame after each: apart
      // exactly where the smoothed bounce is shown.
      const auto shows_smoothed = [&] {
        std::array<uint64_t, 2> looks = {};
        for (size_t look = 0; look < looks.size(); ++look) {
          const float value = (look == 0) ? 3.f : 9.f;
          const std::array<float, 4> content = {value, value, value, STUB_DISTANCE};
          constexpr std::array<float, 4> GAME_LIGHT = {0.25f, 0.25f, 0.25f, 1.f};
          context->OMSetRenderTargets(0, nullptr, nullptr);
          context->ClearRenderTargetView(light_bounce.objects.denoised.rtv.Get(), content.data());
          context->ClearRenderTargetView(light_rtv.Get(), GAME_LIGHT.data());
          context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
          sun_draw(&OTHER_SUN);
          context->OMSetRenderTargets(0, nullptr, nullptr);
          looks[look] = light_hash(light.Get());
        }
        return looks[0] != looks[1];
      };
      const bool shown = shows_smoothed();
      std::printf("  the light shows the smoothed bounce: %d\n", shown ? 1 : 0);
      CHECK("P5L", shown == !(nrd && rays));
      // P5H: a held frame of the rays after this cell's last draw shows that draw's bounce: smoothed as that one was.
      part5_rays = true;
      part5_held = true;
      context->ClearRenderTargetView(light_bounce.objects.denoised.rtv.Get(), UNTOUCHED.data());
      ++light_bounce.frame;
      context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
      sun_draw(&SUN);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      const bool held_smoothed = light_hash(light_bounce.objects.denoised.texture.Get()) != untouched;
      part5_held = false;
      std::printf("  a held frame after it: smoothed %d, held_frame %d\n", held_smoothed ? 1 : 0, light_bounce.objects.held_frame == light_bounce.frame ? 1 : 0);
      CHECK("P5H", light_bounce.objects.held_frame == light_bounce.frame && held_smoothed == !(nrd && rays));
    }
  }
  twattila::dlaa_bridge::bridge.nrd_bounce = false;
  settle("part 5");

  // Part 6 (P6): part 5's stub stays installed, as rt_scene::Install leaves its hook. The leaning normals: a 2 x 2 block's mean
  // faces the camera, its top-left pixel's does not.
  {
    const ComPtr<ID3D11Texture2D> light = Texture(device.Get(), RENDER_WIDTH, RENDER_HEIGHT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const ComPtr<ID3D11RenderTargetView> light_rtv = make_rtv(light.Get());
    auto& light_bounce = bounce::internal::runtime;
    light_bounce.settings.strength = 1.f;
    light_bounce.settings.scale = 2.f;
    light_bounce.display_width = RENDER_WIDTH;
    light_bounce.display_height = RENDER_HEIGHT;
    light_bounce.directional = bounce::internal::DIRECTIONAL_BUILT;
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(RENDER_WIDTH), .Height = static_cast<float>(RENDER_HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->PSSetShaderResources(0, 1, normals_view.GetAddressOf());
    // The first frame of each stretch still has the other's normal: the second is read.
    for (const bool rays : {false, true, false}) {
      part5_rays = rays;
      for (int draw = 0; draw < 2; ++draw) {
        ++light_bounce.frame;
        context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
        sun_draw(&SUN);
        context->OMSetRenderTargets(0, nullptr, nullptr);
      }
      // The prepared geometry's middle texel: its normal's octahedral x (y's low 16 bits), 32767.5 facing the camera.
      const D3D11_TEXTURE2D_DESC texel_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_UINT,
                                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      const D3D11_BOX middle = {.left = RENDER_WIDTH / 4, .top = RENDER_HEIGHT / 4, .front = 0,
                                .right = (RENDER_WIDTH / 4) + 1, .bottom = (RENDER_HEIGHT / 4) + 1, .back = 1};
      ComPtr<ID3D11Texture2D> texel;
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      float lean = -1.f;
      CHECK("setup", light_bounce.objects.prepared_geometry.texture && SUCCEEDED(device->CreateTexture2D(&texel_desc, nullptr, texel.GetAddressOf())));
      if (texel && light_bounce.objects.prepared_geometry.texture) {
        context->CopySubresourceRegion(texel.Get(), 0, 0, 0, 0, light_bounce.objects.prepared_geometry.texture.Get(), 0, &middle);
        if (SUCCEEDED(context->Map(texel.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
          lean = static_cast<float>(static_cast<const uint32_t*>(mapped.pData)[1] & 0xFFFFu) - 32767.5f;
          context->Unmap(texel.Get(), 0);
        }
      }
      std::printf("Part 6: the rays %d: the prepared normal's x %.1f steps off the camera's direction\n", rays ? 1 : 0, lean);
      CHECK("P6", light_bounce.objects.sh_traced == !rays);
      CHECK("P6", rays ? (std::abs(lean - 6806.f) < 64.f) : (std::abs(lean) < 64.f));
    }
    light_bounce.directional = false;
    context->PSSetShaderResources(0, 1, gbuffer[0].GetAddressOf());
  }
  settle("part 6");

  // Part 8 (P8): part 5's stub goes on, now with a bounce of its own resolved at the render pixels where `resolved` holds one.
  {
    static ComPtr<ID3D11ShaderResourceView> resolved;
    bounce::internal::resolved_bounce.store([] { return resolved; });
    constexpr std::array<float, 4> GAME_LIGHT = {0.25f, 0.25f, 0.25f, 1.f};
    constexpr std::array<float, 4> OLD = {7.f, 7.f, 7.f, STUB_DISTANCE};
    constexpr std::array<float, 4> RESOLVED = {3.f, 3.f, 3.f, -STUB_DISTANCE};  // w below 0: resolved (light_bounce_apply.hlsli)
    constexpr std::array<float, 4> EMPTY = {};
    const ComPtr<ID3D11Texture2D> resolved_texture = Texture(device.Get(), RENDER_WIDTH, RENDER_HEIGHT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const ComPtr<ID3D11RenderTargetView> resolved_rtv = make_rtv(resolved_texture.Get());
    ComPtr<ID3D11ShaderResourceView> resolved_view;
    CHECK("setup", resolved_rtv && SUCCEEDED(device->CreateShaderResourceView(resolved_texture.Get(), nullptr, resolved_view.GetAddressOf())));
    context->ClearRenderTargetView(resolved_rtv.Get(), RESOLVED.data());
    const ComPtr<ID3D11Texture2D> light = Texture(device.Get(), RENDER_WIDTH, RENDER_HEIGHT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const ComPtr<ID3D11RenderTargetView> light_rtv = make_rtv(light.Get());
    auto& light_bounce = bounce::internal::runtime;
    auto& objects = light_bounce.objects;
    light_bounce.settings.strength = 1.f;
    light_bounce.settings.scale = 2.f;
    light_bounce.display_width = RENDER_WIDTH;
    light_bounce.display_height = RENDER_HEIGHT;
    light_bounce.denoise = false;
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(RENDER_WIDTH), .Height = static_cast<float>(RENDER_HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    const auto look_of = [&](const bounce::SunDraw* draw) {
      context->ClearRenderTargetView(light_rtv.Get(), GAME_LIGHT.data());
      context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
      sun_draw(draw);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return light_hash(light.Get());
    };
    // A frame's standard draw: the rays' bounce or none, held, resolved.
    const auto frame_of = [&](bool rays, bool held, bool at_pixels) {
      ++light_bounce.frame;
      part5_rays = rays;
      part5_held = held;
      resolved = (at_pixels ? resolved_view : nullptr);
      return look_of(&SUN);
    };
    frame_of(true, false, true);  // A
    context->ClearRenderTargetView(objects.history[objects.history_index].rtv.Get(), OLD.data());
    const uint64_t stand_in = frame_of(false, false, false);  // B
    D3D11_TEXTURE2D_DESC history_desc = {};
    objects.history[0].texture->GetDesc(&history_desc);
    const ComPtr<ID3D11Texture2D> empty = Texture(device.Get(), history_desc.Width, history_desc.Height, D3D11_BIND_RENDER_TARGET, history_desc.Format);
    const ComPtr<ID3D11RenderTargetView> empty_rtv = make_rtv(empty.Get());
    CHECK("setup", empty_rtv != nullptr);
    context->ClearRenderTargetView(empty_rtv.Get(), EMPTY.data());
    const bool emptied = light_hash(objects.history[objects.history_index ^ 1].texture.Get()) == light_hash(empty.Get());
    // B's own history given content (this flat G-buffer has no screen-space bounce), shown by a non-standard draw.
    context->ClearRenderTargetView(objects.history[objects.history_index].rtv.Get(), OLD.data());
    const uint64_t shown = look_of(&OTHER_SUN);
    const uint64_t held_look = frame_of(true, true, false);      // C
    const uint64_t resolved_look = frame_of(true, false, true);  // D
    std::printf("Part 8: the history behind a resolved bounce empty %d; the held frame shows the stand-in's look %d, the next one its own bounce %d (texel_centre %.1f)\n",
                emptied ? 1 : 0, (held_look == shown) ? 1 : 0, (resolved_look != held_look) ? 1 : 0, objects.texel_centre);
    CHECK("P8", emptied);
    CHECK("P8", shown != stand_in);  // a look of its own
    CHECK("P8", held_look == shown);
    CHECK("P8", resolved_look != held_look && objects.texel_centre < 0.f);
    resolved = nullptr;
    part5_held = false;
  }
  bounce::SetRayTracedTrace(nullptr);
  settle("part 8");

  if (failures != 0) {
    std::printf("BOUNCE KEPT FAIL (%d)\n", failures);
    return 1;
  }
  std::printf("BOUNCE KEPT PASS\n");
  return 0;
}
