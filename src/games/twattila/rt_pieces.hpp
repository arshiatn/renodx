#pragma once

#include <d3d11_4.h>
#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <future>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "./dlaa_bridge.h"

// The soldiers' corners, the placed draws' rows and the smoke's squares in buffers of the game's device that the helper opens and reads where
// they lie (dlaa_bridge.h RtPiece), in place of one shared texture. [NV: KickstartRT interop_d3d11/src/PersistentWorkingSet.cpp:84, :91: a
// legacy handle, opened once; :116-160: an object goes once the fence has passed its last use.] [OURS OP-299: the whole list in every request
// and a worker that makes the next buffer at half full: hers, a buffer a mesh, would be 1,614 shared handles a frame.]
namespace twattila::rt_pieces {

using Microsoft::WRL::ComPtr;

constexpr uint32_t PIECE_CORNERS = 8u << 20;       // 128 MB [OP-113]
constexpr uint32_t MOST_CORNERS = 32u << 20;       // 512 MB: the most one view holds
constexpr uint32_t ROWS_TEXELS = 1u << 20;         // 16 MB: the largest battle's far trees need 0.6 M
constexpr uint32_t SMOKE_CORNERS = 524288u * 6u;   // rt_smoke's most squares (Rays: Maximum)
constexpr uint32_t OWN_CORNERS = dlaa_bridge::RT_TRANSFER_WIDTH * dlaa_bridge::RT_TRANSFER_HEIGHT;  // the helper's own piece (rt_request_corners.hpp)
constexpr uint32_t NO_PLACE = 0xFFFFFFFFu;
constexpr uint64_t REFUSED_WAIT_FRAMES = 60;

// The end of the last request that reads the buffers: its fence (a resize makes a new one) and the value the helper signals there.
template <typename Fence>
struct ReadEnd {
  Fence fence = {};
  uint64_t value = 0;
};

// Which draw's corners lie where, what the helper is told, and when a buffer may be written again or go. No Direct3D: test/tw_rt_pieces runs
// it with numbers for the buffers and the fence.
template <typename Buffer, typename Fence>
class PieceTable {
 public:
  struct Piece {
    Buffer buffer = {};
    uint64_t handle = 0;
    uint32_t corners = 0;  // its room, 16 bytes each
    uint32_t number = 0;   // never given twice; 0: none
    uint32_t used = 0;
    uint32_t set = 0;
  };

  // A request that reads the buffers went out (or its late answer came): the newest pair is enough, the helper runs them in order.
  void NoteReads(Fence fence, uint64_t value) {
    last_reads_ = {.fence = std::move(fence), .value = value};
    writes_wait_ = true;
  }
  // What the first write behind each request has to wait for: once a request, not once a frame (a refused request's frame streams again).
  std::optional<ReadEnd<Fence>> TakeWait() {
    if (!std::exchange(writes_wait_, false)) return std::nullopt;
    return last_reads_;
  }

  // Where a draw's `count` corners go next, all in one piece: its number << RT_PIECE_SHIFT + the first corner's. NO_PLACE: no piece has the room.
  [[nodiscard]] uint32_t Next(uint32_t count) const {
    for (uint32_t index = 0; index < pieces_.size(); ++index) {
      const Piece& piece = pieces_[index];
      if (piece.number == 0 || piece.set != set_ || piece.corners - piece.used < count) continue;
      return ((index + dlaa_bridge::RT_FIRST_PIECE) << dlaa_bridge::RT_PIECE_SHIFT) + piece.used;
    }
    return NO_PLACE;
  }
  uint32_t Take(uint32_t count) {
    const uint32_t place = Next(count);
    if (place != NO_PLACE) {
      pieces_[(place >> dlaa_bridge::RT_PIECE_SHIFT) - dlaa_bridge::RT_FIRST_PIECE].used += count;
    }
    return place;
  }
  // The last piece made for this set is over half full, or there is none yet.
  [[nodiscard]] bool WantsNext() const {
    const Piece* last = nullptr;
    for (const Piece& piece : pieces_) {
      if (piece.number != 0 && piece.set == set_ && (last == nullptr || piece.number > last->number)) last = &piece;
    }
    return last == nullptr || last->used > last->corners / 2;
  }
  [[nodiscard]] bool HasPlace() const { return FreePlace() < pieces_.size(); }
  // For `set`. False: every place of the list is in use or waits for its last request.
  bool Add(Buffer buffer, uint64_t handle, uint32_t corners, uint32_t set) {
    const size_t index = FreePlace();
    if (index == pieces_.size()) return false;
    pieces_[index] = {.buffer = std::move(buffer), .handle = handle, .corners = corners, .number = ++numbers_, .set = set};
    return true;
  }

