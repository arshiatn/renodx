/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a mesh of the game's branches is (rt_core.hpp SceneShader::plant_facts_shader; 0x77B993FD, 0xB8C3E83D and 0x6EEF4062: one code and one
// input signature), a point an index: its place in the mesh, and in w as halves the upright rows' weight and the sway weight.
#define RT_PLANT_FACTS
#include "./rt_capture_branch_sm3.vs_4_0.hlsl"
