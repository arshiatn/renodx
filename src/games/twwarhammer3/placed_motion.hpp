/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Motion for things placed by their instance's rows alone: the game gives them no rows of last frame, so nothing in their own draw
// (object_motion.hpp) can say where they were. Attila's object motion (twattila/object_motion.hpp) records their rows (and the clock of
// an effect that has its own) every frame, finds each one's last ones by mesh and place in the next frame, and draws them again: their
// place now and last frame [NV: Donut gbuffer_vs.hlsl:101-114, Scene.cpp:1618-1619, motion_vectors.hlsli:31-38]. The upscaler's inputs
// (motion_final.hlsli) take that motion where it is the final surface.
#ifndef SRC_GAMES_TWWARHAMMER3_PLACED_MOTION_HPP_
#define SRC_GAMES_TWWARHAMMER3_PLACED_MOTION_HPP_

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>

#include <embed/shaders.h>
#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../twattila/frame_history.hpp"
#include "../twattila/object_motion.hpp"
#include "./placement_table.h"

namespace twwarhammer3::placed_motion {

using Microsoft::WRL::ComPtr;
using twattila::object_motion::MotionConstants;
using twattila::object_motion::MotionKind;

namespace internal {

// None of their pixel shaders writes the game's velocity where these draw. A handful of draws a frame: every one, every frame.
constexpr std::array<twattila::object_motion::MotionShader, 3> MOTION_SHADERS = {{
    {.hash = 0x37734907, .motion_shader = __motion_rigid_tidecall, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_tidecall, .every_frame = true},  // the waves of spells, by their own clock
    {.hash = 0x444F1190, .motion_shader = __motion_rigid_capture_flag, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_placed, .every_frame = true},  // capture flags
    {.hash = 0x03298FD5, .motion_shader = __motion_rigid_texture_blend, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_placed, .every_frame = true},  // the campaign map's banners
}};

// `camera` into the motion constants: view_projection c10-c13 and prev_view_projection c14-c17 (the cameras, jittered),
// prev_time_in_sec c35.y, g_viewport_dimensions c39.xy (the render size), g_camera_jitter c64.yz and g_prev_camera_jitter c65.xy.
constexpr std::array<twattila::frame_history::CameraRun, 5> CAMERA_COPIES = {{
    {.destination = offsetof(MotionConstants, current), .source = 10 * 16, .bytes = 128},
    {.destination = offsetof(MotionConstants, times), .source = (35 * 16) + 4, .bytes = 4},
    {.destination = offsetof(MotionConstants, times) + 8, .source = 39 * 16, .bytes = 8},
    {.destination = offsetof(MotionConstants, jitter), .source = (64 * 16) + 4, .bytes = 8},
    {.destination = offsetof(MotionConstants, jitter) + 8, .source = 65 * 16, .bytes = 8},
}};

// Frames without an upscaler's pass (a menu, a load) until the game's depth is let go.
constexpr uint64_t DEPTH_KEPT_FRAMES = 60;

struct State {
  std::shared_mutex mutex;
  uint64_t frame = 0;
  // The depth the upscaler got last (the G-buffer's: the main view's), its size and its frame.
  ComPtr<ID3D11Resource> depth;
  UINT width = 0;
  UINT height = 0;
  uint64_t depth_frame = 0;
};
static State state;

// Object motion's view of a draw: against the depth the upscaler gets, with the draw's camera.
inline bool MotionView(ID3D11Buffer*, twattila::object_motion::View* view) {
  const std::shared_lock lock(state.mutex);
  if (!state.depth) return false;
  *view = {
      .frame = state.frame,
      .width = state.width,
      .height = state.height,
      .depth = state.depth.Get(),
      .camera_copies = CAMERA_COPIES,
  };
  return true;
}

}  // namespace internal

// Every present, after the frame's last upscaler pass. `active`: an upscaler runs and Object Motion Vectors is on.
inline void OnPresent(bool active) {
  {
    const std::unique_lock lock(internal::state.mutex);
    ++internal::state.frame;
    if (!active || internal::state.frame > internal::state.depth_frame + internal::DEPTH_KEPT_FRAMES) {
      internal::state.depth.Reset();
    }
  }
  const bool turned_off = twattila::object_motion::Active() && !active;
  twattila::object_motion::SetActive(active);
  if (turned_off) {
    // Its tables, records and target: about 75 MB at 4K.
    const std::unique_lock lock(twattila::object_motion::internal::state.mutex);
    twattila::object_motion::internal::state.objects = {};
  }
  // The upscaler, the motion's only reader, is done with it, long before the next frame's first draw: a clear right before a draw loses
  // 16 x 16 tiles of it on some cards (R-2397).
  twattila::object_motion::ClearMotionTargets();
}

// Before the upscaler's inputs are written: the frame's instances matched with last frame's, and the motion of the things drawn again
// (motion.hlsli MotionTexel, where they were drawn). Null: none. `depth_view`: the depth the upscaler gets.
inline ComPtr<ID3D11ShaderResourceView> BeforeUpscaler(ID3D11DeviceContext* context, ID3D11ShaderResourceView* depth_view) {
  if (!twattila::object_motion::Active()) return nullptr;
  ComPtr<ID3D11Resource> depth;
  depth_view->GetResource(depth.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(depth.As(&texture))) return nullptr;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  uint64_t frame = 0;
  {
    const std::unique_lock lock(internal::state.mutex);
    internal::state.depth = depth;
    internal::state.width = desc.Width;
    internal::state.height = desc.Height;
    internal::state.depth_frame = internal::state.frame;
    frame = internal::state.frame;
  }
  twattila::object_motion::Resolve(context, frame);
  return twattila::object_motion::Target(frame).redrawn;
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  twattila::object_motion::OnDestroyDevice(native);
  // Any device's end: the upscaler's next pass brings the depth again. The depth is never asked for its device: ReShade answers
  // a texture's GetDevice with its own device object, whose last reference is gone here; letting go of a new one would destroy
  // it a second time.
  const std::unique_lock lock(internal::state.mutex);
  internal::state.depth.Reset();
}

inline void Install() {
  twattila::object_motion::Install(
      {
          .shaders = internal::MOTION_SHADERS,
          .wind_pixel_shader = __motion_wind,
          .rigid_compute_shader = __motion_rigid,
          .placement_cells = MOTION_PLACEMENT_CELLS,
          .placement_slots = MOTION_PLACEMENT_SLOTS,
      },
      internal::MotionView);
}

// Addon detach.
inline void Uninstall() {
  twattila::object_motion::Uninstall();
  const std::unique_lock lock(internal::state.mutex);
  internal::state.depth.Reset();
}

}  // namespace twwarhammer3::placed_motion

#endif  // SRC_GAMES_TWWARHAMMER3_PLACED_MOTION_HPP_
