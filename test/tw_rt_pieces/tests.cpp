// The shared pieces of the soldiers' corners (src/games/twattila/rt_pieces.hpp PieceTable) without Direct3D: a game and a helper that only write
// down what they do, and the two rules read from that log alone:
//   A. nothing is written into a buffer before the game's queue has waited for the end of every request that reads it;
//   I. nothing is released before the helper has worked through every request that names it (or has ended).
// And the helper's side of a request, on numbers: which draws it lets in (rt_request_corners.hpp), and whether last frame's corners still stand
// (rt_scene_pieces.hpp LastCorners).
// Every planted fault must break its rule (those in the header itself: run.ps1).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_request_corners.hpp"
#include "src/games/twattila/dlaa_helper/rt_scene_pieces.hpp"
#include "src/games/twattila/rt_pieces.hpp"

namespace {

using twattila::rt_pieces::NO_PLACE;
namespace dlaa_bridge = twattila::dlaa_bridge;

constexpr uint32_t PIECE = 1000;

struct Fence {
  uint64_t completed = 0;
  [[nodiscard]] uint64_t GetCompletedValue() const { return completed; }
};
using FenceRef = std::shared_ptr<Fence>;
using BufferRef = std::shared_ptr<uint64_t>;
using Table = twattila::rt_pieces::PieceTable<BufferRef, FenceRef>;

struct Event {
  enum class Kind : uint8_t { WRITE, WAIT, REQUEST, READ_LIST, RELEASE, HELPER_ENDED };
  Kind kind = Kind::WRITE;
  uint64_t buffer = 0;             // WRITE, RELEASE: its handle
  const Fence* fence = nullptr;    // WAIT, REQUEST
  uint64_t value = 0;              // WAIT: waited for; REQUEST: its end
  size_t request = 0;              // REQUEST, READ_LIST
  std::vector<uint64_t> named;     // REQUEST: its list
  std::vector<uint64_t> read;      // REQUEST: what its hits read (the scene it built or the one kept)
};

// The first broken rule; empty: none.
std::string Broken(const std::vector<Event>& log) {
  struct Request {
    const Event* told = nullptr;
    bool list_read = false;
    bool waited = false;
  };
  std::vector<Request> requests;
  bool ended = false;
  for (const Event& event : log) {
    switch (event.kind) {
      case Event::Kind::REQUEST: requests.push_back({.told = &event}); break;
      case Event::Kind::READ_LIST: requests[event.request].list_read = true; break;
      case Event::Kind::HELPER_ENDED: ended = true; break;
      case Event::Kind::WAIT: {
        // The helper's one queue runs the requests in their order: behind the end of one lies the end of every one before it, whatever its fence.
        size_t behind = 0;
        for (size_t index = 0; index < requests.size(); ++index) {
          if (requests[index].told->fence == event.fence && requests[index].told->value <= event.value) behind = index + 1;
        }
        for (size_t index = 0; index < behind; ++index) requests[index].waited = true;
        break;
      }
      case Event::Kind::WRITE:
        for (const Request& request : requests) {
          if (!request.waited && !ended && std::ranges::contains(request.told->read, event.buffer)) return "A: a write into a buffer that a request may still read";
        }
        break;
      case Event::Kind::RELEASE:
        for (const Request& request : requests) {
          if (!request.list_read && !ended && std::ranges::contains(request.told->named, event.buffer)) return "I: a buffer released before the helper has opened it";
        }
        break;
    }
  }
  return {};
}

enum class Fault : uint8_t { NONE, WAIT_ONCE_A_FRAME, RELEASED_AT_ONCE, RELEASED_WHILE_OPENING };

// The bridge's and rt_core's calls, in their order (dlaa_bridge.hpp Request, PollOpening, BeforePieceWrites; rt_core.hpp Update, Trace).
class Play {
 public:
  explicit Play(Fault fault) : fault_(fault) { Grow(); }

