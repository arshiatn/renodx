#pragma once

#include <cstdint>

namespace twattila::dlaa_helper {

// The hits' materials come behind ReSTIR PT's memory, on every card (R-2987): it is the last of the frame's own buffers, and the card's number
// in a battle's first traces misses most of the others [NV: dxvk-remix a437ee8 rtx_context.cpp:663-687, :783, rtx_resources.cpp:758-818: every
// buffer of the frame stands before the textures get their budget].
// [OURS OP-357: the wait has an end. NVIDIA's buffers are made in every run; here the trace asks ReSTIR PT and another request makes its
// memory, which may stay away: PT_AWAY traces. And it comes once a scene: the materials' return is a new scene to ReSTIR PT, it asks anew,
// and both would take turns for ever.]
// No D3D12 in here: test\tw_materials_wait plays it without a card.
class MaterialsWait {
 public:
  // Traces in a row, as many as the cut-outs' masks may keep the Light Bounce waiting (OP-345) and RTX Remix's first step back after a
  // refused allocation [NV: rtx_geometry_initializer.cpp:218].
  static constexpr uint32_t PT_AWAY = 60;
  // Traces behind ReSTIR PT's answer in which they still wait: ReSTIR GI's memory goes in the third (rt_d3d12.hpp ExpireHistory), and the card's
  // number lags behind the GPU [NV: dxvk-remix rtx_utils.h:50 kMaxFramesInFlight; PairRoom::LEAVING_FRAMES].
  static constexpr uint32_t LEAVING = 4;

  // ReSTIR PT at a trace's start.
  struct Paths {
    bool made = false;        // its memory stands
    bool never = false;       // its pipelines could not be made
    bool refused = false;     // the card had no room for it
    bool wants_room = false;  // while refused: it waits for what is on its way out, that was no final no
  };

  // A trace's start. `comes`: the trace asks ReSTIR PT, or says that its battle's Light Bounces do. `on_its_way`: the last trace's Light Bounce
  // asked for its memory, or its pipelines are still being made. Whatever else holds it up counts as a Light Bounce that stays away.
  void BeginTrace(bool comes, bool on_its_way) {
    unasked_ = (comes ? 0u : unasked_ + 1);
    away_ = ((!PathsAsked() || on_its_way) ? 0u : away_ + 1);
  }
  // ReSTIR PT asked for its memory.
  void PathsLooked() { looked_ = true; }
  // That memory was let go, or nobody asked it any more: it asks anew.
  void ForgetPaths() { looked_ = false; }

  // Its memory is still to come and they leave it room, they and their textures. Refused in a scene in which they have waited, it looks for
  // that beside them; after a wait a new set or another mode that brings ReSTIR PT anew leaves it on.
  [[nodiscard]] bool PathsCome(const Paths& paths) const {
    return PathsAsked() && away_ < PT_AWAY && !paths.made && !paths.never && (!looked_ || (!over_ && paths.refused && paths.wants_room));
  }

  // `paths_first`: the materials are not made and ReSTIR PT's memory is still to come. True: they wait.
  bool Decide(bool paths_first) {
    since_ = (paths_first ? 0u : since_ + 1);
    over_ = over_ || (waits_ && since_ >= LEAVING);
    waits_ = (paths_first || waits_) && !over_;
    return waits_;
  }
  [[nodiscard]] bool Waits() const { return waits_; }
  // They wait, or their wait is over: the scene's materials are on their way or there, unless they are refused.
  [[nodiscard]] bool Began() const { return waits_ || over_; }

 private:
  [[nodiscard]] bool PathsAsked() const { return unasked_ < 2; }  // one trace that does not ask ends nothing

  uint32_t unasked_ = 2;  // the traces in a row that did not ask it
  uint32_t away_ = 0;     // the traces in a row that asked it and got no Light Bounce on its way to it
  uint32_t since_ = 0;    // the traces in a row in which nothing of ReSTIR PT's was to come
  bool looked_ = false;
  bool waits_ = false;
  bool over_ = false;  // for good, as long as the scene lives
};

}  // namespace twattila::dlaa_helper