  // The captures' corners, which the helper copies into its own piece. Past its end one is left out there, a still mesh for good, for Trace takes
  // it for known: it is not sent [NV: RTX Remix rtx_scene_manager.cpp processDrawCallState: a new entry that failed is erased, its next draw tries again].
  [[nodiscard]] uint32_t OwnRoom() const { return OWN_CORNERS - own_used_; }
  void TakeOwn(uint32_t corners) { own_used_ += corners; }

  // `texels` rows' texels, one behind the other. NO_PLACE: full.
  uint32_t TakeRows(uint32_t texels) {
    if (!RowsFit(texels)) return NO_PLACE;
    return std::exchange(rows_.used, rows_.used + texels);
  }
  [[nodiscard]] bool RowsFit(uint32_t texels) const { return rows_.corners - rows_.used >= texels; }
  [[nodiscard]] bool WantsRows() const { return rows_.number == 0 || rows_.used > rows_.corners / 2; }
  void UseRows(Buffer buffer, uint64_t handle, uint32_t texels) { Use(std::move(buffer), handle, texels, &rows_); }
  void UseSmoke(Buffer buffer, uint64_t handle, uint32_t corners) { Use(std::move(buffer), handle, corners, &smoke_); }

  // The frame's draws start again at the front.
  void Rewind() {
    for (Piece& piece : pieces_) {
      if (piece.set == set_) piece.used = 0;
    }
    rows_.used = 0;
    own_used_ = 0;
  }
  // After a scene request that went out, never by the frame: a frame streamed for nothing would write over the set the kept scene was built from
  // [NV: RTX Remix rtx_scene_manager.cpp:702-730: turned only when written again]. Waits for the other set: a half made one leaves draws out.
  void Turn() {
    read_set_ = set_;
    if (OtherSetReady()) set_ ^= 1u;
  }
  [[nodiscard]] uint32_t Set() const { return set_; }
  // It has as many pieces as this one has in use.
  [[nodiscard]] bool OtherSetReady() const {
    const auto made = std::ranges::count_if(pieces_, [&](const Piece& piece) { return piece.number != 0 && piece.set != set_; });
    return made != 0 && made >= std::ranges::count_if(pieces_, [&](const Piece& piece) { return piece.used != 0 && piece.set == set_; });
  }
  // Nobody reads last frame's scene any more: its set goes, never the one that the standing scene's rays read. Before the frame's first draw.
  void OneSet() {
    for (size_t place = 0; place < pieces_.size(); ++place) {
      if (pieces_[place].set != read_set_) LetGo(&pieces_[place], place);
    }
    if (std::exchange(set_, read_set_) != read_set_) Rewind();  // its `used` is still that scene's
  }

  // Out of the list from now on; the buffer itself stays until the helper has opened it or never will (Sweep): a handle of this kind holds
  // nothing alive.
  void LetGo(Piece* piece, size_t place = dlaa_bridge::RT_PIECES) {
    if (piece->number == 0) return;
    let_go_.push_back({.buffer = std::move(piece->buffer), .end = last_reads_, .place = place});
    *piece = {};
  }
  void LetGoAll() {
    NoteEmptied();
    for (size_t place = 0; place < pieces_.size(); ++place) LetGo(&pieces_[place], place);
    LetGo(&rows_);
    LetGo(&smoke_);
  }
  // Once a frame. `opening`: the helper still has to answer a request that may have to open them. `helper_ended`: its process has.
  void Sweep(bool opening, bool helper_ended) {
    std::erase_if(let_go_, [&](const Gone& gone) {
      return helper_ended || (!opening && (!gone.end.fence || gone.end.fence->GetCompletedValue() >= gone.end.value));
    });
  }
  // The device they belong to goes: no fence of it ends any more. The numbers go on.
  void Forget() {
    NoteEmptied();
    pieces_ = {};
    rows_ = {};
    smoke_ = {};
    let_go_.clear();
    last_reads_ = {};
    writes_wait_ = false;
    set_ = 0;
    read_set_ = 0;
  }

