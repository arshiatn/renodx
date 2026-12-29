// The bars of flags.py: the helper's lines that set the cluster operations' flags and ask their sizes (rt_d3d12.hpp), over a made driver
// that notes every question; then the flags of each kind of geometry (Flags below). Exit 0: all hold, 1: not.
#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include <d3d12.h>
#include <dxgi1_6.h>  // nvapi.h names IDXGISwapChain and does not include it

#include <nvapi.h>

#include "src/games/twattila/dlaa_bridge.h"
#include "src/games/twattila/dlaa_helper/rt_cluster_places.hpp"

using namespace twattila;
using namespace twattila::dlaa_helper;

namespace {

using Inputs = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS;
using Requirements = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO;

constexpr uint32_t MASKS = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_ALLOW_OMM;
constexpr uint32_t FAST_TRACE = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_TRACE;
constexpr uint32_t FAST_BUILD = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_BUILD;
constexpr auto TRIANGLES = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLAS_FROM_TRIANGLES;
constexpr auto TEMPLATES = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLUSTER_TEMPLATES_FROM_TRIANGLES;
constexpr auto INSTANCES = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_INSTANTIATE_CLUSTER_TEMPLATES;
constexpr auto STRUCTURE = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_BLAS_FROM_CLAS;

// What driver 595.79 answers for one object on an RTX 5090 (2026-12-26), with the micromaps' flag and without.
uint64_t OneObject(const Inputs& inputs) {
  const bool masks = (inputs.flags & MASKS) != 0;
  switch (inputs.type) {
    case TRIANGLES: return (inputs.trianglesDesc.maxTriangleCountPerArg > 85) ? (masks ? 9088 : 6272) : (masks ? 6272 : 4352);
    case TEMPLATES: return masks ? 3968 : 3072;
    case INSTANCES: return masks ? 8960 : 6272;
    default:        return uint64_t{inputs.clasDesc.maxClasCountPerArg} * (masks ? 88 : 44);
  }
}

struct Helper {
  static constexpr UINT TRANSFER_VERTICES = dlaa_bridge::RT_TRANSFER_WIDTH * dlaa_bridge::RT_TRANSFER_HEIGHT;
  static constexpr UINT DYNAMIC_TRIANGLES = dlaa_bridge::RT_DYNAMIC_TRIANGLES;
  static constexpr uint32_t CLUSTER_TRIANGLES = dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES;
  static constexpr uint32_t TEMPLATE_BUILDS = 16384;
  static constexpr size_t CLUSTER_BLASES = 3;
  static constexpr size_t CLUSTER_RUNS = 4;
  static constexpr size_t CLUSTER_ROOM_BUFFERS = 5;

  struct ClusterRoom {
    uint32_t room = 0;
    uint32_t repairs = 0;
    uint64_t repair_stride = 0;
    Inputs clas_inputs = {};
    Inputs instantiate_inputs = {};
    Inputs repair_inputs = {};
    Inputs blas_inputs = {};
    uint64_t instantiated_bytes = 0;
    std::array<uint64_t, CLUSTER_ROOM_BUFFERS> bytes = {};
  };
  struct SceneSet {
    Inputs cluster_blas_inputs = {};
    uint64_t blases_bytes = 0;
    uint32_t cluster_room = 0;
  };

  struct {
    static ID3D12Device5* Get() { return nullptr; }
  } device_;
  mutable std::vector<Inputs> questions;
  uint32_t cluster_limit_ = 1048576;
  bool tiled_pools_ = true;
  bool cluster_micromaps_ = false;
  std::array<uint64_t, CLUSTER_ROOM_BUFFERS> cluster_room_bytes_ = {};
  std::array<SceneSet, 2> scene_sets_;
  Inputs clas_inputs_ = {};
  Inputs template_inputs_ = {};
  Inputs instantiate_inputs_ = {};
  Inputs repair_inputs_ = {};

  static bool ChecksPlaces() { return false; }
  // RENODX_TW_TEST_CLUSTER_FLAGS unset: NVIDIA's (a helper without that switch doesn't ask).
  struct FastFlags {
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAGS placed = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_BUILD;
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAGS structures = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_BUILD;
  };
  static FastFlags TestClusterFlags() { return {}; }
  static constexpr uint64_t Align(uint64_t value, uint64_t alignment) { return (value + alignment - 1) / alignment * alignment; }

  // The driver's question, by its own name: the helper's lines call this one.
  NvAPI_Status NvAPI_D3D12_GetRaytracingMultiIndirectClusterOperationRequirementsInfo(
      ID3D12Device5* /*device*/, const NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS* params) const {
    const Inputs& inputs = *params->pInput;
    questions.push_back(inputs);
    const bool whole = inputs.mode == NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_IMPLICIT_DESTINATIONS;
    *params->pInfo = {};
    params->pInfo->resultDataMaxSizeInBytes = OneObject(inputs) * (whole ? inputs.maxArgCount : 1);
    params->pInfo->scratchDataSizeInBytes = 65536;
    return NVAPI_OK;
  }

#include "count.inc"
#include "question.inc"
#include "without.inc"
#include "size.inc"

