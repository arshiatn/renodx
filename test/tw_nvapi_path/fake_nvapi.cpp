// A DLL with NVIDIA's name that lies beside the test's exe (tests.cpp): its every function answers 0, as a success.
#include <cstdint>

static int __cdecl Succeed() { return 0; }

extern "C" __declspec(dllexport) void* __cdecl nvapi_QueryInterface(uint32_t) { return reinterpret_cast<void*>(&Succeed); }
