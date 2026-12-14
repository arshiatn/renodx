// twattila/rt_core.hpp's kept Light Bounce (R-052: design d_r052_1207, fix round r052c_1207): a missed rays' bounce keeps
// the caller's last one (TraceLightBounce `traced_kept`), and within PATHS_KEPT_FRAMES (1 = the helper's
// PATH_KEEP_LIGHT_FRAMES 2, minus 1) of the last trace counts as the paths' (applied_bounce_frame), so the frame after a
// miss keeps the paths' ambient (no flash of the game's). On the GPU at 4K (render 3840 x 2160, a Half bounce 1920 x
// 1080 RGBA16F; -Warp in run.ps1: WARP).
// Part 1: the real rt_scene::Update, TraceLightBounce, PathsReplaceAmbientNow, RaysBounceLately, ao_skip::GameSsaoOut
// and rt_scene::AmbientReplaced (RENODX_TW_STATE_CHECK=1) over a fake helper on this process's own thread: TRACE clears
// rt_bounce to the frame's number and answers evaluated 1, REFUSE clears it to the poison 4096 (exact in fp16) and
// answers evaluated 0 (the helper writing on a refused request); never steady. A caller stand-in: its own `traced`
// texture and `traced_rays` flag (the real callers' lines: part 2 and run.ps1's static bars), A(F) its texel (960, 540)
// after the frame (-1: the screen-space stand-in). Frames 1-949 (frame 0 never traced; W = 151 the warm-up's last).
//   S1 200 REFUSE. S2 250 no rays this frame (traced_frame != frame). S3 300-301 REFUSE (the counted keep, then the
//   uncounted one); 350 REFUSE, 351 no rays, 352 REFUSE (the third miss: not kept). S4 400-403 REFUSE. S5 450-469 REFUSE.
//   S6 520 the caller's target made again (flag false, cleared to 0), REFUSE. S11 540 the bounce 1600 x 900 (the render
//   scale), REFUSE; 541 on traced at 1600 x 900; 545 REFUSE at scale 3 (the scale alone differs). S7 560-599
//   Path-Traced Ambient off, 570 REFUSE, 600 on again. S8 650 a new helper scene (W2 = 799). S0 799 REFUSE (the
//   warm-up's last frame). S10 900 REFUSE through the direct callers' 6-argument call (traced_kept false).
// Bars (from the rules before data; model r052_model.py in the fix round's scratch):
//   B1 every frame F whose output is the rays' (A != -1), R_post(F), F - bounced_frame <= PATHS_KEPT_FRAMES, F + 1 <= 949
//      and F + 1 not 560 / 650 (an end on purpose): R_pre(F + 1). 577 frames, 0 violations. CONTROL (the old window,
//      bounced_frame + 1 >= frame): violated at 4 in S1-S3 {200, 250, 300, 350} and 6 in all (+400, 450); the run fails
//      unless those counts are seen.
//   B2 kept {200, 250, 300, 301, 350, 351, 400, 401, 450, 451}: A = the last traced frame's number, 10 of 10; misses not
//      kept {352, 402-403, 452-469, 520, 540, 545, 570, 799, 900}: A = -1, 27 of 27; the poison seen: 0.
//   B3 R_pre implies R_post; switch-on {!R_pre, R_post} = {151, 302, 353, 404, 470, 521, 541, 546, 600, 799, 800, 901};
//      dark before {R_pre, A = -1} = {520, 540, 545, 900}; dark after {R_post, A = -1} = {520, 540, 545, 799, 900}.
//   B4 the game's ambient after W {F > 151, !R_pre} = 302; 352-353; 402-404; 452-470; 521; 541; 546; 560-600; 650-800;
//      901: 221 frames.
//   B5 GameSsaoOut == AmbientReplaced == R_pre at every frame.
//   B6 S10 returns false; then applied_bounce_frame == bounced_frame == 899.
//   B8 0 "published answer" mismatches (AmbientReplaced before and after each bounce).
//   B9 bounced_frame is the last traced frame at every frame (a keep leaves it).
//   B10 RaysBounceLately before the bounce (Torch and Fire Light in the Light Bounce's window) differs from the old rule
//      (bounced_frame + 1 == frame) at exactly {201, 251, 301, 351, 401, 451}, true there.
// Part 2: the twattila caller (light_bounce.hpp OnSunDraw, a mock command list, a 4K light buffer, a stub trace) hands
// `traced_kept`: false first, true after a rays frame, false after a screen-space one, false after a new light buffer
// (3200 x 1800) and after a new scale (Bounce Resolution 2 -> 4): 9 calls as KEPT_ARGS.
// Ryse's caller: run.ps1's static bars only.
#include <windows.h>