  void Tell(dlaa_bridge::Shared* shared) const {
    const auto told = [](const Piece& piece) { return dlaa_bridge::RtPiece{.handle = piece.handle, .corners = piece.corners, .number = piece.number}; };
    std::ranges::transform(pieces_, shared->rt_pieces, told);
    shared->rt_rows_buffer = told(rows_);
    shared->rt_smoke_buffer = told(smoke_);
    shared->rt_piece_set = set_;
  }

  // The piece a place of Take lies in.
  [[nodiscard]] const Piece& At(uint32_t place) const { return pieces_[(place >> dlaa_bridge::RT_PIECE_SHIFT) - dlaa_bridge::RT_FIRST_PIECE]; }
  [[nodiscard]] const Piece& Rows() const { return rows_; }
  [[nodiscard]] const Piece& Smoke() const { return smoke_; }
  [[nodiscard]] const std::array<Piece, dlaa_bridge::RT_PIECES>& List() const { return pieces_; }
  [[nodiscard]] size_t Waiting() const { return let_go_.size(); }
  // How often the whole list went with places given in its frame: those lie nowhere any more.
  [[nodiscard]] uint32_t Emptied() const { return emptied_; }

 private:
  struct Gone {
    Buffer buffer = {};
    ReadEnd<Fence> end;
    size_t place = 0;  // its list place, free once it has gone
  };

  [[nodiscard]] size_t FreePlace() const {
    size_t index = 0;
    while (index < pieces_.size() && (pieces_[index].number != 0 || std::ranges::any_of(let_go_, [&](const Gone& gone) { return gone.place == index; }))) {
      ++index;
    }
    return index;
  }
  void NoteEmptied() {
    if (rows_.used != 0 || std::ranges::any_of(pieces_, [&](const Piece& piece) { return piece.set == set_ && piece.used != 0; })) ++emptied_;
  }
  void Use(Buffer buffer, uint64_t handle, uint32_t corners, Piece* piece) {
    LetGo(piece);
    *piece = {.buffer = std::move(buffer), .handle = handle, .corners = corners, .number = ++numbers_};
  }

  std::array<Piece, dlaa_bridge::RT_PIECES> pieces_ = {};
  Piece rows_;
  Piece smoke_;
  std::vector<Gone> let_go_;
  ReadEnd<Fence> last_reads_;
  bool writes_wait_ = false;
  uint32_t numbers_ = 0;
  uint32_t set_ = 0;       // the frame's draws go there
  uint32_t read_set_ = 0;  // what the last scene request was built from
  uint32_t emptied_ = 0;
  uint32_t own_used_ = 0;
};

// The table with the game's buffers, and the test at a device's start of whether the helper reads them at all: sharing buffers is documented
// for textures alone. [Firefox gfx/thebes/D3D11Checks.cpp DoesTextureSharingWorkInternal: a small one with a known content, opened again by its
// handle, compared; filled by a copy (:251: not at its creation) and a shader's view of the opened one made too (:371-376).]
class Pieces : public PieceTable<ComPtr<ID3D11Buffer>, ComPtr<ID3D11Fence>> {
 public:
  enum class Word : uint8_t { NOT_ASKED, ASKED, GOOD, REFUSED };