  void SetInputs(bool allowed) {
#include "inputs.inc"
#include "allow.inc"
    allow_micromaps(allowed);
  }

  void UseRoom(const ClusterRoom* made) {
#include "use.inc"
    cluster_room_bytes_ = made->bytes;
  }

  // The inputs of a request's run from triangles, and the room it asks for `count` of them: Record's lines.
  struct Run {
    Inputs inputs;
    Inputs asked;
    uint64_t bytes = 0;
  };
  [[nodiscard]] Run BuiltRun(uint32_t built, uint32_t count) const {
    const RequestCount request_count = {.built = built};
#include "built.inc"
#include "run.inc"
#include "batch.inc"
    const uint64_t bytes = built_batch(count);
    built_inputs = run_of(count);
    return {.inputs = built_inputs, .asked = questions.back(), .bytes = bytes};
  }
};

// The geometry flags: the helper's lines from the bridge's flags on.
struct Flags {
#include "words.inc"
#include "record_flags.inc"
#include "cluster_flags.inc"

  struct Captured {
    D3D12_RAYTRACING_GEOMETRY_FLAGS flags;
    uint64_t layout;
  };
  // A capture, as Record builds it.
  static Captured Capture(const dlaa_bridge::RtCapture& capture, bool masked) {
    const struct {
      bool masked;
    } placement = {masked};
    const uint32_t version = dlaa_bridge::VERSION;
#include "severed.inc"
#include "captured.inc"
#include "layout.inc"
    return {.flags = geometry_flags, .layout = layout_word};
  }
  // A compact draw's templates.
  static D3D12_RAYTRACING_GEOMETRY_FLAGS Draw(uint32_t draw, uint32_t version) {
#include "draws.inc"
    return draw_flags(draw);
  }
};

int failed = 0;

void Check(bool holds, const char* what) {
  std::printf("  %s %s\n", holds ? "ok  " : "FAIL", what);
  if (!holds) ++failed;
}

}  // namespace

