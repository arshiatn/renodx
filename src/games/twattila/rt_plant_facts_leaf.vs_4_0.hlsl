/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a mesh of the game's leaves is (rt_core.hpp SceneShader::plant_facts_shader; 0x46C616F0, 0x5B880546 and 0xCABCB9D1: one code and one
// input signature), a point an index: its place in the mesh, and in w as halves the upright rows' weight and the sway weight.
#define RT_PLANT_FACTS
#include "./rt_capture_leaf_sm3.vs_4_0.hlsl"
