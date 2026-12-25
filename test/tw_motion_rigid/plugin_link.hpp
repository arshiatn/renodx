// What soldier_host.hpp takes of attila64_plugin_link.hpp, which brings the ray tracing with it: this file stands in its place (run.ps1 New-Overlay).
#pragma once

#include <atomic>
#include <cstdint>

#include "src/games/twattila/attila64_plugin/plugin_block.h"
#include "src/games/twattila/attila64_plugin/soldier_key.h"

namespace twattila::attila64_plugin_link {

using SoldierMovesReader = void (*)(uint32_t frame, const attila64_plugin::SoldierKeySlot* keys, uint32_t key_slots, const attila64_plugin::SoldierMove* moves, uint32_t count);
static std::atomic<SoldierMovesReader> soldier_moves_reader = nullptr;

}  // namespace twattila::attila64_plugin_link