#include <DirectXPackedVector.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <thread>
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
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

constexpr uint64_t LAST = 949;
constexpr UINT RENDER_WIDTH = 3840;
constexpr UINT RENDER_HEIGHT = 2160;
constexpr float POISON = 4096.f;  // fp16 holds it exactly (9999 would be stored as 10000)
constexpr std::array<bool, 9> STUB_ANSWERS = {true, false, true, true, true, true, false, true, true};
constexpr std::array<bool, 9> KEPT_ARGS = {false, true, false, true, false, true, false, false, true};

enum class Answer : uint8_t { TRACE, REFUSE };
std::atomic<Answer> next_answer = Answer::TRACE;
std::vector<bool> kept_args;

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

ComPtr<ID3D11Texture2D> Texture(ID3D11Device* device, UINT width, UINT height, UINT bind) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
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
    CHECK(drained == S_OK && removed == S_OK);
    if (info_queue == nullptr) return;
    uint64_t messages = 0;
    uint64_t unbound_writes = 0;
    for (UINT64 index = 0; index < info_queue->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      info_queue->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      if (FAILED(info_queue->GetMessage(index, message, &size)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      // The Light Bounce apply writes SV_Target1 (A6's export, bound in pass dump frames only): with nothing at RT1 the
      // write is discarded, which is legal (D3D11.3 4.1.6) and only this warning. Counted apart, not a failure.
      if (message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET) {
        ++unbound_writes;
        continue;
      }
      ++messages;
      std::printf("  debug layer (severity %d, id %d): %.*s\n", static_cast<int>(message->Severity), static_cast<int>(message->ID),
                  static_cast<int>(message->DescriptionByteLength), message->pDescription);
    }
    info_queue->ClearStoredMessages();
    std::printf("  %s: debug layer corruptions / errors / warnings %llu (writes to an unbound target, not counted: %llu)\n", part,
                messages, unbound_writes);
    CHECK(messages == 0);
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
    std::set<uint64_t> frames = Frames({{400, 403}, {450, 469}});
    frames.insert({200, 300, 301, 350, 352, 520, 540, 545, 570, 799, 900});
    return frames;
  }();
  const std::set<uint64_t> no_rays = {250, 351};
  const auto read_texel = [&] {
    const D3D11_BOX texel = {.left = 960, .top = 540, .front = 0, .right = 961, .bottom = 541, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, traced.Get(), 0, &texel);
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
    bool pre = false;      // R_pre: PathsReplaceAmbientNow before the bounce
    bool post = false;     // R_post: after it
    bool old_pre = false;  // the old window (bounced_frame + 1 >= frame) before the bounce
    bool lately = false;   // RaysBounceLately before the bounce
    bool old_lately = false;
    bool ssao_out = false;
    bool replaced = false;
    bool rays = false;
    float a = 0.f;
    uint64_t bounced = UINT64_MAX;
    uint64_t applied = UINT64_MAX;
  };
  std::vector<Row> rows(LAST + 1);
  bool traced_rays = false;
  uint64_t last_traced = UINT64_MAX;
  uint64_t b9_violations = 0;
  clear_traced(0.f);
  for (uint64_t frame = 1; frame <= LAST; ++frame) {
    if (frame == 650) ++shared.rt_device;
    twattila::rt_scene::Settings settings = {};
    settings.light_bounce = true;
    settings.path_tracing = true;
    settings.path_ambient = !(frame >= 560 && frame < 600);
    twattila::rt_scene::Update(settings);
    Row& row = rows[frame];
    {
      const std::unique_lock lock(core::runtime.mutex);
      CHECK(core::runtime.frame == frame);
      if (!no_rays.contains(frame)) core::runtime.traced_frame = frame;  // as Trace would
      row.pre = core::PathsReplaceAmbientNow();
      row.old_pre = settings.path_ambient && core::runtime.path_ambient_on && core::runtime.bounced_frame != UINT64_MAX
                    && core::runtime.bounced_frame + 1 >= frame;
      row.lately = core::RaysBounceLately();
      row.old_lately = core::runtime.bounced_frame + 1 == frame;
    }
    row.ssao_out = twattila::ao_skip::GameSsaoOut();
    row.replaced = twattila::rt_scene::AmbientReplaced();
    // The caller stand-in: its target made again at 520; its bounce's texels and scale (the render scale at 540, the
    // scale alone at 545).
    if (frame == 520) {
      clear_traced(0.f);
      traced_rays = false;
    }
    const UINT width = (frame < 540 ? 1920 : 1600);
    const UINT height = (frame < 540 ? 1080 : 900);
    const UINT scale = (frame == 545 ? 3 : 2);
    next_answer.store(refused.contains(frame) ? Answer::REFUSE : Answer::TRACE);
    if (frame == 900) {
      row.rays = core::TraceLightBounce(context.Get(), prepared.Get(), width, height, scale, traced.Get());
    } else {
      row.rays = core::TraceLightBounce(context.Get(), prepared.Get(), width, height, scale, traced.Get(), traced_rays);
    }
    traced_rays = row.rays;
    if (!row.rays) clear_traced(-1.f);
    row.a = read_texel();
    {
      const std::unique_lock lock(core::runtime.mutex);
      row.post = core::PathsReplaceAmbientNow();
      row.bounced = core::runtime.bounced_frame;
      row.applied = core::runtime.applied_bounce_frame;
    }
    twattila::rt_scene::AmbientReplaced();
    if (row.rays && row.a == static_cast<float>(frame)) last_traced = frame;
    if (row.bounced != last_traced) ++b9_violations;
  }
  helper_stop.store(true);
  helper.join();
  settle("part 1");
  Mark("part 1 done");

  // The bars.
  const auto at = [&](uint64_t frame) -> const Row& { return rows[frame]; };
  std::set<uint64_t> b1_frames;
  std::set<uint64_t> b1_violations;
  std::set<uint64_t> old_violations;
  std::set<uint64_t> kept;
  std::set<uint64_t> not_kept;
  std::set<uint64_t> switch_on;
  std::set<uint64_t> pre_not_post;
  std::set<uint64_t> dark_before;
  std::set<uint64_t> dark_after;
  std::set<uint64_t> game;
  std::set<uint64_t> lately_differs;
  uint64_t poison_seen = 0;
  uint64_t one_window_off = 0;
  for (uint64_t frame = 1; frame <= LAST; ++frame) {
    const Row& row = at(frame);
    if (row.a != -1.f && row.post && frame - row.bounced <= core::PATHS_KEPT_FRAMES && frame + 1 <= LAST && frame + 1 != 560
        && frame + 1 != 650) {
      b1_frames.insert(frame);
      if (!at(frame + 1).pre) b1_violations.insert(frame);
      if (!at(frame + 1).old_pre) old_violations.insert(frame);
    }
    const bool miss = refused.contains(frame) || no_rays.contains(frame);
    if (miss && row.a != -1.f) kept.insert(frame);
    if (miss && row.a == -1.f) not_kept.insert(frame);
    if (!row.pre && row.post) switch_on.insert(frame);
    if (row.pre && !row.post) pre_not_post.insert(frame);
    if (row.pre && row.a == -1.f) dark_before.insert(frame);
    if (row.post && row.a == -1.f) dark_after.insert(frame);
    if (frame > 151 && !row.pre) game.insert(frame);
    if (row.lately != row.old_lately) {
      lately_differs.insert(frame);
      CHECK(row.lately);
    }
    if (row.a == POISON) ++poison_seen;
    if (row.ssao_out != row.pre || row.replaced != row.pre) ++one_window_off;
  }
  CHECK(core::PATHS_KEPT_FRAMES == 1);  // the bars below are this value's; re-derive them with it
  std::printf("Part 1 (PATHS_KEPT_FRAMES %llu):\n", core::PATHS_KEPT_FRAMES);
  Print("B1 frames' violations", b1_violations);
  Print("B1 CONTROL (the old window) violations", old_violations);
  const auto control_s1_s3 = std::ranges::count_if(old_violations, [](uint64_t frame) { return frame <= 352; });
  std::printf("  B1 frames %zu; CONTROL %lld in S1-S3, %zu in all\n", b1_frames.size(), static_cast<long long>(control_s1_s3),
              old_violations.size());
  CHECK(b1_frames.size() == 577 && b1_violations.empty());
  CHECK(control_s1_s3 == 4 && old_violations == (std::set<uint64_t>{200, 250, 300, 350, 400, 450}));
  Print("B2 kept", kept);
  Print("B2 not kept", not_kept);
  CHECK(kept == (std::set<uint64_t>{200, 250, 300, 301, 350, 351, 400, 401, 450, 451}));
  for (const uint64_t frame : kept) {
    CHECK(at(frame).a == static_cast<float>(at(frame).bounced));
  }
  std::set<uint64_t> expected_not_kept = Frames({{402, 403}, {452, 469}});
  expected_not_kept.insert({352, 520, 540, 545, 570, 799, 900});
  CHECK(not_kept == expected_not_kept && not_kept.size() == 27);
  std::printf("  B2 poison seen %llu\n", poison_seen);
  CHECK(poison_seen == 0);
  Print("B3 switch-on", switch_on);
  Print("B3 dark before", dark_before);
  Print("B3 dark after", dark_after);
  CHECK(pre_not_post.empty());
  CHECK(switch_on == (std::set<uint64_t>{151, 302, 353, 404, 470, 521, 541, 546, 600, 799, 800, 901}));
  CHECK(dark_before == (std::set<uint64_t>{520, 540, 545, 900}));
  CHECK(dark_after == (std::set<uint64_t>{520, 540, 545, 799, 900}));
  std::set<uint64_t> expected_game = Frames({{352, 353}, {402, 404}, {452, 470}, {560, 600}, {650, 800}});
  expected_game.insert({302, 521, 541, 546, 901});
  std::printf("  B4 the game's ambient after W: %zu frames\n", game.size());
  CHECK(game == expected_game && game.size() == 221);
  std::printf("  B5 frames GameSsaoOut or AmbientReplaced off R_pre: %llu\n", one_window_off);
  CHECK(one_window_off == 0);
  std::printf("  B6 S10: rays %d, applied %llu, bounced %llu\n", at(900).rays ? 1 : 0, at(900).applied, at(900).bounced);
  CHECK(!at(900).rays && at(900).applied == 899 && at(900).bounced == 899);
  std::printf("  B8 published answer mismatches %u\n", published_mismatches.load());
  CHECK(published_mismatches.load() == 0);
  std::printf("  B9 frames whose bounced_frame is not the last traced one: %llu\n", b9_violations);
  CHECK(b9_violations == 0);
  Print("B10 RaysBounceLately off the old rule", lately_differs);
  CHECK(lately_differs == (std::set<uint64_t>{201, 251, 301, 351, 401, 451}));
  bridge.fence.Reset();
  bridge.rt_light = {};
  bridge.rt_bounce = {};
  bridge.shared = nullptr;

  // Part 2.
  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  bounce::SetRayTracedTrace([](ID3D11DeviceContext*, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D*, bool traced_kept) {
    kept_args.push_back(traced_kept);
    return kept_args.size() <= STUB_ANSWERS.size() && STUB_ANSWERS[kept_args.size() - 1];
  });
  static const bounce::SunDraw SUN = {.standard = true};
  // The game's sun draw state the apply draws again with (DrawAgain): a full-screen triangle's vertex shader (the
  // add-on's own) and topology, no input layout. Without them the draw had no vertex shader and no topology (the debug
  // layer's errors 341 / 362 / 365), which on the RTX 5090 logged nvlddmkm Event 153 (22:49:07, 22:50:05).
  ComPtr<ID3D11VertexShader> sun_vertex_shader;
  CHECK(SUCCEEDED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr,
                                             sun_vertex_shader.GetAddressOf())));
  context->VSSetShader(sun_vertex_shader.Get(), nullptr, 0);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  for (uint64_t call = 1; call <= STUB_ANSWERS.size(); ++call) {
    const UINT width = (call < 5 ? RENDER_WIDTH : 3200);
    const UINT height = (call < 5 ? RENDER_HEIGHT : 1800);
    const ComPtr<ID3D11Texture2D> light = Texture(device.Get(), width, height, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const ComPtr<ID3D11RenderTargetView> light_rtv = make_rtv(light.Get());
    CHECK(light_rtv != nullptr);
    auto& light_bounce = bounce::internal::runtime;
    light_bounce.settings.strength = 1.f;
    light_bounce.settings.scale = (call < 7 ? 2.f : 4.f);
    light_bounce.frame = call;
    light_bounce.display_width = width;
    light_bounce.display_height = height;
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, light_rtv.GetAddressOf(), nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
    bounce::OnSunDraw.template operator()<bounce::SunDraw>(command);
    context->OMSetRenderTargets(0, nullptr, nullptr);
  }
  bounce::SetRayTracedTrace(nullptr);
  settle("part 2");
  Mark("part 2 done");
  std::printf("Part 2: the twattila caller's traced_kept over %zu calls:", kept_args.size());
  for (const bool asked : kept_args) std::printf(" %d", asked ? 1 : 0);
  std::printf("\n");
  CHECK(kept_args == std::vector<bool>(KEPT_ARGS.begin(), KEPT_ARGS.end()));

  if (failures != 0) {
    std::printf("BOUNCE KEPT FAIL (%d)\n", failures);
    return 1;
  }
  std::printf("BOUNCE KEPT PASS\n");
  return 0;
}
