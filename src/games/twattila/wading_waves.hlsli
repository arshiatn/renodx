/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

// Waves Around Wading Units: one step of RTX Remix's water simulation (water_sim.comp.slang, a437ee8) over a field that follows the camera and
// wraps around it. Its rain rings, wind waves, spray and sludge are not here, and all pushes of a frame come added up in one picture (NVIDIA
// WaveWorks adds each cell's disturbances up once a frame too: LocalWavesSimulation.hpp), laid by the window: its texel = cell - origin.
// The shown picture holds what the water shaders read (water_effects.hpp PatchWaterWaves): the slopes along x and z, the weight, the height.
#ifndef SRC_GAMES_TWATTILA_WADING_WAVES_HLSLI_
#define SRC_GAMES_TWATTILA_WADING_WAVES_HLSLI_

// A disturbance is never narrower than this (water_sim.comp.slang:148).
static const float PUSH_RADIUS = 1.5f;  // cells

// wading_waves.hpp StepConstants.
cbuffer Step : register(b0) {
  int2 origin;       // the window's first cell of the world
  int2 old_origin;   // the last pass's
  float2 centre;     // the camera, in cells
  int size;          // cells a side
  uint has_pushes;
  float advance;
  float wave_coefficient;
  float velocity_keep;
  float height_keep;
  float max_height;
  float cell_size;
  uint write_shown;
  uint unused;
};

#endif  // SRC_GAMES_TWATTILA_WADING_WAVES_HLSLI_
