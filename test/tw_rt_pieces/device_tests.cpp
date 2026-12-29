// The add-on's shared pieces on a real Direct3D 11 device (src/games/twattila/rt_pieces.hpp Pieces): when the helper's word on a new device's test
// counts. The helper is played by this program: it writes Shared::rt_piece_answer. Under a second of the card, some 60 MB of it.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <format>
#include <memory>
#include <string>
#include <utility>

#include "src/games/twattila/dlaa_helper/rt_scene_pieces.hpp"
#include "src/games/twattila/rt_pieces.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3d12.lib")

namespace {

using Microsoft::WRL::ComPtr;
using twattila::rt_pieces::Pieces;
namespace dlaa_bridge = twattila::dlaa_bridge;

int failures = 0;
void Check(bool good, const std::string& name) {
  std::printf("%s %s\n", good ? "ok  " : "FAIL", name.c_str());
  failures += good ? 0 : 1;
}

ComPtr<ID3D11Device> NewDevice() {
  ComPtr<ID3D11Device> device;
  D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, nullptr);
  return device;
}

// The word a helper gives on the test that `shared` names.
uint32_t WordOn(const dlaa_bridge::Shared& shared, uint32_t reads) { return (shared.rt_piece_test[0].number << dlaa_bridge::RT_PIECE_ANSWER_SHIFT) | reads; }

constexpr uint32_t BOTH = dlaa_bridge::RT_PIECE_READS | dlaa_bridge::RT_PIECE_READS_SMOKE;

void TestWord() {
  const ComPtr<ID3D11Device> first = NewDevice();
  const ComPtr<ID3D11Device> second = NewDevice();
  if (!first || !second) {
    Check(false, "no Direct3D 11 device");
    return;
  }
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  Pieces pieces;
  // A request that went out and what its caller reads behind it.
  const auto request = [&] {
    pieces.Tell(shared.get());
    pieces.Read(shared.get());
  };
  pieces.Begin(first.Get(), false);
  Check(pieces.Asked() == Pieces::Word::ASKED, "a new device: the test is asked");
  request();
  Check(shared->rt_piece_test[0].number != 0 && shared->rt_piece_test[1].number != 0 && shared->rt_piece_test[0].handle != 0, "its two buffers are told");
  Check(pieces.Asked() == Pieces::Word::ASKED, "a request answered at once, read by the helper's worker later: no word yet");
  for (uint32_t late = 0; late < 5; ++late) {
    pieces.Begin(first.Get(), false);
    request();
  }
  Check(pieces.Asked() == Pieces::Word::ASKED, "five frames later still none: asked, never refused by waiting");
  const uint32_t old_word = WordOn(*shared, BOTH);
  shared->rt_piece_answer = old_word;
  request();
  Check(pieces.Asked() == Pieces::Word::GOOD && pieces.SmokeGood(), "the late word: good, the smoke's kind too");

  // The game makes its device anew while the last word still stands in the block (within the 10 s that the helper keeps its scene).
  pieces.Begin(second.Get(), false);
  request();
  Check(pieces.Asked() == Pieces::Word::ASKED && WordOn(*shared, BOTH) != old_word, "a second device: asked again, the first one's word says nothing");
  shared->rt_piece_answer = WordOn(*shared, dlaa_bridge::RT_PIECE_READS);
  request();
  Check(pieces.Asked() == Pieces::Word::GOOD && !pieces.SmokeGood(), "its own word: good, the smoke stays in the texture");

  pieces.Begin(first.Get(), false);
  request();
  shared->rt_piece_answer = WordOn(*shared, 0);
  request();
  Check(pieces.Asked() == Pieces::Word::REFUSED && !pieces.TakeSaid().empty(), "read wrong: refused for this device, one line");
  pieces.Begin(second.Get(), false);
  Check(pieces.Asked() == Pieces::Word::ASKED, "and asked again with the next device");
}

