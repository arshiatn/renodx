// tw_reflex_ping P6: reflex.hpp in a module of its own, as an add-on has it. CONTROL_REFLEX_UNPINNED: without its pin.
#include <windows.h>
#include "../no_dialogs.hpp"
#include "src/games/twattila/reflex.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX Reflex unload test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) void Follow(HWND window) { twattila::reflex::internal::FollowWindow(window); }
extern "C" __declspec(dllexport) void Release() { twattila::reflex::internal::StopPings(); }
