/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "../dlaa_bridge.h"

namespace twattila::dlaa_helper {

// One trace request's materials as the add-on sent them (dlaa_bridge.h RtMaterialData), copied before its answer (main.cpp).
struct MaterialTables {
  // The records under their numbers, RT_MATERIALS at most: those below the request's rt_material_count are written and stay as they are.
  std::shared_ptr<const dlaa_bridge::RtMaterial[]> materials;
  std::vector<dlaa_bridge::RtSurface> surfaces;
  std::vector<std::array<uint8_t, dlaa_bridge::RT_PLACE_ROW_BYTES>> places;
};

}  // namespace twattila::dlaa_helper
