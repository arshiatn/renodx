// CPU time of short calls for the tests' named-only "cpu" parts: a device on D3D11's null driver (the runtime's own work, whose Gets and
// Releases these parts count; no GPU, no driver, so no GPU lock), a thread kept on one core, the time stamp counter round each call
// (about 10 ns a pair, in both arms), a run's median and least. For numbers to keep: no other load, the arms' processes in turn.
#pragma once

#include <windows.h>
#include <d3d11.h>
#include <intrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace tw_test {

inline HRESULT CreateNullDevice(Microsoft::WRL::ComPtr<ID3D11Device>* device, Microsoft::WRL::ComPtr<ID3D11DeviceContext>* context) {
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_NULL, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device->ReleaseAndGetAddressOf(), nullptr,
                           context->ReleaseAndGetAddressOf());
}

// This thread on one of the first cache's cores, above other work; the counter's ticks a millisecond.
inline double StartCpuClock() {
  SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << 6);
  SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  LARGE_INTEGER frequency = {};
  LARGE_INTEGER start = {};
  LARGE_INTEGER now = {};
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&start);
  const uint64_t ticks = __rdtsc();
  do {
    QueryPerformanceCounter(&now);
  } while (now.QuadPart - start.QuadPart < frequency.QuadPart / 10);
  return static_cast<double>(__rdtsc() - ticks) * static_cast<double>(frequency.QuadPart) / (static_cast<double>(now.QuadPart - start.QuadPart) * 1e3);
}

struct CpuTimes {
  double median = 0.0;
  double least = 0.0;
};

inline CpuTimes Times(std::vector<double> values) {
  std::ranges::sort(values);
  return {.median = values[values.size() / 2], .least = values.front()};
}

}  // namespace tw_test
