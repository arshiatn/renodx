#pragma once

#include <d3d12.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <utility>

#include "../dlaa_bridge.h"
#include "./gpu_completion.hpp"
#include "./rt_corner_places.h"

// The add-on's buffers of corners, rows and smoke squares (dlaa_bridge.h RtPiece), each opened once by its legacy handle and read where the game
// streamed it. [NV: KickstartRT interop_d3d11/src/PersistentWorkingSet.cpp:84, :91; vk_animated_clusters
// renderer_raytrace_clusters.cpp:962-969: clusters are built from the animated corners themselves]
namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

// Whether the streamed corners of the scene built last still lie where that scene left them, for rays that read last frame's too. The add-on can't
// say it: a steady request returns before its answer, so one that failed here has turned the set all the same, and the next one names the set that
// the last scene lies in. The helper's own piece has its own turn (rt_d3d12.hpp own_turn_). [NV: RTX Remix rtx_scene_manager.cpp:702-730: two buffers in turn,
// turned only when written again]
class LastCorners {
 public:
  // A scene is being recorded: its request's set of pieces, or none (the shared texture).
  void Begin(std::optional<uint32_t> set) { next_ = {.set = set}; }
  // A draw of it lies in the list's piece `index`.
  void Use(uint32_t index, uint32_t number) { next_.numbers[index] = number; }
  // Its list is on the queue.
  void Built() { built_ = next_; }
  // For a request that is about to be built.
  [[nodiscard]] bool Hold(const dlaa_bridge::Shared& request) const {
    if (!built_.set.has_value() || *built_.set == request.rt_piece_set) return false;
    for (uint32_t index = 0; index < built_.numbers.size(); ++index) {
      if (built_.numbers[index] != 0 && built_.numbers[index] != request.rt_pieces[index].number) return false;
    }
    return true;
  }
  // The pieces it reads.
  [[nodiscard]] uint32_t Count() const { return static_cast<uint32_t>(std::ranges::count_if(built_.numbers, [](uint32_t number) { return number != 0; })); }

 private:
  struct Scene {
    std::optional<uint32_t> set;
    std::array<uint32_t, dlaa_bridge::RT_PIECES> numbers = {};
  };
  Scene next_;
  Scene built_;
};

class ScenePieces {
 public:
  // The views' array (rt_scene_pieces.hlsli scene_pieces): the helper's own two, the list's, the see-through layers'.
  static constexpr uint32_t VIEWS = CORNER_PIECES;
  static constexpr uint32_t ROWS_VIEW = VIEWS;  // for `write_view` alone: the rows' buffer's, a view of its own (t7)
  static_assert(VIEWS == dlaa_bridge::RT_FIRST_PIECE + dlaa_bridge::RT_PIECES + 1 && CORNER_STREAMED_PIECE == dlaa_bridge::RT_FIRST_PIECE
                && CORNER_PIECE_SHIFT == dlaa_bridge::RT_PIECE_SHIFT && CORNER_IN_PIECE == dlaa_bridge::RT_PIECE_CORNER);

  struct Piece {
    ComPtr<ID3D12Resource> buffer;  // null: none
    uint32_t corners = 0;
    uint32_t number = 0;
  };