  void BeginFrame() {
    waited_this_frame_ = false;
    if (!opening_ && fence_->completed == UINT64_MAX) Resize();  // the removed device's: Prepare makes a new one
    table_.Rewind();
    table_.Sweep(opening_ && fault_ != Fault::RELEASED_WHILE_OPENING, false);
  }
  void Draw(uint32_t corners) {
    uint32_t place = table_.Take(corners);
    if (place == NO_PLACE) {
      Grow(std::max(corners, PIECE));
      place = table_.Take(corners);
    }
    if (place == NO_PLACE) return;
    if (fault_ != Fault::WAIT_ONCE_A_FRAME || !waited_this_frame_) {
      waited_this_frame_ = true;
      if (const auto end = table_.TakeWait(); end && end->fence) log.push_back({.kind = Event::Kind::WAIT, .fence = end->fence.get(), .value = end->value});
    }
    log.push_back({.kind = Event::Kind::WRITE, .buffer = table_.At(place).handle});
  }
  enum class Answer : uint8_t { STEADY, STEADY_FAILS, WITH_RESULT, NO_RESULT, OPENING };
  void Request(Answer answer) {
    Finish();  // the last steady request's answer is read first
    value_ = (value_ + 1) | 1u;
    dlaa_bridge::Shared& shared = *shared_;
    table_.Tell(&shared);
    Event request = {.kind = Event::Kind::REQUEST, .fence = fence_.get(), .request = requests_++};
    for (const auto& piece : shared.rt_pieces) {
      if (piece.number != 0) request.named.push_back(piece.handle);
    }
    request.read = request.named;
    const bool steady = answer == Answer::STEADY || answer == Answer::STEADY_FAILS;
    request.value = steady ? value_ + 1 : value_;
    pending_ = request.request;
    pending_end_ = {fence_, request.value};
    log.push_back(std::move(request));
    has_pending_ = true;
    if (steady) {
      table_.NoteReads(fence_, value_ + 1);
    } else if (answer == Answer::OPENING) {
      opening_ = true;
      return;
    } else {
      Finish();
      table_.NoteReads(fence_, value_);
    }
    // After a request without a result the same frame's draws stream into the same places again.
    if (answer == Answer::NO_RESULT) table_.Rewind();
  }
  // The late answer (PollOpening), or a set given up meanwhile (Release: orphaned).
  void Answered(bool orphaned) {
    if (!opening_) return;
    const bool same_fence = !orphaned && pending_end_.fence == fence_;
    Finish();
    opening_ = false;
    if (same_fence) table_.NoteReads(fence_, value_);
  }
  void Resize() {
    if (!opening_) Finish();
    fence_ = std::make_shared<Fence>();
    fences_.push_back(fence_);
    value_ = 0;
  }
  void LetGoAll() {
    table_.LetGoAll();
    if (fault_ == Fault::RELEASED_AT_ONCE) table_.Sweep(false, true);
  }
  void DeviceRemoved() {
    if (has_pending_) Finish();
    fence_->completed = UINT64_MAX;
  }
  // Both numbers of what a frame may leave behind: the list's and what waits.
  [[nodiscard]] size_t Waiting() const { return table_.Waiting(); }
  [[nodiscard]] const Table& Pieces() const { return table_; }
  [[nodiscard]] bool Opening() const { return opening_; }

  std::vector<Event> log;

 private:
  // The helper works through the request that is out: its list read, its end signalled.
  void Finish() {
    if (!has_pending_) return;
    has_pending_ = false;
    log.push_back({.kind = Event::Kind::READ_LIST, .request = pending_});
    if (pending_end_.fence->completed != UINT64_MAX) pending_end_.fence->completed = std::max(pending_end_.fence->completed, pending_end_.value);
  }
  void Grow(uint32_t corners = PIECE) {
    const uint64_t handle = ++handles_;
    table_.Add(BufferRef(new uint64_t(handle), [this](uint64_t* buffer) {
                 log.push_back({.kind = Event::Kind::RELEASE, .buffer = *buffer});
                 delete buffer;
               }),
               handle, corners, 0);
  }

