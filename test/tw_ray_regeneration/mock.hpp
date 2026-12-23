/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * What the stand-in for AMD's loader (mock.cpp) and the test (driver.cpp) share.
 */

#pragma once

#include <d3d12.h>

#include <array>
#include <cstdint>

enum class MockEnd : int32_t { NEVER, LOAD, QUERY, CREATE, DISPATCH, DESTROY };
// GOOD: what came in, a last bit beside it, as nothing denoised is its rays. LAST_AGAIN: the picture of the first dispatch with it
// comes back in each later one. RAW: what came in. BLACK_LIGHT: a light alone is black, an occlusion good.
enum class MockPicture : int32_t { GOOD, BLACK, NOT_A_NUMBER, ALL_LIT, FROZEN, BRIGHT, SHIFTED, LAST_AGAIN, RAW, BLACK_LIGHT };

// What it does wrong; 0: nothing. A child process gets it from RENODX_RRG_MOCK ("name=value name=value"), read as the DLL is
// loaded; the test writes it through RenodxMockState.
inline constexpr int32_t MOCK_THROWS = 100;  // as create_code / dispatch_code: `throw 1`, as AMD's DX12 backend's TIF (ffx_dx12.cpp:437)
struct MockPlan {
  int32_t versions = 2;         // the query's: 2 the driver's own and the kit's, 1 the kit's, 0 none
  int32_t query_code = 0;       // the version query's
  int32_t configure_code = 0;
  int32_t memory_code = 0;      // the memory query's and the default values'
  int32_t memory_mb = 123;      // what it says it needs
  int32_t default_code = 0;     // a create without a version override
  int32_t create_at = 0;        // the n-th create (from 1; -1: every) gives create_code; create_code 0: OK without a context
  int32_t create_code = 0;
  int32_t create_ms = 0;        // how long each takes
  int32_t dispatch_context = 0;  // the n-th context's
  int32_t dispatch_at = 0;       // n-th dispatch gives dispatch_code
  int32_t dispatch_code = 0;
  int32_t close_at = 0;          // the n-th dispatch of dispatch_context closes the command list
  int32_t end_in = 0;            // MockEnd: the process ends there
  int32_t end_at = 1;            // at the n-th
  int32_t picture = 0;           // MockPicture
  int32_t picture_context = 0;   // of this context alone (0: every)
  int32_t still = 0;             // nothing in the picture moves: a motion is a fault
  // In the helper itself, which tells it no resource states: they are D3D12's debug layer's to check. What it counted and every
  // fault go into mock_end.txt in the current folder as the process ends.
  int32_t host = 0;
};

// A dispatch's words, for the test to compare with what it drew.
struct MockDispatch {
  uint32_t context = 0;  // its number, from 1
  uint32_t signals = 0;
  std::array<uint32_t, 2> size = {};
  std::array<float, 3> motion_scale = {};
  std::array<float, 2> jitter = {};
  std::array<float, 3> camera_delta = {};
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::array<float, 2> bounds = {};
  uint32_t frame_index = 0;
  uint32_t flags = 0;
  bool sun = false;
  std::array<float, 3> sun_direction = {};
  std::array<float, 3> sun_emission = {};
  float sun_radius = 0.f;
  float determinant = 0.f;  // of the view's turn: -1 a mirrored one
};

struct MockFault {
  std::array<char, 120> text = {};
  uint32_t count = 0;
};

struct MockState {
  MockPlan plan;
  // Set by the test with each list: what a context's destruction is held against.
  ID3D12Fence* fence = nullptr;
  uint64_t value = 0;
  bool held = false;  // the test never hands this list to the card, so its counts never come

  uint32_t queries = 0;
  uint32_t creates = 0;  // calls
  uint32_t create_flags = 0;  // the last one's
  uint32_t made = 0;
  uint32_t destroyed = 0;
  uint32_t dispatches = 0;
  bool stop = false;  // a fault that must not reach the card: nothing was recorded, and the test does not submit
  MockDispatch last;
  std::array<MockFault, 64> faults = {};
};

using MockStateFunction = MockState* (*)();                                         // RenodxMockState
using MockTrackFunction = void (*)(ID3D12Resource*, D3D12_RESOURCE_STATES);         // RenodxMockTrack: the state it really has
using MockForgetFunction = void (*)();                                              // RenodxMockForget: states, broken textures, the message function
