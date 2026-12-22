/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <chrono>
#include <mutex>

namespace twattila::dlaa_helper {

// Creates of AMD's contexts one at a time in the process: its published API layer has no lock (api\internal\ffx_api.cpp) and
// statics (ffx_message.cpp) and no text says it is thread safe. RrgLibrary's thread waits for it (rrg_d3d12.hpp); the FSR
// upscaler's and frame generation's maker threads at most RRG_CREATE_WAIT, then they go on without it (an AMD create that
// hangs must not take the upscaler away). No request or present thread takes it. Never deleted: at the process's end the
// library's thread may still be in AMD's code.
inline std::timed_mutex& rrg_create_lock = *new std::timed_mutex;
inline constexpr std::chrono::seconds RRG_CREATE_WAIT{10};

}  // namespace twattila::dlaa_helper
