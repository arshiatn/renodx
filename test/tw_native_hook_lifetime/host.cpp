#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#define CHECK(x)                                                        \
  do {                                                                  \
    if (!(x)) {                                                         \
      std::printf("FAIL %d: %s (%lu)\n", __LINE__, #x, GetLastError()); \
      std::exit(1);                                                     \
    }                                                                   \
  } while (false)
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::puts(message); }
static volatile int calls = 0;
__declspec(noinline) static float* __fastcall Distances(void*, void*, float* out, uint32_t, uint32_t, uint32_t, uint32_t) {
  calls = calls + 1;
  for (int i = 0; i < 18; ++i) out[i] = 10.f;
  return out;
}
__declspec(noinline) static void __fastcall Scrub(uint8_t*, void*, uint32_t, const float*, uint32_t, uint32_t, uint32_t) {
  calls = calls + 1;
}
// As the game's engine values: in the game's image, which stays while the addon's goes.
static float scaled_value = 10.f;
static float reset_value = 10.f;
static uint8_t flag_value = 0;
static float constant_value = 10.f;
constexpr int32_t WHOLE_GAME_VALUE = 123456789;
static int32_t whole_value = WHOLE_GAME_VALUE;
int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  CHECK(argc == 2);
  const int stage = std::atoi(argv[1]);
  auto distance_call = &Distances;
  decltype(distance_call) volatile invoke_distance = distance_call;
  decltype(&Scrub) volatile invoke_scrub = &Scrub;
  std::array<float, 18> out;
  HMODULE module = LoadLibraryW(L"native_hooks_test.dll");
  CHECK(module);
  auto install = reinterpret_cast<int (*)(void*, void*)>(GetProcAddress(module, "InstallTest"));
  auto remove = reinterpret_cast<int (*)(int)>(GetProcAddress(module, "RemoveTest"));
  auto reactivate = reinterpret_cast<int (*)()>(GetProcAddress(module, "ReactivateTest"));
  auto engine_values = reinterpret_cast<int (*)(float*, float*, uint8_t*, float*, int)>(GetProcAddress(module, "EngineValues"));
  CHECK(install && remove && reactivate && engine_values);
  CHECK(engine_values(&scaled_value, &reset_value, &flag_value, &constant_value, 0) == 0);
  auto* mapped_value = static_cast<float*>(VirtualAlloc(nullptr, 2 * sizeof(float), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  CHECK(mapped_value != nullptr);
  *mapped_value = 10.f;
  auto mapped = reinterpret_cast<int (*)(float*, int)>(GetProcAddress(module, "MappedValue"));
  CHECK(mapped != nullptr && mapped(mapped_value, 0) == 0);
  auto whole = reinterpret_cast<int (*)(int32_t*, int32_t, int)>(GetProcAddress(module, "WholeNumber"));
  CHECK(whole != nullptr && whole(&whole_value, WHOLE_GAME_VALUE, 0) == 0);
  CHECK(install(reinterpret_cast<void*>(distance_call), reinterpret_cast<void*>(&Scrub)) == 1);
  invoke_distance(nullptr, nullptr, out.data(), 0, 0, 0, 0);
  CHECK(out[0] == 20.f);
  CHECK(remove(stage) == (stage == 0 ? 0 : 2));
  CHECK(FreeLibrary(module));
  CHECK((GetModuleHandleW(L"native_hooks_test.dll") != nullptr) == (stage != 0));
  // Both calls remain valid after the host releases its module reference. The
  // scrub callback must bypass before dereferencing this deliberately null model.
  invoke_distance(nullptr, nullptr, out.data(), 0, 0, 0, 0);
  CHECK(out[0] == 10.f);
  invoke_scrub(nullptr, nullptr, 0, nullptr, 0, 0, 0);
  module = LoadLibraryW(L"native_hooks_test.dll");
  CHECK(module);
  install = reinterpret_cast<int (*)(void*, void*)>(GetProcAddress(module, "InstallTest"));
  remove = reinterpret_cast<int (*)(int)>(GetProcAddress(module, "RemoveTest"));
  reactivate = reinterpret_cast<int (*)()>(GetProcAddress(module, "ReactivateTest"));
  engine_values = reinterpret_cast<int (*)(float*, float*, uint8_t*, float*, int)>(GetProcAddress(module, "EngineValues"));
  CHECK(engine_values && scaled_value == 20.f && flag_value == 1 && constant_value == 10.f);
  CHECK(engine_values(&scaled_value, &reset_value, &flag_value, &constant_value, 2) == 0);
  CHECK(engine_values(&scaled_value, &reset_value, &flag_value, &constant_value, 1) == 0);
  mapped = reinterpret_cast<int (*)(float*, int)>(GetProcAddress(module, "MappedValue"));
  CHECK(mapped != nullptr && mapped(mapped_value, 1) == 0);
  whole = reinterpret_cast<int (*)(int32_t*, int32_t, int)>(GetProcAddress(module, "WholeNumber"));
  CHECK(whole != nullptr && whole(&whole_value, WHOLE_GAME_VALUE, 1) == 0);
  if (stage != 0)
    CHECK(reactivate());
  else
    CHECK(install(reinterpret_cast<void*>(distance_call), reinterpret_cast<void*>(&Scrub)) == 1);
  CHECK(remove(0) == 0);
  CHECK(FreeLibrary(module));
  CHECK((GetModuleHandleW(L"native_hooks_test.dll") != nullptr) == (stage != 0));
  std::printf("PASS stage %d: actual callbacks/Detours, host unload, retained records, retry and reload, engine values kept across an image that saw no frame, a whole number over 2^24 exact\n", stage);
}
