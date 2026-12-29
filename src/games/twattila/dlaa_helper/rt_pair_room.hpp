#pragma once

#include <cstdint>

namespace twattila::dlaa_helper {

// An asker for video memory beside last frame's scene, which is optional: where that scene's memory would be enough, its no is not said yet. The
// scene goes, and the card is looked at again LEAVING_FRAMES later, until it is gone and one look more was taken, for the card's number
// can be a frame old: ReSTIR PT's own rule (rt_d3d12.hpp EnsurePt), for what else asks (rt_d3d12.hpp SceneGoesFirst) [OURS OP-276: that scene is
// given back when video memory is short].
// No D3D12 in here: test\tw_pair_room plays it without a card.
class SceneWait {
 public:
  // From a look that sends that scene away to the next one: as many frames as the GPU may lag [NV: dxvk-remix rtx_utils.h:50
  // kMaxFramesInFlight].
  static constexpr uint32_t LEAVING_FRAMES = 4;

  // Whether to look at `frame`. A frame number that starts again ends the wait.
  [[nodiscard]] bool Due(uint32_t frame) const { return !waits_ || frame - looked_frame_ >= LEAVING_FRAMES; }
  // A look found `room` bytes free, fewer than `needed`; `scene`: what that scene gives back, standing or on its way out. False: a no.
  bool Waits(uint32_t frame, uint64_t room, uint64_t needed, uint64_t scene) {
    waits_ = ((scene != 0) ? (room + scene >= needed) : (waits_ && scene_was_there_));
    scene_was_there_ = scene != 0;
    looked_frame_ = frame;
    return waits_;
  }

 private:
  bool waits_ = false;
  bool scene_was_there_ = false;  // at the last look
  uint32_t looked_frame_ = 0;
};

}  // namespace twattila::dlaa_helper
