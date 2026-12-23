// One V-Sync under frame generation (R-2798): the game's own Present (frame_generation.hpp PresentNotingInterval) goes out
// with interval 0 while the helper has shown this frame with V-Sync in its window over the game's, and with the game's own
// interval in every other case; the interval the helper is asked with is always the game's. CPU only: a made-up chain
// pointer and a present that notes what it is called with. run.ps1 builds this twice: on the add-on's header, and on a copy
// that notes the interval after changing it (the planted fault, which must fail).
#include <windows.h>

#include <dxgi.h>

#include <array>
#include <cstdint>
#include <cstdio>

#include FRAME_GENERATION_HEADER

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX frame generation V-Sync test";

namespace {

namespace generation = twattila::frame_generation::internal;

UINT presented_interval = UINT_MAX;

HRESULT STDMETHODCALLTYPE NotePresent(IDXGISwapChain* /*chain*/, UINT interval, UINT /*flags*/) {
  presented_interval = interval;
  return S_OK;
}

struct Case {
  const char* name;
  bool game_chain;
  bool helper_syncs;
  UINT interval;
  UINT flags;
  UINT expected_present;
  uint32_t expected_noted;  // what the helper is asked with next
};

}  // namespace

int main() {
  std::array<int, 2> chains = {};  // never called: only their addresses are compared
  auto* const game = reinterpret_cast<IDXGISwapChain*>(chains.data());
  auto* const other = reinterpret_cast<IDXGISwapChain*>(&chains[1]);
  generation::original_present = &NotePresent;
  generation::game_chain.store(game);
  // In order: each case starts from the interval the one before it left.
  constexpr std::array<Case, 9> CASES = {{
      {"V-Sync on, the helper did not show it", true, false, 1, 0, 1, 1},
      {"V-Sync on, the helper showed it with V-Sync", true, true, 1, 0, 0, 1},
      {"the next frame, the same", true, true, 1, 0, 0, 1},
      {"another chain", false, true, 1, 0, 1, 1},
      {"a test present", true, true, 1, DXGI_PRESENT_TEST, 1, 1},
      {"every second refresh, the helper showed it", true, true, 2, 0, 0, 2},
      {"every second refresh, the helper stopped", true, false, 2, 0, 2, 2},
      {"V-Sync switched off, the last one was shown with it", true, true, 0, 0, 0, 0},
      {"V-Sync off", true, false, 0, 0, 0, 0},
  }};
  int failed = 0;
  for (const Case& test : CASES) {
    presented_interval = UINT_MAX;
    generation::helper_syncs.store(test.helper_syncs);
    const HRESULT result = generation::PresentNotingInterval((test.game_chain ? game : other), test.interval, test.flags);
    const uint32_t noted = generation::sync_interval.load();
    const bool right = result == S_OK && presented_interval == test.expected_present && noted == test.expected_noted;
    std::printf("%s: %s: presented with %u (wanted %u), the helper is asked with %u (wanted %u)\n", (right ? "ok" : "WRONG"), test.name,
                presented_interval, test.expected_present, noted, test.expected_noted);
    failed += (right ? 0 : 1);
  }
  std::printf("%s: %d of %zu cases wrong\n", (failed == 0 ? "PASS" : "FAIL"), failed, CASES.size());
  return (failed == 0 ? 0 : 1);
}
