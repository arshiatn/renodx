// The recorder's command list after a reader that gave up before its submit (R-2349: an upload without memory in a play's load or a
// reset): the next one must get a list. The helper's own RecorderList, UnsubmittedList and SubmitRecorderList (extract.py) on a
// scene of a device, a queue and a fence. -DWITHOUT_GUARD: the reader holds no UnsubmittedList, the planted fault: it must fail.
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <utility>

using Microsoft::WRL::ComPtr;

struct RtScene12 {
#include "recorder_list.inc"

  bool WaitFor(uint64_t value) { return SUCCEEDED(own_fence_->SetEventOnCompletion(value, nullptr)); }
  template <typename... Args>
  void Note(const char* /*text*/, Args&&... /*args*/) { ++notes_; }

  // A reader whose upload fails, or not.
  bool Read(bool fails) {
    ID3D12GraphicsCommandList4* list = RecorderList();
#if !defined(WITHOUT_GUARD)
    const UnsubmittedList unsubmitted = {.scene = this};
#endif
    if (list == nullptr || fails) return false;
    return SUCCEEDED(SubmitRecorderList(list)) && WaitFor(recorder_value_);
  }

  ComPtr<ID3D12Device5> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12Fence> own_fence_;
  uint64_t own_value_ = 0;
  ComPtr<ID3D12CommandAllocator> recorder_allocator_;
  ComPtr<ID3D12GraphicsCommandList4> recorder_list_;
  bool recorder_list_open_ = false;
  uint64_t recorder_value_ = 0;
  bool test_failed_close_ = false;
  uint32_t notes_ = 0;
};

int main() {
  RtScene12 scene;
  const D3D12_COMMAND_QUEUE_DESC queue = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&scene.device_)))
      || FAILED(scene.device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&scene.queue_)))
      || FAILED(scene.device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&scene.own_fence_)))) {
    std::puts("FAIL no device");
    return 2;
  }
  int failed = 0;
  const auto expect = [&failed](bool holds, const char* text) {
    std::printf("%s %s\n", holds ? "PASS" : "FAIL", text);
    failed += holds ? 0 : 1;
  };
  expect(scene.Read(false), "a reader runs its list");
  expect(!scene.Read(true), "a reader gives up");
  expect(scene.Read(false), "the next one runs its list");
  expect(!scene.Read(true) && !scene.Read(true) && scene.Read(false), "and after two that gave up");
  scene.test_failed_close_ = true;
  expect(!scene.Read(false) && scene.notes_ == 1, "a list that could not be closed fails its reader, with a note");
  expect(scene.Read(false), "and the next one runs");
  scene.test_failed_close_ = true;
  expect(!scene.Read(true) && scene.Read(false) && scene.notes_ == 1, "a failed Close asked for on a list given up does not fail the next one");
  // Record's micromap builds count these values (R-2349): one for each of the six lists run or not closed and the four given up.
  expect(scene.own_value_ == 10 && scene.own_fence_->GetCompletedValue() == 10, "every list signalled its fence value, those given up too");
  std::printf("%s: %d checks failed\n", (failed == 0) ? "PASS" : "FAIL", failed);
  return (failed == 0) ? 0 : 1;
}
