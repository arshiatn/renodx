// R.U.S.E.'s trace camera: the B0 trace (tools\nontw\ruse\u1_trace_200820, trace2 frame 3654), its ground pre-pass and
// main pass at 3840 x 2160 (Option.ini 3840 x 2160 windowed, plan.md's draws per pass). The ground VS's c0-c3
// (uniModelViewProj, the terrain's model the identity: rows 0 and 1 lengths 1.358 / 2.414, the frame's 16:9) and the
// camera pass's c8 (RenderDt). Shared by the tests that draw from it (tw_ruse_bridge, tw_gtvbao_flat): no D3D types.
#pragma once

#include <array>
#include <cstdint>

namespace ruse_trace {

inline constexpr uint32_t WIDTH = 3840;
inline constexpr uint32_t HEIGHT = 2160;
inline constexpr std::array<float, 16> VIEW_PROJECTION = {0.696776032f, 1.16561294f, 1.01178506e-08f, -3488510.f,
                                                          0.487397105f, -0.291354597f, 2.34648299f, 56396.8555f,
                                                          0.834336698f, -0.498746961f, -0.235231012f, 377480.5f,
                                                          0.834253252f, -0.498697072f, -0.235207483f, 382442.75f};
inline constexpr float RENDER_DT = 0.00631099986f;

}  // namespace ruse_trace
