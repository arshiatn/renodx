// How long the game's own thread stands in the bridge at a battle's start (R-2647), against the real helper on the GPU.
// The frame loop is EvaluateScene's (src/games/twattila/anti_aliasing.hpp): the set prepared, NGX's render sizes asked for
// until they are known, then one evaluation a frame at DLSS's size. No game, no ReShade: tw_helper_lifetime's host.
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 2 && std::strcmp(argv[2], "rescue") == 0) return RescueStub(argc, argv);
  // sizes: both | used | none (what the add-on's sizes request asks for); rr: Ray Reconstruction on; rays: the set with ray
  // tracing; lead=<ms>: frames without a 3D scene between the set and the first battle frame; dlaa: at the display's size;
  // ahead=<ms>: the menus' presents before the set, the settings told (WarmAhead; RENODX_TW_PROBE_WARM: a bridge that has it).
  std::string_view sizes = "used";
  bool reconstruct = false;
  bool rays = false;
  bool dlaa = false;
  DWORD lead_ms = 0;
  DWORD ahead_ms = 0;
  unsigned frames = 240;
  for (int index = 1; index < argc; ++index) {
    const std::string_view word = argv[index];
    if (word.starts_with("sizes=")) {
      sizes = word.substr(6);
    } else if (word == "rr") {
      reconstruct = true;
    } else if (word == "rays") {
      rays = true;
    } else if (word == "dlaa") {
      dlaa = true;
    } else if (word.starts_with("lead=")) {
      lead_ms = std::strtoul(argv[index] + 5, nullptr, 10);
#if defined(RENODX_TW_PROBE_WARM)
    } else if (word.starts_with("ahead=")) {
      ahead_ms = std::strtoul(argv[index] + 6, nullptr, 10);
#endif
    } else if (word.starts_with("frames=")) {
      frames = std::strtoul(argv[index] + 7, nullptr, 10);
    } else {
      std::fprintf(stderr, "usage: battle_start [sizes=both|used|none] [rr] [rays] [dlaa] [lead=<ms>] [frames=<n>]: not %s\n", argv[index]);
      return 2;
    }
  }
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                    game.device.GetAddressOf(), nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  using Clock = std::chrono::steady_clock;
  const auto ms_since = [](Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); };
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  auto& bridge = bridge_api::bridge;
  bridge_api::first_answer_ms = 0;  // the game's waits, not a harness's
  const auto feature = reconstruct ? bridge_api::RENDER_SIZES_RR : bridge_api::RENDER_SIZES_DLSS;
  const uint32_t asked = (sizes == "both") ? 3u : (1u << feature);
  const bridge_api::RayReconstruction reconstruction = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                        .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
#if defined(RENODX_TW_PROBE_WARM)
  double longest_ahead = 0.0;
  for (const auto menu = Clock::now(); ahead_ms != 0 && ms_since(menu) < ahead_ms; Sleep(16)) {
    const auto present = Clock::now();
    bridge_api::WarmAhead(game.device.Get(),
                          (reconstruct ? bridge_api::WARM_RECONSTRUCTION : bridge_api::WARM_DLSS) | (rays ? bridge_api::WARM_RAY_TRACING : 0u),
                          bridge_api::UPSCALER_DLSS, WIDTH, HEIGHT);
    longest_ahead = std::max(longest_ahead, ms_since(present));
  }
  std::printf("the menus: %lu ms, the longest WarmAhead %.1f ms on the game's thread\n", ahead_ms, longest_ahead);
#endif
  const auto started = Clock::now();
  const auto prepare = [&] { return bridge_api::Prepare(game.device.Get(), WIDTH, HEIGHT, reconstruct, rays, DXGI_FORMAT_UNKNOWN, false); };
  Check(prepare(), "the set published (the helper started)");
  std::printf("the first Prepare: %.1f ms on the game's thread\n", ms_since(started));
  Sleep(lead_ms);
  const auto battle = Clock::now();
  double longest = 0.0;
  double waited = 0.0;
  unsigned without = 0;
  unsigned evaluated_frames = 0;
  for (unsigned frame = 0; frame < frames; ++frame) {
    const auto frame_started = Clock::now();
    const char* what = "prepare";
    bool evaluated = false;
    if (prepare()) {
      const auto known = bridge_api::NgxRenderSizes(feature);
      const uint32_t ready = std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire);
      if (ready == 0 || ready == bridge_api::READY_WARMING) {
        what = "the helper not ready";
      } else if (sizes != "none" && !known) {
        what = "render sizes";
        bridge_api::AskRenderSizes(game.context.Get(), asked);
      } else {
        what = "evaluate";
        const auto size = (known && !dlaa) ? (*known)[bridge_api::RENDER_SIZES_PERFORMANCE] : bridge_api::RenderSizes{.width = WIDTH, .height = HEIGHT};
        evaluated = bridge_api::Evaluate(game.context.Get(), size.width, size.height, 0.f, 0.f, evaluated_frames == 0, 12,
                                         reconstruct ? &reconstruction : nullptr);
      }
    }
    const double ms = ms_since(frame_started);
    longest = std::max(longest, ms);
    waited += ms;
    if (evaluated) {
      if (evaluated_frames++ == 0) {
        std::printf("first evaluated frame %u, %.0f ms after the battle's first\n", frame, ms_since(battle));
      }
    } else {
      ++without;
    }
    if (ms >= 5.0) std::printf("frame %u at %.0f ms: %.1f ms in the bridge (%s)\n", frame, ms_since(battle) - ms, ms, what);
    game.QueueTail();
    Check(game.TailWithin(10000), "the game's GPU gets past the helper's work");
    if (const double left = 16.0 - ms_since(frame_started); left > 0.0) Sleep(static_cast<DWORD>(left));
  }
  std::printf("RESULT sizes=%.*s %s%s%s ahead %lu lead %lu ms: longest wait %.1f ms, all waits %.1f ms, frames without DLSS %u, evaluated %u of %u\n",
              static_cast<int>(sizes.size()), sizes.data(), reconstruct ? "rr " : "dlss ", rays ? "rays " : "", dlaa ? "dlaa " : "", ahead_ms, lead_ms, longest,
              waited, without, evaluated_frames, frames);
  bridge_api::Shutdown();
  return 0;
}
