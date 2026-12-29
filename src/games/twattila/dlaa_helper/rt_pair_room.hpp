#pragma once

#include <algorithm>
#include <cstdint>

namespace twattila::dlaa_helper {

// NVIDIA's NRD on the torches' and the paths' light (the pair) was refused for the card's free memory: when it is looked for again. Until a
// look says yes the add-on asks neither it nor the whole mode with it (dlaa_bridge.h RT_NRD_OFF_PAIR_ROOM). A look asks for no less than the
// pair does in the frame after it (rt_d3d12.hpp Trace, EnsurePair), so that a yes stands, and each no in a row doubles the wait.
// No D3D12 in here: test\tw_pair_room plays it without a card.
class PairRoom {
 public:
  // From a look that sends away what nothing reads to the next one: as many frames as the GPU may lag [NV: dxvk-remix rtx_utils.h:50
  // kMaxFramesInFlight].
  static constexpr uint32_t LEAVING_FRAMES = 4;

  // No room at `frame`: looked for again 60 frames later, then after twice as long each time, up to 64 times [NV: dxvk-remix a437ee8
  // rtx_geometry_initializer.cpp:190-194, :216-219].
  void Refuse(uint32_t frame) {
    refused_ = true;
    again_frame_ = frame + (60u << std::min(refusals_, 6u));
    ++refusals_;
  }
  // It was made: the next no is the first again.
  void Made() { refusals_ = 0; }

  [[nodiscard]] bool Refused() const { return refused_; }
  [[nodiscard]] bool Due(uint32_t frame) const { return refused_ && static_cast<int32_t>(again_frame_ - frame) <= 0; }

  enum class Look : uint8_t {
    NO,
    UNREAD_GOES,  // not yet: with the memory that nothing reads any more there is room, that goes first
    YES,          // no longer refused
  };
  // A look that is due: `room` bytes are free on the card, `needed` have to be, `unread` are held for nobody.
  Look Decide(uint32_t frame, uint64_t room, uint64_t needed, uint64_t unread) {
    if (room >= needed) {
      refused_ = false;
      return Look::YES;
    }
    if (room >= needed - std::min(unread, needed)) {
      again_frame_ = frame + LEAVING_FRAMES;
      return Look::UNREAD_GOES;
    }
    Refuse(frame);
    return Look::NO;
  }

 private:
  bool refused_ = false;
  uint32_t again_frame_ = 0;  // while refused: the frame of the next look
  uint32_t refusals_ = 0;     // in a row
};

// An asker for video memory beside last frame's scene, which is optional: where that scene's memory would be enough, its no is not said yet. The
// scene goes, and the card is looked at again LEAVING_FRAMES later, until it is gone and one look more was taken, for the card's number
// can be a frame old: ReSTIR PT's own rule (rt_d3d12.hpp EnsurePt), for what else asks (rt_d3d12.hpp SceneGoesFirst) [OURS OP-276: that scene is
// given back when video memory is short].
class SceneWait {
 public:
  // Whether to look at `frame`. A frame number that starts again ends the wait.
  [[nodiscard]] bool Due(uint32_t frame) const { return !waits_ || frame - looked_frame_ >= PairRoom::LEAVING_FRAMES; }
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