  // Once a frame before its first draw, on the game's thread. `two_sets`: the helper keeps last frame's scene for rays that read its corners too
  // (RT_DI_OK_LAST_CORNERS), so they stay while this frame's are written.
  void Begin(ID3D11Device* device, bool two_sets) {
    LeaveOthers(device);
    if (!device_) {
      device_ = device;
      Ask();
    }
    ++frame_;
    if (word_ != Word::GOOD) return;
    two_sets_ = two_sets;
    if (!two_sets) OneSet();
    Collect();
    LookAhead(0);
  }
  // Draws may be captured: by the pieces, or, with REFUSED, by the texture.
  [[nodiscard]] Word Asked() const { return word_; }
  [[nodiscard]] bool SmokeGood() const { return smoke_good_; }

  void Tell(dlaa_bridge::Shared* shared) const {
    PieceTable::Tell(shared);
    for (size_t index = 0; index < test_.size(); ++index) {
      shared->rt_piece_test[index] = {.handle = test_[index].handle, .corners = test_[index].corners, .number = test_[index].number};
    }
  }
  // After a scene request: the helper's word on the test, known by the test's number alone. An answered request says nothing: it may still wait
  // for the helper's worker (dlaa_helper/main.cpp rt_work), which gives the word, and a helper older than this add-on never runs.
  void Read(dlaa_bridge::Shared* shared) {
    if (word_ != Word::ASKED) return;
    const uint32_t answer = std::atomic_ref(shared->rt_piece_answer).load(std::memory_order_acquire);
    if (answer >> dlaa_bridge::RT_PIECE_ANSWER_SHIFT != test_[0].number) return;
    const bool good = (answer & dlaa_bridge::RT_PIECE_READS) != 0u;
    smoke_good_ = good && test_[1].number != 0 && (answer & dlaa_bridge::RT_PIECE_READS_SMOKE) != 0u;
    for (Piece& tested : test_) LetGo(&tested);
    if (!good) {
      Refuse("the helper does not read them right");
      return;
    }
    word_ = Word::GOOD;
    if (!smoke_good_) said_ += "\nThe smoke's squares stay in the shared texture: a buffer that shaders write is not read right.";
  }