int main() {
  constexpr uint32_t ROOM = 32768;
  constexpr uint32_t REPAIRS = REPAIR_STEP;
  constexpr uint32_t SOLDIERS = ROOM;  // the whole room: built with the flag they pass its end
  for (const bool allowed : {true, false}) {
    std::printf(" micromaps %s\n", allowed ? "allowed" : "not allowed by the driver");
    Helper helper;
    helper.SetInputs(allowed);
    Helper::ClusterRoom made;
    Check(helper.SizeClusterRoom(ROOM, REPAIRS, &made), "the room has a size");
    // The repaired clusters are told their places, the others from triangles lie where the driver puts them.
    const auto all = [&](auto type, uint32_t flags, bool repaired = false) {
      const auto of_type = [&](const Inputs& inputs) {
        const bool placed = inputs.mode == NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_EXPLICIT_DESTINATIONS;
        return inputs.type == type && (type != TRIANGLES || placed == repaired);
      };
      return std::ranges::any_of(helper.questions, of_type)
             && std::ranges::all_of(helper.questions, [&](const Inputs& inputs) { return !of_type(inputs) || inputs.flags == flags; });
    };
    const uint32_t masks = allowed ? MASKS : 0;
    Check(all(TRIANGLES, FAST_TRACE), "the room of the clusters from triangles is asked without the micromaps' flag, for fast traces");
    Check(all(TRIANGLES, masks | FAST_TRACE, true), "the repaired ones', which name their template's micromaps, with it");
    Check(all(TEMPLATES, masks | FAST_TRACE), "the templates' with it where micromaps are allowed");
    Check(all(INSTANCES, masks | FAST_BUILD), "their instances', and their real sizes, with it");
    Check(all(STRUCTURE, masks | FAST_BUILD), "the structure over both with it");
    Check(made.repairs == REPAIRS && made.repair_stride == (allowed ? 9088 : 6272), "a repaired cluster has room for its micromaps");
    Check(made.bytes[0] == (uint64_t{ROOM} * ((allowed ? 8960 : 6272) + 6272)) + (REPAIRS * made.repair_stride),
          "the room: every cluster an instance's most and one from triangles', and the repaired ones");
    helper.UseRoom(&made);
    Check(helper.clas_inputs_.flags == (masks | FAST_TRACE) && helper.clas_inputs_.maxArgCount == ROOM, "the inputs keep it for clusters that have micromaps");
    Check(helper.repair_inputs_.type == TRIANGLES && helper.repair_inputs_.flags == (masks | FAST_TRACE) && helper.repair_inputs_.maxArgCount == REPAIRS,
          "and the repaired ones are built with it");
    Check(helper.template_inputs_.flags == (masks | FAST_TRACE) && helper.instantiate_inputs_.flags == (masks | FAST_BUILD)
              && helper.scene_sets_[0].cluster_blas_inputs.flags == (masks | FAST_BUILD),
          "and the builds of the templates, the instances and the structure take it");
    for (const uint32_t built : {SOLDIERS, 0u}) {
      const Helper::Run run = helper.BuiltRun(built, SOLDIERS);
      Check(run.inputs.type == TRIANGLES && run.inputs.flags == FAST_TRACE, (built != 0) ? "soldiers without templates are built without it" : "the captures are built without it");
      Check(run.asked.flags == run.inputs.flags && run.asked.trianglesDesc.maxTriangleCountPerArg == run.inputs.trianglesDesc.maxTriangleCountPerArg,
            "their bytes are asked for the same build");
      Check(run.bytes == uint64_t{SOLDIERS} * ((built != 0) ? 6272 : 4352) && run.bytes <= made.bytes[0] - made.instantiated_bytes - (REPAIRS * made.repair_stride), "and lie inside the room asked for them");
    }
  }
  {
    using namespace dlaa_bridge;
    constexpr auto ONCE = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;
    constexpr auto NONE = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
    constexpr auto SOLID = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    struct Row {
      const char* name;
      uint32_t flags;
      bool masked;  // its alpha test has a mask
      D3D12_RAYTRACING_GEOMETRY_FLAGS capture;
      D3D12_RAYTRACING_GEOMETRY_FLAGS draw;  // as a compact draw: a man who may be cut is solid there, rt_compact knows his cuts
    };
    constexpr std::array ROWS = {
        Row{"a leaf", RT_FOLIAGE, true, NONE, NONE},
        Row{"grass", RT_FOLIAGE | RT_GRASS, true, NONE, NONE},
        Row{"a fence", RT_FOLIAGE | RT_SOLID_CUT_OUT, true, NONE, NONE},
        Row{"a man who may be cut", RT_DYNAMIC | RT_UNIT | RT_SEVERED, false, NONE, SOLID},
        Row{"a card only the sun meets", RT_DYNAMIC | RT_FOLIAGE | RT_GRASS | RT_SUN_ONLY, true, NONE, NONE},
        Row{"smoke", RT_DYNAMIC | RT_FOLIAGE | RT_SMOKE, true, ONCE, ONCE},
        Row{"cloth", RT_THIN, false, ONCE, ONCE},
        Row{"cloth with a mask", RT_THIN | RT_FOLIAGE, true, ONCE, ONCE},
        Row{"a cape that may be cut", RT_DYNAMIC | RT_UNIT | RT_SEVERED | RT_THIN, false, ONCE, ONCE},
        Row{"a solid", RT_DYNAMIC | RT_UNIT, false, SOLID, SOLID},
    };
    std::printf(" geometry flags: each hit once where light is multiplied at it, none for a cut-out, solid for the rest\n");
    for (const Row& row : ROWS) {
      const D3D12_RAYTRACING_GEOMETRY_FLAGS flags = Flags::Capture({.vertex_count = 300, .flags = row.flags}, row.masked).flags;
      Check(flags == row.capture && Flags::Draw(row.flags, VERSION) == row.draw, row.name);
      Check(Flags::ClusterFlags(flags) == ((flags == ONCE) ? 1u << 30 : ((flags == SOLID) ? 1u << 31 : 0u)), "  and the same in its clusters' words");
    }
    Check(Flags::Draw(RT_THIN, 10) == SOLID, "a host from before v11 has no cloth");
    // What an update in place asks (WIRING, DirectX-Specs Raytracing.md:2300-2301): the same corners and the same flags.
    const auto layout = [](uint32_t corners, uint32_t flags, bool masked) { return Flags::Capture({.vertex_count = corners, .flags = flags}, masked).layout; };
    Check(layout(300, RT_FOLIAGE, true) == layout(301, RT_FOLIAGE, true), "two leaves of a size: updated in place");
    Check(layout(300, RT_FOLIAGE, true) != layout(303, RT_FOLIAGE, true), "of two sizes: built anew");
    Check(layout(300, RT_FOLIAGE, true) != layout(300, RT_THIN, false), "a leaf, then cloth of its size: built anew");
    Check(layout(300, RT_FOLIAGE, true) != layout(300, RT_DYNAMIC, false), "a leaf, then a solid of its size: built anew");
    Check(layout(300, RT_THIN, false) != layout(300, RT_DYNAMIC, false), "cloth, then a solid of its size: built anew");
  }
  std::printf("%d failed\n", failed);
  return (failed == 0) ? 0 : 1;
}