  // The request's list. A buffer whose number is not known yet is opened, one that is no longer named goes to `release`, which keeps it until the
  // card is past this request. `write_view(view)` writes a list place's view in every table and is called after `wait` alone (false: the wait
  // failed): one table serves every list, and a view may not change under one that runs. False too: one could not be opened. It is not kept, so the
  // next request opens it again [NV: KickstartRT interop_d3d11/src/PersistentWorkingSet.cpp:91-98: the task fails, only an opened one is kept].
  template <typename Wait, typename WriteView, typename Release>
  bool Open(ID3D12Device* device, const dlaa_bridge::Shared& shared, const Wait& wait, const WriteView& write_view, const Release& release) {
    const auto open = [&](const dlaa_bridge::RtPiece& told) {
      Piece piece = {.corners = told.corners, .number = told.number};
      if (told.number == 0) return piece;
      if (FAILED(device->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(told.handle)), IID_PPV_ARGS(piece.buffer.GetAddressOf())))
          || piece.buffer->GetDesc().Width < uint64_t{told.corners} * 16) {
        ++refused_;
        return Piece{};
      }
      ++opened_;
      return piece;
    };
    const auto put = [&](Piece opened, Piece* piece) {
      if (piece->buffer) release(std::move(piece->buffer));
      *piece = std::move(opened);
    };
    const uint32_t refused = refused_;
    bool waited = false;
    const auto take = [&](const dlaa_bridge::RtPiece& told, Piece* piece, uint32_t view) {
      if (told.number == piece->number) return true;
      Piece opened = open(told);
      if (!opened.buffer && !piece->buffer) return true;  // refused, and its view is null already: no wait for the card at each request
      if (!waited && !wait()) return false;
      waited = true;
      put(std::move(opened), piece);
      write_view(view);
      return true;
    };
    for (uint32_t index = 0; index < pieces_.size(); ++index) {
      if (!take(shared.rt_pieces[index], &pieces_[index], dlaa_bridge::RT_FIRST_PIECE + index)) return false;
    }
    if (!take(shared.rt_rows_buffer, &rows_, ROWS_VIEW)) return false;
    if (shared.rt_smoke_buffer.number != smoke_.number) put(open(shared.rt_smoke_buffer), &smoke_);
    if (refused_ == refused) return true;
    last_ = {};  // more than one steady request can end here, and the add-on turns its set behind each: the last scene's own may be written over
    return false;
  }
  // With no list on the card that reads them.
  void Reset() {
    pieces_ = {};
    rows_ = {};
    smoke_ = {};
    last_ = {};
  }

  void BeginScene(std::optional<uint32_t> set) { last_.Begin(set); }
  // With Holds: a draw of the scene lies at `place`.
  void UseInScene(uint32_t place) {
    const uint32_t index = (place >> dlaa_bridge::RT_PIECE_SHIFT) - dlaa_bridge::RT_FIRST_PIECE;
    last_.Use(index, pieces_[index].number);
  }
  void SceneBuilt() { last_.Built(); }
  [[nodiscard]] const LastCorners& Last() const { return last_; }

  // `count` corners from `place` lie in a piece of this request's list: an address, unlike a texel, can be read past its end.
  [[nodiscard]] bool Holds(uint32_t place, uint64_t count) const {
    const uint32_t piece = place >> dlaa_bridge::RT_PIECE_SHIFT;
    if (piece < dlaa_bridge::RT_FIRST_PIECE || piece >= dlaa_bridge::RT_FIRST_PIECE + dlaa_bridge::RT_PIECES) return false;
    const Piece& held = pieces_[piece - dlaa_bridge::RT_FIRST_PIECE];
    return held.buffer && (place & dlaa_bridge::RT_PIECE_CORNER) + count <= held.corners;
  }
  // With Holds: the piece's buffer, and the place's address.
  [[nodiscard]] ID3D12Resource* Buffer(uint32_t place) const {
    return pieces_[(place >> dlaa_bridge::RT_PIECE_SHIFT) - dlaa_bridge::RT_FIRST_PIECE].buffer.Get();
  }
  [[nodiscard]] D3D12_GPU_VIRTUAL_ADDRESS Address(uint32_t place) const {
    return Buffer(place)->GetGPUVirtualAddress() + (uint64_t{place & dlaa_bridge::RT_PIECE_CORNER} * 16);
  }
  [[nodiscard]] const std::array<Piece, dlaa_bridge::RT_PIECES>& List() const { return pieces_; }
  [[nodiscard]] const Piece& Rows() const { return rows_; }
  [[nodiscard]] const Piece& Smoke() const { return smoke_; }
  [[nodiscard]] uint32_t Opened() const { return opened_; }
  [[nodiscard]] uint32_t Refused() const { return refused_; }

  // The add-on's test of a new device (rt_pieces.hpp Pieces::Ask): each word of its two small buffers on `queue`, which already waits for the
  // game's copy into them. Its answer for Shared::rt_piece_answer.
  static uint32_t Test(ID3D12Device* device, ID3D12CommandQueue* queue, const dlaa_bridge::Shared& shared) {
    uint32_t answer = shared.rt_piece_test[0].number << dlaa_bridge::RT_PIECE_ANSWER_SHIFT;
    constexpr std::array<uint32_t, 2> GOOD = {dlaa_bridge::RT_PIECE_READS, dlaa_bridge::RT_PIECE_READS_SMOKE};
    for (size_t index = 0; index < GOOD.size(); ++index) {
      if (shared.rt_piece_test[index].number != 0 && Reads(device, queue, shared.rt_piece_test[index])) answer |= GOOD[index];
    }
    return answer;
  }

 private:
  static bool Reads(ID3D12Device* device, ID3D12CommandQueue* queue, const dlaa_bridge::RtPiece& told) {
    constexpr UINT BYTES = dlaa_bridge::RT_PIECE_TEST_BYTES;
    ComPtr<ID3D12Resource> buffer;
    ComPtr<ID3D12Resource> readback;
    ComPtr<ID3D12DescriptorHeap> views;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = BYTES, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    const D3D12_DESCRIPTOR_HEAP_DESC views_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1};
    if (FAILED(device->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(told.handle)), IID_PPV_ARGS(buffer.GetAddressOf())))
        || buffer->GetDesc().Width < BYTES
        || FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readback.GetAddressOf())))
        || FAILED(device->CreateDescriptorHeap(&views_desc, IID_PPV_ARGS(views.GetAddressOf())))
        || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf())))
        || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf())))
        || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())))) {
      return false;
    }
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                  .Buffer = {.NumElements = BYTES / 4, .Flags = D3D12_BUFFER_SRV_FLAG_RAW}};
    device->CreateShaderResourceView(buffer.Get(), &view, views->GetCPUDescriptorHandleForHeapStart());
    list->CopyBufferRegion(readback.Get(), 0, buffer.Get(), 0, BYTES);
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    const D3D12_RANGE read = {.Begin = 0, .End = BYTES};
    void* data = nullptr;
    const HRESULT signalled = queue->Signal(fence.Get(), 1);
    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (FAILED(signalled) || !WaitForGpu(fence.Get(), event, 1, GPU_WAIT_TIMEOUT)) {
      // The copy may still run or wait for the game's: what it uses stays until the helper ends.
      for (IUnknown* const used : std::initializer_list<IUnknown*>{buffer.Get(), readback.Get(), allocator.Get(), list.Get(), fence.Get()}) used->AddRef();
      return false;
    }
    if (event != nullptr) {
      CloseHandle(event);
    }
    if (FAILED(device->GetDeviceRemovedReason()) || FAILED(readback->Map(0, &read, &data))) return false;
    const auto* words = static_cast<const uint32_t*>(data);
    bool same = true;
    for (uint32_t word = 0; word < BYTES / 4; ++word) same = same && words[word] == dlaa_bridge::RtPieceTestWord(word, told.number);
    return same;
  }

  std::array<Piece, dlaa_bridge::RT_PIECES> pieces_ = {};
  Piece rows_;
  Piece smoke_;
  LastCorners last_;
  uint32_t opened_ = 0;
  uint32_t refused_ = 0;
};

}  // namespace twattila::dlaa_helper