  Fault fault_;
  std::vector<FenceRef> fences_;
  FenceRef fence_ = fences_.emplace_back(std::make_shared<Fence>());
  uint64_t value_ = 0;
  uint64_t handles_ = 0;
  size_t requests_ = 0;
  size_t pending_ = 0;
  twattila::rt_pieces::ReadEnd<FenceRef> pending_end_;
  bool has_pending_ = false;
  bool opening_ = false;
  bool waited_this_frame_ = false;
  std::unique_ptr<dlaa_bridge::Shared> shared_ = std::make_unique<dlaa_bridge::Shared>();
  Table table_;  // last: its buffers' ends write into the log
};

int failures = 0;
void Check(bool good, const std::string& name) {
  std::printf("%s %s\n", good ? "ok  " : "FAIL", name.c_str());
  failures += good ? 0 : 1;
}

// One battle's worth of every case the bridge has: steady frames, a request without a result with more draws behind it in the same frame, a
// resize right after one, the helper opening for some frames with a set given up meanwhile, everything let go behind a steady request.
std::string Battle(Fault fault, uint32_t seed) {
  std::mt19937 random(seed);
  const auto roll = [&](uint32_t sides) { return std::uniform_int_distribution<uint32_t>(0, sides - 1)(random); };
  Play play(fault);
  for (uint32_t frame = 0; frame < 200; ++frame) {
    play.BeginFrame();
    if (play.Opening()) {  // nothing is captured meanwhile
      if (roll(4) == 0) play.LetGoAll();
      if (roll(6) == 0) {
        const bool orphaned = roll(2) == 0;
        if (orphaned) {
          play.LetGoAll();  // Release
          play.Resize();
        }
        play.Answered(orphaned);
      }
      continue;
    }
    for (uint32_t draw = roll(8); draw != 0; --draw) play.Draw(50 + roll(roll(10) == 0 ? 2500 : 400));
    switch (roll(12)) {
      case 0:  break;  // a frame without a trace
      case 1:
        play.Request(Play::Answer::NO_RESULT);
        play.Draw(100);
        play.Draw(300);
        if (roll(2) == 0) play.Request(Play::Answer::WITH_RESULT);
        break;
      case 2:  play.Request(Play::Answer::NO_RESULT); play.Resize(); break;
      case 3:  play.Request(Play::Answer::OPENING); break;
      case 4:  play.Request(Play::Answer::STEADY); play.LetGoAll(); break;
      case 5:  play.Request(Play::Answer::STEADY_FAILS); break;
      case 6:  play.Resize(); play.Request(Play::Answer::WITH_RESULT); break;
      default: play.Request(Play::Answer::STEADY); break;
    }
    if (frame == 190) play.DeviceRemoved();
  }
  return Broken(play.log);
}

void TestRules() {
  std::string broken;
  for (uint32_t seed = 0; seed < 300 && broken.empty(); ++seed) broken = Battle(Fault::NONE, seed);
  Check(broken.empty(), "300 battles keep both rules" + (broken.empty() ? std::string() : " (" + broken + ")"));
  constexpr std::array<std::pair<Fault, const char*>, 3> FAULTS = {{{Fault::WAIT_ONCE_A_FRAME, "A"}, {Fault::RELEASED_AT_ONCE, "I"}, {Fault::RELEASED_WHILE_OPENING, "I"}}};
  constexpr std::array<const char*, 3> NAMES = {"the wait once a frame", "a piece released at once behind a steady request", "a piece released while the helper opens"};
  for (size_t index = 0; index < FAULTS.size(); ++index) {
    std::string found;
    for (uint32_t seed = 0; seed < 300 && found.empty(); ++seed) found = Battle(FAULTS[index].first, seed);
    Check(found.starts_with(FAULTS[index].second), std::string("planted, ") + NAMES[index] + ": " + (found.empty() ? "NOT FOUND" : found));
  }
}

// Two sets: the scene that is kept lies in the other one, also behind frames that were streamed and never traced.
std::string KeptScene(bool by_frame) {
  Table table;
  uint64_t handles = 0;
  table.Add(std::make_shared<uint64_t>(0), ++handles, PIECE, 0);
  table.Turn();
  if (table.Set() != 0) return "turned to a set without a piece";
  table.Add(std::make_shared<uint64_t>(0), ++handles, PIECE, 1);
  uint32_t kept = UINT32_MAX;
  for (uint32_t frame = 0; frame < 20; ++frame) {
    table.Rewind();
    const uint32_t place = table.Take(100);
    if (place == NO_PLACE) return "no place in the set's piece";
    if (table.At(place).set == kept) return "a frame streamed over the set the kept scene was built from";
    const bool traced = frame % 5 != 3 && frame % 7 != 5;
    if (traced) kept = table.Set();
    if (traced || by_frame) table.Turn();
  }
  return {};
}

void TestPlaces() {
  Table table;
  Check(table.WantsNext() && table.Take(1) == NO_PLACE, "no piece: none is given, one is wanted");
  const auto add = [&](uint32_t corners) { return table.Add(std::make_shared<uint64_t>(0), 7, corners, 0); };
  add(PIECE);
  const uint32_t first = table.Take(400);
  const uint32_t second = table.Take(400);
  Check(first == dlaa_bridge::RT_FIRST_PIECE << dlaa_bridge::RT_PIECE_SHIFT && second == first + 400, "draws lie one behind the other");
  Check(table.WantsNext() && table.Take(201) == NO_PLACE && table.Take(200) == first + 800 && table.Take(1) == NO_PLACE, "a draw never crosses the end");
  add(PIECE * 3);
  Check(table.Take(2500) >> dlaa_bridge::RT_PIECE_SHIFT == dlaa_bridge::RT_FIRST_PIECE + 1, "a larger draw goes into a piece of its size");
  while (add(PIECE)) {}
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  table.Tell(shared.get());
  std::vector<uint32_t> numbers;
  for (const auto& piece : shared->rt_pieces) numbers.push_back(piece.number);
  std::ranges::sort(numbers);
  Check(numbers.front() == 1 && std::ranges::adjacent_find(numbers) == numbers.end() && numbers.size() == dlaa_bridge::RT_PIECES, "31 pieces, every number once, then no more");
  const auto fence = std::make_shared<Fence>();
  table.NoteReads(fence, 9);
  table.LetGoAll();
  Check(!add(PIECE), "a list place is not given again before its last request has ended");
  fence->completed = 9;
  table.Sweep(false, false);
  Check(table.Waiting() == 0 && add(PIECE), "and then it is");
  table.LetGoAll();
  table.Sweep(true, false);
  const size_t kept = table.Waiting();
  table.Sweep(true, true);
  Check(kept == 1 && table.Waiting() == 0, "let go while the helper opens: kept until it answers, or its process has ended");

  const uint32_t emptied = table.Emptied();
  table.LetGoAll();
  Check(table.Emptied() == emptied, "a list that goes before a frame's first place: nothing of the frame is lost");
  Check(add(PIECE) && table.Next(10) == table.Next(20) && table.Take(10) == table.Next(0) - 10, "where a draw would go: asked, not taken");
  table.LetGoAll();
  Check(table.Emptied() == emptied + 1, "with places given it is told, once");

  Check(table.WantsRows() && table.TakeRows(4) == NO_PLACE, "no rows' buffer: none is given");
  table.UseRows(std::make_shared<uint64_t>(0), 8, 400);
  std::vector<uint32_t> asked(150, 4);  // 0.6 M texels into 0.4 M, by a thousand
  uint32_t left_out = 0;
  bool inside = true;
  for (const uint32_t texels : asked) {
    const uint32_t place = table.TakeRows(texels);
    left_out += (place == NO_PLACE) ? 1 : 0;
    inside = inside && (place == NO_PLACE || place + texels <= 400);
  }
  Check(inside && left_out == 50 && table.WantsRows(), "full rows: 50 of 150 left out, nothing past the end, a larger buffer is wanted");
}

// The helper's opened list, in numbers (RequestCorners' Pieces).
struct Opened {
  struct Piece {
    bool buffer = false;
    uint32_t corners = 0;
  };
  std::array<Piece, dlaa_bridge::RT_PIECES> pieces;
  Piece rows;
  Piece smoke;
  [[nodiscard]] bool Holds(uint32_t place, uint64_t count) const {
    const uint32_t piece = place >> dlaa_bridge::RT_PIECE_SHIFT;
    if (piece < dlaa_bridge::RT_FIRST_PIECE || piece >= dlaa_bridge::RT_FIRST_PIECE + dlaa_bridge::RT_PIECES) return false;
    const Piece& held = pieces[piece - dlaa_bridge::RT_FIRST_PIECE];
    return held.buffer && (place & dlaa_bridge::RT_PIECE_CORNER) + count <= held.corners;
  }
  [[nodiscard]] const Piece& Rows() const { return rows; }
  [[nodiscard]] const Piece& Smoke() const { return smoke; }
};
using Corners = twattila::dlaa_helper::RequestCorners<Opened>;

constexpr uint32_t Place(uint32_t piece, uint32_t corner) { return ((piece + dlaa_bridge::RT_FIRST_PIECE) << dlaa_bridge::RT_PIECE_SHIFT) + corner; }

// A rope's ribbon (RT_ROPE): room for twice its corners and the line's points in the own piece, itself read where the add-on wrote it.
void TestRopes() {
  constexpr uint32_t VERSION = dlaa_bridge::RT_PIECES_VERSION;
  constexpr uint32_t ROPE = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_ROPE;
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  Opened opened;
  opened.pieces[0] = {.buffer = true, .corners = PIECE};
  // Cloth of 6 corners, then 3 ropes of 8 triangles: 12 pieces. Then the same ropes as an older add-on tells them, and what is no strip of pairs.
  shared->rt_captures[0] = {.key = 1, .first_vertex = Place(0, 0), .vertex_count = 6, .flags = dlaa_bridge::RT_DYNAMIC};
  shared->rt_captures[1] = {.key = 2, .first_vertex = Place(0, 6), .vertex_count = 72, .flags = ROPE, .instances = 8};
  shared->rt_captures[2] = {.key = 3, .first_vertex = Place(0, 78), .vertex_count = 72, .flags = ROPE, .instances = 0};
  shared->rt_captures[3] = {.key = 4, .first_vertex = Place(0, 150), .vertex_count = 9, .flags = ROPE, .instances = 3};
  Corners corners(*shared, VERSION, 4, true, opened, 0);
  Check(corners.ropes.size() == 2 && corners.copies.size() == 2 && corners.copies[0].capture == 0 && corners.copies[1].capture == 3, "ropes: two become strips, the ribbon is not copied");
  if (corners.ropes.size() != 2) return;
  const Corners::Rope& told = corners.ropes[0];
  const Corners::Rope& alone = corners.ropes[1];
  Check(told.source == Place(0, 6) && told.pieces == 12 && told.thing_pieces == 4 && told.strips == 6 && told.points == 6 + 144, "ropes of 4 pieces: strips, then points");
  Check(corners.captures[1].first_vertex == 6 && corners.captures[1].vertex_count == 144 && corners.capture_ends[1] == 6 + 144 + 15, "3 ropes of 4 pieces have 15 points");
  Check(alone.thing_pieces == 1 && alone.strips == 165 && alone.points == 165 + 144 && corners.capture_ends[2] == 165 + 144 + 24, "not told: every piece has two points of its own");
  Check((corners.captures[3].flags & dlaa_bridge::RT_ROPE) == 0 && corners.captures[3].first_vertex == 333 && corners.end == 342, "an odd ribbon stays one");
  corners.LeaveOut(1);
  Check(corners.ropes.size() == 1 && corners.ropes[0].capture == 2, "a rope without room on the card is not made");
  const Corners texture(*shared, VERSION, 4, false, opened, 0);
  Check(texture.ropes.empty() && std::ranges::none_of(texture.captures, [](const auto& capture) { return (capture.flags & dlaa_bridge::RT_ROPE) != 0; }),
        "out of the shared texture ropes stay ribbons");
}

// What the request asks of the helper's gates; each planted fault is the gate as it stood before the pieces, on the same request.
void TestGates() {
  constexpr uint32_t VERSION = dlaa_bridge::RT_PIECES_VERSION;
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  Opened opened;
  opened.pieces[0] = {.buffer = true, .corners = PIECE};
  opened.pieces[1] = {.buffer = true, .corners = PIECE};
  opened.pieces[2] = {.buffer = false, .corners = PIECE};  // refused
  opened.rows = {.buffer = true, .corners = 400};
  {
    // A battle of soldiers alone: no grass, no smoke, nothing placed.
    const Corners soldiers(*shared, VERSION, 0, true, opened, 0);
    Check(soldiers.PassesRun(40) && !soldiers.PassesRun(0), "soldiers alone: the scene data and the compact pass run");
    Check(!(soldiers.PassesRun(40) && soldiers.end != 0), "planted, only with something in the own piece: they would not");
    Check(soldiers.BlockThere(Place(1, 0), PIECE) && soldiers.BlockThere(Place(1, 400), 600), "a block up to its piece's last corner is in");
    Check(!soldiers.BlockThere(Place(1, 400), 601), "one corner past the end is out");
    Check(soldiers.BlockThere(Place(1, 400), 1), "planted, tested by its first corner alone: that one would be in");
    Check(!soldiers.BlockThere(Place(2, 0), 1) && !soldiers.BlockThere(Place(5, 0), 1) && !soldiers.BlockThere(12, 1), "out: a piece that could not be opened, one that is not in the list, the own one");
    // A tree's rows, though the own piece is empty.
    Check(soldiers.RowsThere(396, 4) && !soldiers.RowsThere(397, 4), "a placement's rows up to the rows' buffer's end are in");
    Check(uint64_t{396} + 4 > soldiers.end, "planted, tested against the own piece's end: every tree would be out");
  }
  {
    shared->rt_capture_count = 6;
    shared->rt_captures[0] = {.key = 1, .first_vertex = Place(0, 10), .vertex_count = 300, .flags = dlaa_bridge::RT_DYNAMIC};
    shared->rt_captures[1] = {.key = 2, .first_vertex = Place(1, 100), .vertex_count = 90, .flags = dlaa_bridge::RT_INSTANCED, .instances = 2};
    shared->rt_captures[2] = {.key = 3, .first_vertex = Place(1, 950), .vertex_count = 51, .flags = dlaa_bridge::RT_DYNAMIC};  // past its piece
    shared->rt_captures[3] = {.key = 4, .first_vertex = Place(2, 0), .vertex_count = 3, .flags = dlaa_bridge::RT_DYNAMIC};     // a refused one
    shared->rt_captures[4] = {.key = 5, .first_vertex = Place(1, 200), .vertex_count = 90, .flags = dlaa_bridge::RT_INSTANCED, .instances = 2};
    shared->rt_captures[5] = {.key = 6, .vertex_count = 600, .flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_SMOKE};
    std::ranges::fill(shared->rt_capture_rows, dlaa_bridge::RT_NO_ROWS);
    shared->rt_capture_rows[1] = 8;
    shared->rt_capture_rows[4] = 396;  // eight texels: past the rows' end
    opened.smoke = {.buffer = true, .corners = 600};
    const Corners captured(*shared, VERSION, 6, true, opened, 0);
    Check(captured.captures[0].first_vertex == 0 && captured.captures[1].first_vertex == 300 && captured.captures[5].first_vertex == dlaa_bridge::RT_TRANSFER_WIDTH
              && captured.end == dlaa_bridge::RT_TRANSFER_WIDTH + 600 && captured.copies.size() == 3,
          "captures lie one behind the other in the own piece, the smoke at a row's start");
    Check(captured.copies[0].place == Place(0, 10) && captured.copies[1].place == Place(1, 100) && captured.copies[2].smoke, "each copied from its own place");
    Check(captured.captures[2].first_vertex == Corners::NOT_THERE && captured.captures[3].first_vertex == Corners::NOT_THERE && captured.captures[4].first_vertex == Corners::NOT_THERE,
          "out by name: past its piece, a refused piece, rows past their end");
    Check(captured.capture_rows[0] == dlaa_bridge::RT_NO_ROWS && captured.capture_rows[1] == 8, "rows by the request's own list");
    // What moves: its surface alone says that it has rows.
    Corners moving(*shared, VERSION, 6, true, opened, 0);
    shared->rt_capture_rows[0] = 397;
    Check(!moving.TakeMovingRows(*shared, 0, 4) && moving.capture_rows[0] == dlaa_bridge::RT_NO_ROWS, "the rows of what moves, past the rows' end: out");
    shared->rt_capture_rows[0] = 396;
    Check(moving.TakeMovingRows(*shared, 0, 4) && moving.capture_rows[0] == 396 && moving.end == captured.end, "up to it: in, none of them in the own piece");
    shared->rt_capture_rows[0] = dlaa_bridge::RT_NO_ROWS;
    opened.smoke = {};
    const Corners texture_smoke(*shared, VERSION, 6, true, opened, 599);
    Check(texture_smoke.captures[5].first_vertex == Corners::NOT_THERE, "smoke that the small texture can not hold is out");
    // A full card puts who stood in front: the smoke, then a new capture. Its copy out of the texture is whole rows long.
    const std::unordered_map<uint64_t, uint64_t> stood = {{6, 1}};
    const Corners new_behind(*shared, VERSION, 6, true, opened, 600, &stood);
    Check(new_behind.captures[5].first_vertex == 0 && new_behind.captures[0].first_vertex == dlaa_bridge::RT_TRANSFER_WIDTH
              && new_behind.capture_ends[5] == dlaa_bridge::RT_TRANSFER_WIDTH,
          "smoke out of the texture: the next capture starts behind its last row");
    opened.smoke = {.buffer = true, .corners = 600};
    Check(Corners(*shared, VERSION, 6, true, opened, 0, &stood).captures[0].first_vertex == 600, "smoke out of its own buffer: right behind it");
    opened.smoke = {};
    shared->rt_captures[0].vertex_count = 0;
    Check(Corners(*shared, VERSION, 1, true, opened, 0).copies.empty(), "nothing is copied for a capture without corners");
  }
  {
    // Moving captures of 30 M corners before a still mesh of 3 M: past the own piece's end. The helper leaves it out, so the add-on may not send it
    // (PieceTable::OwnRoom): Trace takes every still mesh it sent for known.
    constexpr uint32_t MILLION = 1u << 20;
    opened.pieces[0].corners = 32 * MILLION;
    opened.pieces[1].corners = 32 * MILLION;
    shared->rt_captures[0] = {.key = 1, .first_vertex = Place(0, 0), .vertex_count = 30 * MILLION, .flags = dlaa_bridge::RT_DYNAMIC};
    shared->rt_captures[1] = {.key = 2, .first_vertex = Place(1, 0), .vertex_count = 3 * MILLION};
    shared->rt_captures[2] = {.key = 3, .first_vertex = Place(1, 3 * MILLION), .vertex_count = 2 * MILLION};
    const Corners full(*shared, VERSION, 3, true, opened, 0);
    Check(full.captures[1].first_vertex == Corners::OWN_CORNERS && full.captures[2].first_vertex == 30 * MILLION && full.end == Corners::OWN_CORNERS,
          "past the own piece's end: out by name, a smaller one behind it is in");
    static_assert(twattila::rt_pieces::OWN_CORNERS == Corners::OWN_CORNERS);
    Table room;
    std::vector<bool> sent;
    for (const auto& capture : std::span(shared->rt_captures, 3)) {
      sent.push_back(capture.vertex_count <= room.OwnRoom());
      if (sent.back()) room.TakeOwn(capture.vertex_count);
    }
    room.Rewind();
    Check(sent == std::vector<bool>{true, false, true} && room.OwnRoom() == Corners::OWN_CORNERS,
          "the add-on sends just those that the helper has room for, and the next frame starts with all of it");
    opened.pieces[0].corners = PIECE;
    opened.pieces[1].corners = PIECE;
  }
  {
    // The shared texture's way: an older add-on's rule, rows right behind the corners.
    shared->rt_captures[0] = {.key = 1, .first_vertex = 500, .vertex_count = 90, .flags = dlaa_bridge::RT_INSTANCED, .instances = 2};
    shared->rt_capture_rows[0] = 0;  // an older block's zeros
    shared->rt_compact[0] = {.set = 1, .first_vertex = 1000, .instances = 5, .flags = dlaa_bridge::RT_INSTANCED};
    shared->rt_compact[1] = {.set = 1, .first_vertex = 3000, .instances = 5};
    shared->rt_compact_rows[0] = 77;
    const Corners texture(*shared, 79, 1, false, opened, 0);
    Check(texture.capture_rows[0] == 590 && texture.end == 598 && texture.copies.empty() && texture.captures[0].first_vertex == 500, "the texture: rows behind the corners, nothing copied apart");
    Check(texture.CompactRows(*shared, 0, 100) == 1500 && texture.CompactRows(*shared, 1, 100) == dlaa_bridge::RT_NO_ROWS, "a swaying copy's rows behind its blocks, a soldier has none");
    Check(texture.BlockThere(Corners::OWN_CORNERS - 10, 10) && !texture.BlockThere(Corners::OWN_CORNERS - 10, 11), "a block up to the texture's end");
    shared->rt_captures[0] = {.key = 1, .first_vertex = 500, .vertex_count = 90, .flags = dlaa_bridge::RT_DYNAMIC, .instances = 2};
    Corners moving(*shared, VERSION, 1, false, opened, 0);
    Check(moving.end == 590 && moving.TakeMovingRows(*shared, 0, 8) && moving.capture_rows[0] == 590 && moving.end == 598, "the texture: the rows of what moves behind its corners");
    shared->rt_captures[0].first_vertex = Corners::OWN_CORNERS - 97;
    Check(!Corners(*shared, VERSION, 1, false, opened, 0).TakeMovingRows(*shared, 0, 8), "a texel past the texture's end: out");
    const Corners pieces(*shared, VERSION, 0, true, opened, 0);
    // [the address rule on a request of pieces: its plants find no still copy, both stand in the rays]
    Check(pieces.CompactRows(*shared, 0, 100) == 77 && pieces.CompactRows(*shared, 0, 100) != shared->rt_compact[0].first_vertex + 500, "the pieces: a plant's rows by the list, not behind its blocks");
  }
}

// Last frame's corners for rays that read them: which requests may (LastCorners), against a list of what really was written over.
void TestLastCorners() {
  using twattila::dlaa_helper::LastCorners;
  auto request = std::make_unique<dlaa_bridge::Shared>();
  const auto list = [&](uint32_t set, uint32_t first, uint32_t second) {
    request->rt_piece_set = set;
    request->rt_pieces[0].number = first;
    request->rt_pieces[1].number = second;
  };
  LastCorners last;
  list(0, 1, 2);
  Check(!last.Hold(*request), "the first scene: none before it");
  const auto build = [&](uint32_t index, bool built) {
    last.Begin(request->rt_piece_set);
    last.Use(index, request->rt_pieces[index].number);
    if (built) last.Built();
  };
  build(0, true);
  list(1, 1, 2);
  Check(last.Hold(*request), "the other set now: they stand");
  // A steady request that the add-on took for accepted fails here: the set turned all the same.
  build(1, false);
  const uint32_t last_asked = request->rt_piece_set;
  list(0, 1, 2);
  Check(!last.Hold(*request), "behind a request that failed here the kept scene's own set is named: gone");
  Check(request->rt_piece_set != last_asked, "planted, told by the set asked for last: they would stand");
  build(0, true);
  list(1, 3, 2);
  Check(!last.Hold(*request), "its piece left the list: gone");
  list(1, 1, 9);
  Check(last.Hold(*request), "another one changed: they stand");
  last.Begin(std::nullopt);
  last.Built();
  Check(!last.Hold(*request), "a scene out of the shared texture leaves none");
}

// Two sets of pieces, the second made one piece after another while the battle's whole list is in use: when the set turns, and which one goes.
void TestTwoSets() {
  constexpr uint32_t BATTLE = 3;  // pieces a frame
  uint64_t handles = 0;
  const auto add = [&](Table* table, uint32_t set) { table->Add(std::make_shared<uint64_t>(0), ++handles, PIECE, set); };
  // Draws left out of a frame.
  const auto stream = [](Table* table) {
    table->Rewind();
    uint32_t left_out = 0;
    for (uint32_t draw = 0; draw < BATTLE; ++draw) left_out += (table->Take(900) == NO_PLACE) ? 1u : 0u;
    return left_out;
  };
  const auto listed = [](const Table& table, uint32_t set) {
    return std::ranges::count_if(table.List(), [&](const auto& piece) { return piece.number != 0 && piece.set == set; });
  };
  {
    Table table;
    for (uint32_t piece = 0; piece < BATTLE; ++piece) add(&table, 0);
    uint32_t left_out = 0;
    bool early = false;
    for (uint32_t frame = 0; frame < 8; ++frame) {
      if (frame % 2 == 1 && listed(table, 1) < BATTLE) add(&table, 1);
      left_out += stream(&table);
      table.Turn();
      early = early || (table.Set() == 1 && listed(table, 1) < BATTLE);
    }
    Check(left_out == 0 && !early && table.Set() == 1, "a half made second set: no draw left out (" + std::to_string(left_out) + "), turned once it is whole");
  }
  {
    Table table;
    for (uint32_t piece = 0; piece < BATTLE; ++piece) add(&table, 0);
    add(&table, 1);
    stream(&table);
    table.Turn();
    table.OneSet();
    Check(listed(table, 0) == BATTLE && listed(table, 1) == 0 && stream(&table) == 0, "one set again before the first turn: the battle's own stays");
  }
  {
    Table table;
    for (uint32_t piece = 0; piece < BATTLE; ++piece) {
      add(&table, 0);
      add(&table, 1);
    }
    stream(&table);
    table.Turn();
    stream(&table);  // for nothing: no request
    table.Rewind();
    table.OneSet();
    Check(table.Set() == 0 && listed(table, 0) == BATTLE && listed(table, 1) == 0 && stream(&table) == 0,
          "one set again behind a turn: the standing scene's stays, all of it to be written again");
  }
}

// Table and helper together, frame by frame: LastCorners' word against what really was written over or let go, and the set that the last request
// reads against the list. Path reuse comes and goes, requests are left out, refused, failed behind a steady one; a new map lets everything go.
struct Sets {
  uint32_t stood = 0;
  std::string broken;
};
Sets RunSets(uint32_t seed) {
  std::mt19937 random(seed);
  const auto roll = [&](uint32_t sides) { return std::uniform_int_distribution<uint32_t>(0, sides - 1)(random); };
  Table table;
  twattila::dlaa_helper::LastCorners last;
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  std::vector<uint32_t> writes(4000);  // by a piece's number
  struct Reads {
    uint32_t number = 0;
    uint32_t write = 0;
  };
  std::vector<Reads> built;  // the scene built last
  std::vector<uint32_t> asked;  // the pieces of the last request that went out
  bool two_sets = false;
  uint32_t next_write = 0;
  Sets result;
  const auto add = [&](uint32_t set) { return table.Add(std::make_shared<uint64_t>(0), 1, PIECE, set); };
  const auto there = [&](uint32_t number) { return std::ranges::contains(table.List(), number, &Table::Piece::number); };
  for (uint32_t frame = 0; frame < 300; ++frame) {
    table.Rewind();
    table.Sweep(false, false);
    if (roll(20) == 0) two_sets = !two_sets;
    if (!two_sets) table.OneSet();
    if (std::ranges::any_of(asked, [&](uint32_t number) { return !there(number); })) {
      result.broken = "a piece that the last request reads left the list";
      return result;
    }
    if (two_sets && !table.OtherSetReady() && roll(3) == 0) add(table.Set() ^ 1u);
    std::vector<uint32_t> drawn;
    for (uint32_t draw = 1 + roll(5); draw != 0; --draw) {
      uint32_t place = table.Take(600);
      if (place == NO_PLACE && add(table.Set())) place = table.Take(600);
      if (place == NO_PLACE) continue;
      drawn.push_back(table.At(place).number);
      writes[drawn.back()] = ++next_write;
    }
    if (roll(6) != 0) {
      table.Tell(shared.get());
      const bool truth = !built.empty() && std::ranges::all_of(built, [&](const Reads& read) { return there(read.number) && writes[read.number] == read.write; });
      if (last.Hold(*shared) != truth) {
        result.broken = truth ? "last scene's corners stand and are not used" : "last scene's corners are read and gone";
        return result;
      }
      result.stood += truth ? 1 : 0;
      const uint32_t end = roll(10);  // 0: refused, the caller knows; 1: failed behind a steady request
      last.Begin(shared->rt_piece_set);
      for (uint32_t index = 0; index < dlaa_bridge::RT_PIECES; ++index) {
        if (std::ranges::contains(drawn, shared->rt_pieces[index].number)) last.Use(index, shared->rt_pieces[index].number);
      }
      if (end > 1) {
        last.Built();
        built.clear();
        for (const uint32_t number : drawn) built.push_back({.number = number, .write = writes[number]});
      } else {
        last = {};  // as ScenePieces::Open: several can fail behind each other, and the table turns behind each
        built.clear();
      }
      if (end != 0) {
        table.Turn();
        asked = drawn;
      }
    }
    if (roll(40) == 0) {
      table.LetGoAll();
      asked.clear();
    }
  }
  return result;
}

void TestSets() {
  Sets all;
  for (uint32_t seed = 0; seed < 300 && all.broken.empty(); ++seed) {
    const Sets run = RunSets(seed);
    all.stood += run.stood;
    all.broken = run.broken;
  }
  Check(all.broken.empty() && all.stood > 10000, "300 battles, two sets come and go: last scene's corners stood " + std::to_string(all.stood) + " times" + (all.broken.empty() ? "" : " (" + all.broken + ")"));
}

}  // namespace

int main() {
  TestPlaces();
  TestGates();
  TestRopes();
  TestLastCorners();
  TestTwoSets();
  TestSets();
  TestRules();
  const std::string kept = KeptScene(false);
  Check(kept.empty(), "two sets: the kept scene's is never written" + (kept.empty() ? std::string() : " (" + kept + ")"));
  Check(!KeptScene(true).empty(), "planted, the set turned by the frame: " + KeptScene(true));
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