  // A draw's corners (NO_PLACE: left out of the rays, counted by the caller). The next piece is made here where none was ready in time.
  uint32_t TakeCorners(uint32_t count) {
    uint32_t place = Take(count);
    if (place == NO_PLACE && count <= MOST_CORNERS) {
      if (piece_ahead_.valid() && ahead_set_ == Set()) {
        piece_ahead_.wait();
        Collect();
        place = Take(count);
      }
      if (place == NO_PLACE && frame_ >= piece_retry_frames_[Set()] && HasPlace()) {
        AddPiece(Make(device_.Get(), std::max(PieceCorners(), count), D3D11_BIND_STREAM_OUTPUT), Set());
        place = Take(count);
      }
    }
    LookAhead(0);
    return place;
  }
  // A draw's rows, in texels. NO_PLACE: they do not fit this frame; a larger buffer is on its way. A list's first one is waited for, as its first
  // piece is: else a frame that counts would be without anything placed.
  uint32_t TakeRowTexels(uint32_t texels) {
    if (Rows().number == 0) {
      LookAhead(texels);
      if (rows_ahead_.valid()) {
        rows_ahead_.wait();
        Collect();
      }
    }
    const uint32_t place = TakeRows(texels);
    LookAhead((place == NO_PLACE) ? texels : 0);
    return place;
  }
  // With SmokeGood: the smoke's own buffer to be written, made at its first use and again where a higher setting asks for more `corners`. Null: refused.
  ID3D11UnorderedAccessView* SmokeView(uint32_t corners) {
    if (Smoke().corners < corners && frame_ >= smoke_retry_frame_) {
      ComPtr<ID3D11UnorderedAccessView> view;
      const D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                     .Buffer = {.NumElements = corners * 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
      if (Made made = Make(device_.Get(), corners, D3D11_BIND_UNORDERED_ACCESS);
          made.buffer && SUCCEEDED(device_->CreateUnorderedAccessView(made.buffer.Get(), &desc, view.GetAddressOf()))) {
        UseSmoke(std::move(made.buffer), made.handle, made.corners);
        smoke_view_ = std::move(view);
      } else {
        smoke_retry_frame_ = frame_ + REFUSED_WAIT_FRAMES;
      }
    }
    return (Smoke().corners >= corners) ? smoke_view_.Get() : nullptr;
  }

  // The smoke's view with its buffer, which it would hold.
  void LetGoAll() {
    PieceTable::LetGoAll();
    smoke_view_.Reset();
  }
  // The game made its device anew: the old one's buffers go.
  void LeaveOthers(ID3D11Device* device) {
    if (device_ && device_.Get() != device) ForgetDevice();
  }
  // The device goes, or the helper with it: every buffer at once, and the test starts again.
  void ForgetDevice() {
    piece_ahead_ = {};
    rows_ahead_ = {};
    Forget();
    test_ = {};
    smoke_view_.Reset();
    device_.Reset();
    word_ = Word::NOT_ASKED;
    smoke_good_ = false;
    piece_retry_frames_ = {};
    rows_retry_frame_ = 0;
    smoke_retry_frame_ = 0;
  }
  // For the log, once.
  std::string TakeSaid() { return std::exchange(said_, {}); }
  [[nodiscard]] uint64_t Bytes() const {
    uint64_t corners = uint64_t{Rows().corners} + Smoke().corners;
    for (const Piece& piece : List()) corners += piece.corners;
    return corners * 16;
  }

  // RENODX_TW_TEST_PIECE_CORNERS: smaller pieces for the harnesses, in corners.
  static uint32_t PieceCorners() {
    static const uint32_t corners = TestNumber("RENODX_TW_TEST_PIECE_CORNERS", PIECE_CORNERS);
    return corners;
  }

 private:
  struct Made {
    ComPtr<ID3D11Buffer> buffer;
    uint64_t handle = 0;
    uint32_t corners = 0;
  };

  static uint32_t TestNumber(const char* name, uint32_t standard) {
    std::array<char, 16> text = {};
    const DWORD length = GetEnvironmentVariableA(name, text.data(), static_cast<DWORD>(text.size()));
    const auto number = (length != 0 && length < text.size()) ? static_cast<uint32_t>(std::strtoul(text.data(), nullptr, 10)) : 0u;
    return (number != 0) ? std::min(number, MOST_CORNERS) : standard;
  }
  static uint32_t RowsTexels() {
    static const uint32_t texels = TestNumber("RENODX_TW_TEST_PIECE_ROWS", ROWS_TEXELS);
    return texels;
  }

  // `bind`: how the game writes it. Empty: refused.
  static Made Make(ID3D11Device* device, uint32_t corners, UINT bind) {
    Made made = {.corners = corners};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = corners * 16u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE,
                                    .MiscFlags = D3D11_RESOURCE_MISC_SHARED | ((bind == D3D11_BIND_UNORDERED_ACCESS) ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : 0u)};
    ComPtr<IDXGIResource> resource;
    HANDLE handle = nullptr;
    if (FAILED(device->CreateBuffer(&desc, nullptr, made.buffer.GetAddressOf())) || FAILED(made.buffer.As(&resource))
        || FAILED(resource->GetSharedHandle(&handle)) || handle == nullptr) {
      return {};
    }
    made.handle = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
    return made;
  }
  [[nodiscard]] bool SingleThreaded() const { return (device_->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0; }
  // The next piece and larger rows on a worker once the last are over half full (`missing`: rows' texels that found no room), then what the other set
  // lacks. A device made for one thread makes them there instead (Collect).
  void LookAhead(uint32_t missing) {
    const auto make = [&](std::future<Made>* ahead, uint32_t corners) {
      *ahead = std::async(SingleThreaded() ? std::launch::deferred : std::launch::async,
                          [device = device_, corners] { return Make(device.Get(), corners, D3D11_BIND_STREAM_OUTPUT); });
    };
    if (!piece_ahead_.valid() && HasPlace()) {
      const uint32_t other = Set() ^ 1u;
      if (WantsNext() && frame_ >= piece_retry_frames_[Set()]) {
        ahead_set_ = Set();
        make(&piece_ahead_, PieceCorners());
      } else if (two_sets_ && !OtherSetReady() && frame_ >= piece_retry_frames_[other]) {
        ahead_set_ = other;
        make(&piece_ahead_, PieceCorners());
      }
    }
    if ((missing != 0 || WantsRows()) && !rows_ahead_.valid() && frame_ >= rows_retry_frame_) {
      make(&rows_ahead_, std::min(std::max({RowsTexels(), Rows().corners * 2, missing * 2}), MOST_CORNERS));
    }
  }

  // What the worker has made, into the list.
  void Collect() {
    const auto ready = [&](const std::future<Made>& ahead) {
      return ahead.valid() && (SingleThreaded() || ahead.wait_for(std::chrono::seconds(0)) == std::future_status::ready);
    };
    if (ready(piece_ahead_)) {
      Made made = piece_ahead_.get();
      if (two_sets_ || ahead_set_ == Set()) AddPiece(std::move(made), ahead_set_);  // else for a set that went meanwhile
    }
    if (Rows().used == 0 && ready(rows_ahead_)) {  // the frame's rows lie in one buffer
      if (Made made = rows_ahead_.get(); made.buffer) {
        UseRows(std::move(made.buffer), made.handle, made.corners);
      } else {
        rows_retry_frame_ = frame_ + REFUSED_WAIT_FRAMES;
      }
    }
  }
  void AddPiece(Made made, uint32_t set) {
    if (!made.buffer || !Add(std::move(made.buffer), made.handle, made.corners, set)) {
      piece_retry_frames_[set] = frame_ + REFUSED_WAIT_FRAMES;
    }
  }

  void Ask() {
    if (TestNumber("RENODX_TW_TEST_BRIDGE_VERSION", dlaa_bridge::VERSION) < dlaa_bridge::RT_PIECES_VERSION) {
      Refuse("the helper reads the block as an older add-on's");  // and never gives a word
      return;
    }
    ComPtr<ID3D11DeviceContext> context;
    device_->GetImmediateContext(context.GetAddressOf());
    std::vector<uint32_t> words(dlaa_bridge::RT_PIECE_TEST_BYTES / sizeof(uint32_t));
    const D3D11_BUFFER_DESC desc = {.ByteWidth = dlaa_bridge::RT_PIECE_TEST_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    for (size_t index = 0; index < test_.size(); ++index) {
      Made made = Make(device_.Get(), dlaa_bridge::RT_PIECE_TEST_BYTES / 16, (index == 0) ? D3D11_BIND_STREAM_OUTPUT : D3D11_BIND_UNORDERED_ACCESS);
      ++tests_;
      for (uint32_t word = 0; word < words.size(); ++word) words[word] = dlaa_bridge::RtPieceTestWord(word, tests_);
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = words.data()};
      ComPtr<ID3D11Buffer> source;
      if (!made.buffer || FAILED(device_->CreateBuffer(&desc, &data, source.GetAddressOf()))) continue;
      context->CopyResource(made.buffer.Get(), source.Get());
      test_[index] = {.buffer = std::move(made.buffer), .handle = made.handle, .corners = made.corners, .number = tests_};
    }
    word_ = Word::ASKED;
    if (test_[0].number == 0) {
      test_ = {};  // the second alone is not told
      Refuse("a shared buffer could not be made");
    }
  }
  void Refuse(std::string_view reason) {
    word_ = Word::REFUSED;
    said_ = std::format("Shared buffers for the soldiers' corners: {}. The shared texture takes them.", reason);
  }

  ComPtr<ID3D11Device> device_;
  Word word_ = Word::NOT_ASKED;
  bool smoke_good_ = false;
  std::array<Piece, 2> test_ = {};  // a stream output's, a shader's
  uint32_t tests_ = 0;              // their numbers, apart from the list's
  uint64_t frame_ = 0;
  bool two_sets_ = false;
  std::future<Made> piece_ahead_;
  uint32_t ahead_set_ = 0;  // the set it is for
  std::future<Made> rows_ahead_;
  ComPtr<ID3D11UnorderedAccessView> smoke_view_;
  std::array<uint64_t, 2> piece_retry_frames_ = {};  // by set
  uint64_t rows_retry_frame_ = 0;
  uint64_t smoke_retry_frame_ = 0;
  std::string said_;
};

}  // namespace twattila::rt_pieces