// Real buffers behind the places: made where none was ready, a draw larger than a piece in one of its size, everything given back.
void TestBuffers() {
  const ComPtr<ID3D11Device> device = NewDevice();
  if (!device) return;
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  Pieces pieces;
  pieces.Begin(device.Get(), false);
  pieces.Tell(shared.get());
  shared->rt_piece_answer = WordOn(*shared, BOTH);
  pieces.Read(shared.get());
  pieces.Begin(device.Get(), false);
  Check(pieces.TakeRowTexels(4) == 0, "the first rows of a new list have a place in the same frame");
  const uint32_t room = Pieces::PieceCorners();
  const uint32_t usual = pieces.TakeCorners(room / 2);
  const uint32_t large = pieces.TakeCorners(room + 1000);
  Check(usual != twattila::rt_pieces::NO_PLACE && large != twattila::rt_pieces::NO_PLACE
            && (usual >> dlaa_bridge::RT_PIECE_SHIFT) != (large >> dlaa_bridge::RT_PIECE_SHIFT) && pieces.At(large).corners >= room + 1000,
        "a draw larger than a piece lies in one of its own");
  D3D11_BUFFER_DESC desc = {};
  pieces.At(large).buffer->GetDesc(&desc);
  Check(desc.ByteWidth >= (room + 1000) * 16 && (desc.MiscFlags & D3D11_RESOURCE_MISC_SHARED) != 0 && (desc.BindFlags & D3D11_BIND_STREAM_OUTPUT) != 0,
        "it is shared and the game can stream into it");
  ID3D11UnorderedAccessView* const smoke = pieces.SmokeView(600);
  const uint32_t number = pieces.Smoke().number;
  Check(smoke != nullptr && pieces.SmokeView(300) == smoke && pieces.Smoke().number == number, "the smoke's own buffer, made at its first use, kept for less");
  D3D11_UNORDERED_ACCESS_VIEW_DESC view = {};
  if (ID3D11UnorderedAccessView* const larger = pieces.SmokeView(twattila::rt_pieces::SMOKE_CORNERS)) larger->GetDesc(&view);
  Check(view.Buffer.NumElements == twattila::rt_pieces::SMOKE_CORNERS * 4 && pieces.Smoke().corners == twattila::rt_pieces::SMOKE_CORNERS && pieces.Smoke().number != number,
        "a higher setting: a larger one with a number of its own");
  ComPtr<ID3D11UnorderedAccessView> last_view = pieces.SmokeView(600);
  pieces.LetGoAll();
  Check(last_view.Reset() == 0, "the smoke's view goes with the list: nothing but the wait for the last request holds its buffer");
  pieces.Tell(shared.get());
  bool empty = shared->rt_rows_buffer.number == 0 && shared->rt_smoke_buffer.number == 0;
  for (const auto& piece : shared->rt_pieces) empty = empty && piece.number == 0;
  Check(empty && pieces.Waiting() != 0, "let go: out of the list, kept until the last request");
  pieces.Sweep(false, false);
  Check(pieces.Waiting() == 0, "no request ever read them: released");
  pieces.Begin(device.Get(), false);
  Check(pieces.TakeRowTexels(4) != twattila::rt_pieces::NO_PLACE, "and the first ones behind a list let go");
}

