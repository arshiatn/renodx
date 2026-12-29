// What the stand-in for AMD's and Intel's libraries (maker.cpp) was given, for tests.cpp in the same process.
#pragma once

#include <d3d12.h>
#include <dxgi1_6.h>

#include <array>
#include <cstdint>

struct Maker {
  const char* version = "3.1.6";  // of AMD's upscaler and frame generation
  bool throws = false;            // AMD's Configure, Dispatch and DestroyContext for frame generation, and its chain's wait

  std::array<ID3D12Resource*, 5> read = {};  // the upscaler's last colour, depth, motion, reactive and composition
  uint32_t upscales = 0;
  std::array<float, 4> upscale_sizes = {};  // renderSize, motionVectorScale
  uint32_t upscale_flags = 0;
  bool upscale_message = false;

  uint32_t chains = 0;    // made for frame generation
  uint32_t pictures = 0;  // the last one's
  IDXGISwapChain4* chain = nullptr;
  ID3D12CommandQueue* queue = nullptr;  // its
  uint32_t generation_flags = 0;
  bool generation_message = false;
  ID3D12Resource* hud = nullptr;  // the last registered (null: an empty one)
  uint32_t hud_flags = 0;
  uint32_t hud_state = 0;
  uint32_t huds = 0;
  uint32_t waits = 0;  // for its presents, with an empty picture registered
  ID3D12Resource* watched = nullptr;  // set by the test, which holds a reference
  ULONG references_at_wait = 0;       // of it, at the last wait
  ULONG references_at_end = 0;        // of it, as the last of AMD's contexts went
  bool hudless = false;  // the last frame's HUDLessColor
  uint32_t (*generate)() = nullptr;  // the call back, as AMD's present calls it: its answer

  uint32_t xess_contexts = 0;
  uint32_t xess_built = 0;  // the last context's flags
  uint32_t xess_started = 0;
  uint32_t xess_starts = 0;
};

using TwMakerFunction = Maker*();