// The helper keeps last frame's scene: the worker makes the second set beside a battle of three pieces a frame, and it goes again.
void TestTwoSets() {
  const ComPtr<ID3D11Device> device = NewDevice();
  if (!device) return;
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  Pieces pieces;
  pieces.Begin(device.Get(), false);
  pieces.Tell(shared.get());
  shared->rt_piece_answer = WordOn(*shared, BOTH);
  pieces.Read(shared.get());
  uint32_t left_out = 0;
  // A frame whose request goes out; how many pieces are listed behind its start.
  const auto frame = [&](bool two_sets) {
    pieces.Rewind();
    pieces.Sweep(false, false);
    pieces.Begin(device.Get(), two_sets);
    const auto listed = std::ranges::count_if(pieces.List(), [](const auto& piece) { return piece.number != 0; });
    for (uint32_t draw = 0; draw < 3; ++draw) left_out += (pieces.TakeCorners(Pieces::PieceCorners() - 1000) == twattila::rt_pieces::NO_PLACE) ? 1u : 0u;
    pieces.Turn();
    return listed;
  };
  for (uint32_t count = 0; count < 5; ++count) frame(false);
  const uint32_t alone = pieces.Set();
  uint32_t frames = 0;
  while (pieces.Set() == alone && frames < 200) {
    Sleep(5);
    frame(true);
    ++frames;
  }
  Check(left_out == 0 && frames < 200, std::format("the second set is made beside the frames: turned after {} of them, {} draws left out", frames, left_out));
  uint32_t turns = 0;
  for (uint32_t count = 0; count < 10; ++count) {
    const uint32_t before = pieces.Set();
    frame(true);
    turns += (pieces.Set() != before) ? 1u : 0u;
  }
  Check(turns == 10 && left_out == 0, std::format("then it turns with every request ({} of 10)", turns));
  for (uint32_t count = 0; count < 10; ++count) {
    Sleep(5);
    frame(false);
  }
  const auto listed = frame(false);
  Check(listed <= 4 && left_out == 0 && pieces.Waiting() == 0, std::format("one set again: {} pieces listed, none waits, no draw left out", listed));
}

// The helper's side: a buffer that can not be opened (planted: no handle) ends the request, and the next one opens it.
void TestOpen() {
  const ComPtr<ID3D11Device> game = NewDevice();
  ComPtr<ID3D12Device> device;
  if (!game || FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())))) {
    Check(false, "no Direct3D 12 device");
    return;
  }
  auto shared = std::make_unique<dlaa_bridge::Shared>();
  Pieces pieces;
  pieces.Begin(game.Get(), false);
  pieces.Tell(shared.get());
  shared->rt_piece_answer = WordOn(*shared, BOTH);
  pieces.Read(shared.get());
  pieces.Begin(game.Get(), false);
  const uint32_t place = pieces.TakeCorners(100);
  pieces.TakeRowTexels(4);
  pieces.Tell(shared.get());
  twattila::dlaa_helper::ScenePieces opened;
  uint32_t waits = 0;
  const auto open = [&] {
    return opened.Open(device.Get(), *shared, [&] { return ++waits != 0; }, [](uint32_t) {}, [](ComPtr<ID3D12Resource>) {});
  };
  const uint64_t handle = std::exchange(shared->rt_pieces[0].handle, 0);
  const bool ended = !open() && opened.Refused() == 1 && !opened.Holds(place, 100) && opened.Rows().buffer;
  waits = 0;
  Check(!open() && opened.Refused() == 2 && waits == 0, "refused again: no wait for the card");
  shared->rt_pieces[0].handle = handle;
  Check(ended && open() && opened.Refused() == 2 && waits == 1 && opened.Holds(place, 100),
        "a buffer that can not be opened ends the request, a later one opens it again");
  opened.BeginScene(shared->rt_piece_set);
  opened.UseInScene(place);
  opened.SceneBuilt();
  shared->rt_piece_set ^= 1u;
  const bool stood = opened.Last().Hold(*shared);
  shared->rt_pieces[1] = {.handle = 0, .corners = 100, .number = 1u << 20};
  Check(stood && !open() && !opened.Last().Hold(*shared), "behind a request that ended so, last scene's corners do not count as standing");
}

}  // namespace

int main() {
  SetEnvironmentVariableA("RENODX_TW_TEST_PIECE_CORNERS", "65536");
  SetEnvironmentVariableA("RENODX_TW_TEST_PIECE_ROWS", "65536");
  TestWord();
  TestBuffers();
  TestTwoSets();
  TestOpen();
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
