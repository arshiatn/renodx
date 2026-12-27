// NRD's settings from the helper (dlaa_helper/nrd_d3d12.hpp) against NVIDIA's NRD-Sample (NRDSample.cpp, main a4f1be9;
// :lines below are that file's; for the occlusion signals, which main no longer has, its sandbox branch 9262280, "s:"):
// what Nrd12 and the settings functions hand NRD, read back in stubs
// of NRD's own functions (no NRD.lib). Every field of the four structs is compared with a struct filled as the sample's lines
// fill it (from the library's defaults, the literals worked out by hand from its lines, not the header's): FIELDS lists them,
// so a field NRD adds stops the build.
// The helper's own departures are said where they are filled in below: no history confidence, the denoising
// range (each [OURS] in nrd_settings.hpp), no hit distance reconstruction (every texel holds its own ray's).
// 1. CommonSettings, a row each, over a moving, turned camera with a jittered projection. The jitter's sign and unit come
//    from the projection: a point's pixel with the jitter and without ([NV: NRDSettings.h:124 "sampleUv = pixelUv +
//    cameraJitter"]: the jittered picture shows at pixel p what lies at p + cameraJitter), the same whether the rows hold it or
//    a host names it beside rows without it (the Total War games: R-2633, 0 before). Also the first frame, without a
//    motion texture, with one that holds no depth ("flat"), and a play-back's denoiser after Restore against the one it was saved from. `eyed`: rows for places from
//    each frame's own eye (the bridge's rt_eye) give a place from this frame's eye the same clip in both cameras.
//    J2e: with a still camera SIGMA's history texel is the one last frame's jittered camera saw the pixel's surface in, for
//    99.9 % of the pixels at least (bar of 12-20, before any number).
// 2. REBLUR's (radiance, occlusion) and SIGMA's settings at 30 / 60 / 121 / 240 fps, on the reset frame and 1, 3, 10 and
//    100 frames after it, at a metre of 1 and of 1 / 25 unit, whole and quarter rate, the frame rate through NrdFrameClock.
//    And the pair's of resampled light (R-2412) at 24 to 144 fps against RTXDI FullSample's (fdbd9b3 UserInterface.h:237,
//    UserInterface.cpp:1730-1743), every other field the library's.
// 3. The frame clock against NRIFramework's formula, and what a reset is: the first frame, `restart`, a skipped frame, a
//    second call in one frame; not a new rect size.
// Prints a FAIL line with the row's name for each row that differs. run.ps1 also builds this against one changed copy of
// the header a row (its mutants), where that row must fail.
#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "camera_rows.hpp"
#include "nrd_d3d12.hpp"
#include "tw_device.hpp"

using Microsoft::WRL::ComPtr;
using twattila::dlaa_helper::Nrd12;
using twattila::NRD_LIGHT_SECONDS;
using twattila::NRD_RESOLVED_LOBE_FACTOR;
using twattila::NrdFrameClock;
using twattila::NrdRadianceSettings;

// NRD's functions, keeping what they were given.
namespace nrd {
struct Instance {};
}  // namespace nrd

namespace {

nrd::Instance stub_instance;
nrd::CommonSettings common;
nrd::ReblurSettings given_reblur;
std::set<std::string> failed;

void Expect(const std::string& row, double value, double expected, double tolerance = 0.0) {
  if (std::abs(value - expected) <= tolerance) return;
  if (failed.insert(row).second) std::printf("FAIL %s: %.9g, NRD-Sample's %.9g\n", row.c_str(), value, expected);
}

// Every field of `type`, in its order: a structured binding, which does not compile when one is missing.
#define FIELDS(type, ...)                       \
  auto Fields(const type& settings) {           \
    const auto& [__VA_ARGS__] = settings;       \
    return std::tie(__VA_ARGS__);               \
  }                                             \
  std::string Names(const type& /*settings*/) { \
    return #__VA_ARGS__;                        \
  }
FIELDS(nrd::CommonSettings, viewToClipMatrix, viewToClipMatrixPrev, worldToViewMatrix, worldToViewMatrixPrev, worldPrevToWorldMatrix, motionVectorScale,
       motionVectorBias, cameraJitter, cameraJitterPrev, resourceSize, resourceSizePrev, rectSize, rectSizePrev, viewZScale, timeDeltaBetweenFrames, denoisingRange,
       disocclusionThreshold, disocclusionThresholdAlternate, cameraAttachedReflectionMaterialID, strandMaterialID, historyFixAlternatePixelStrideMaterialID,
       strandThickness, splitScreen, printfAt, debug, inputRectOrigin, outputRectOrigin, frameIndex, accumulationMode, isMotionVectorInWorldSpace,
       isHistoryConfidenceAvailable, isDisocclusionThresholdMixAvailable, enableValidation)
FIELDS(nrd::ReblurHitDistanceParameters, A, B, C)
FIELDS(nrd::ReblurAntilagSettings, luminanceSigmaScale, luminanceSensitivity)
FIELDS(nrd::ReblurResponsiveAccumulationSettings, roughnessThreshold, minAccumulatedFrameNum)
FIELDS(nrd::ReblurConvergenceSettings, s, b, p)
FIELDS(nrd::ReblurSettings, hitDistanceParameters, antilagSettings, responsiveAccumulationSettings, convergenceSettings, maxAccumulatedFrameNum,
       maxFastAccumulatedFrameNum, maxStabilizedFrameNum, historyFixFrameNum, historyFixBasePixelStride, historyFixAlternatePixelStride, fastHistoryClampingSigmaScale,
       diffusePrepassBlurRadius, specularPrepassBlurRadius, minHitDistanceWeight, minBlurRadius, maxBlurRadius, lobeAngleFraction, roughnessFraction,
       planeDistanceSensitivity, fireflySuppressorMinRelativeScale, minMaterialForDiffuse, minMaterialForSpecular, checkerboardMode, hitDistanceReconstructionMode,
       enableAntiFirefly, usePrepassOnlyForSpecularMotionEstimation, returnHistoryLengthInsteadOfOcclusion)
FIELDS(nrd::SigmaSettings, lightDirection, planeDistanceSensitivity, maxStabilizedFrameNum, checkerboardMode)

// Every field equal, bit for bit; a row a field: `row`.<its name>.
template <typename T>
void ExpectSame(const std::string& row, const T& given, const T& expected) {
  if constexpr (std::is_array_v<T>) {
    for (size_t index = 0; index < std::extent_v<T>; ++index) Expect(row, given[index], expected[index]);
  } else if constexpr (std::is_class_v<T>) {
    std::istringstream names(Names(given));
    const auto next = [&] {
      std::string name;
      std::getline(names >> std::ws, name, ',');
      return row + "." + name;
    };
    std::apply([&](const auto&... values) { std::apply([&](const auto&... wanted) { (ExpectSame(next(), values, wanted), ...); }, Fields(expected)); }, Fields(given));
  } else {
    Expect(row, static_cast<double>(given), static_cast<double>(expected));
  }
}

}  // namespace

extern "C" {
nrd::Result NRD_CALL nrd::CreateInstance(const InstanceCreationDesc& /*desc*/, Instance*& instance) {
  instance = &stub_instance;
  return Result::SUCCESS;
}
void NRD_CALL nrd::DestroyInstance(Instance& /*instance*/) {}
const nrd::InstanceDesc* NRD_CALL nrd::GetInstanceDesc(const Instance& /*instance*/) {
  static const InstanceDesc desc = {.constantBufferMaxDataSize = 256, .descriptorPoolDesc = {.perSetTexturesMaxNum = 1, .perSetStorageTexturesMaxNum = 1}};
  return &desc;
}
nrd::Result NRD_CALL nrd::SetCommonSettings(Instance& /*instance*/, const CommonSettings& settings) {
  common = settings;
  return Result::SUCCESS;
}
nrd::Result NRD_CALL nrd::SetDenoiserSettings(Instance& /*instance*/, Identifier /*identifier*/, const void* settings) {
  given_reblur = *static_cast<const ReblurSettings*>(settings);
  return Result::SUCCESS;
}
nrd::Result NRD_CALL nrd::GetComputeDispatches(Instance& /*instance*/, const Identifier* /*identifiers*/, uint32_t /*count*/, const DispatchDesc*& dispatches,
                                               uint32_t& dispatch_count) {
  dispatches = nullptr;
  dispatch_count = 0;
  return Result::SUCCESS;
}
}

namespace {

constexpr uint32_t TARGET_WIDTH = 3840;
constexpr uint32_t TARGET_HEIGHT = 2160;
constexpr uint32_t RECT_WIDTH = 2560;
constexpr uint32_t RECT_HEIGHT = 1440;

struct Camera {
  std::array<float, 16> registers = {};  // clip = dot(position, row)
  std::array<float, 16> still = {};      // without the jitter
};

// A camera turned by `yaw` and `pitch` at `eye`, its projection sheared by `shear` (clip units over w).
Camera CameraAt(float yaw, float pitch, const std::array<float, 3>& eye, const std::array<float, 2>& shear, float zoom = 1.f) {
  const std::array<float, 3> forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const std::array<float, 3> right = {std::cos(yaw), 0.f, -std::sin(yaw)};
  const std::array<float, 3> up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]),
                                   (forward[0] * right[1]) - (forward[1] * right[0])};
  const std::array<float, 3> scale = {1.2f * zoom, 2.1333333f * zoom, 1.0001f};  // x, y; z: near 0.5, far 5000
  const auto rows = [&](const std::array<float, 2>& by) {
    std::array<float, 16> made = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      made[axis] = (scale[0] * right[axis]) + (by[0] * forward[axis]);
      made[4 + axis] = (scale[1] * up[axis]) + (by[1] * forward[axis]);
      made[8 + axis] = scale[2] * forward[axis];
      made[12 + axis] = forward[axis];
    }
    for (size_t row = 0; row < 4; ++row) {
      made[(row * 4) + 3] = -((made[row * 4] * eye[0]) + (made[(row * 4) + 1] * eye[1]) + (made[(row * 4) + 2] * eye[2]));
    }
    made[11] -= 0.50005f;
    return made;
  };
  return {.registers = rows(shear), .still = rows({0.f, 0.f})};
}

std::array<double, 4> ClipOf(const std::array<float, 16>& registers, const std::array<float, 3>& point) {
  std::array<double, 4> clip = {};
  for (size_t row = 0; row < 4; ++row) {
    clip[row] = (double{registers[row * 4]} * point[0]) + (double{registers[(row * 4) + 1]} * point[1]) + (double{registers[(row * 4) + 2]} * point[2])
                + registers[(row * 4) + 3];
  }
  return clip;
}

// The pixel (of the rect, y down) a point lies at.
std::array<double, 2> PixelOf(const std::array<float, 16>& registers, const std::array<float, 3>& point, double width, double height) {
  const std::array<double, 4> clip = ClipOf(registers, point);
  return {((clip[0] / clip[3] * 0.5) + 0.5) * width, ((clip[1] / clip[3] * -0.5) + 0.5) * height};
}

// NRD's column-major column-vector matrices: to_clip x to_view x point.
std::array<double, 4> Through(const float* to_view, const float* to_clip, const std::array<float, 3>& point) {
  const std::array<double, 4> world = {point[0], point[1], point[2], 1.0};
  std::array<double, 4> view = {};
  std::array<double, 4> clip = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) view[row] += to_view[(column * 4) + row] * world[column];
  }
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) clip[row] += to_clip[(column * 4) + row] * view[column];
  }
  return clip;
}

constexpr std::array<float, 3> POINT = {12.f, 3.f, 40.f};

struct Helper {
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3DBlob> finish;
  ComPtr<ID3D12Resource> motion;
};

// Null: failed (said).
std::unique_ptr<Nrd12> MakeNrd(const Helper& helper) {
  auto made = std::make_unique<Nrd12>();
  std::string error;
  if (made->Create(helper.device.Get(), nrd::Denoiser::REBLUR_DIFFUSE, 1, TARGET_WIDTH, TARGET_HEIGHT, helper.finish->GetBufferPointer(),
                   helper.finish->GetBufferSize(), &error)) {
    return made;
  }
  std::printf("setup: %s\n", error.c_str());
  return nullptr;
}

bool Setup(Helper* helper) {
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  constexpr char FINISH[] = "[numthreads(8, 8, 1)] void main() {}";
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC motion = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 16, .Height = 16, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = DXGI_FORMAT_R16G16_FLOAT, .SampleDesc = {.Count = 1}};
  return adapter && SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(helper->device.GetAddressOf())))
         && SUCCEEDED(helper->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(helper->allocator.GetAddressOf())))
         && SUCCEEDED(helper->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, helper->allocator.Get(), nullptr, IID_PPV_ARGS(helper->list.GetAddressOf())))
         && SUCCEEDED(D3DCompile(FINISH, sizeof(FINISH) - 1, "finish", nullptr, nullptr, "main", "cs_5_0", 0, 0, helper->finish.GetAddressOf(), nullptr))
         && SUCCEEDED(helper->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &motion, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr,
                                                              IID_PPV_ARGS(helper->motion.GetAddressOf())));
}

// The sample's CommonSettings (:3454-3490) at its first frame, for the rect of a target; the cameras' own fields as `given`
// has them (TestCommon proves those from the projections).
nrd::CommonSettings SampleCommon(const nrd::CommonSettings& given) {
  nrd::CommonSettings expected = {};
  std::memcpy(expected.viewToClipMatrix, given.viewToClipMatrix, sizeof(expected.viewToClipMatrix));                 // :3455
  std::memcpy(expected.viewToClipMatrixPrev, given.viewToClipMatrix, sizeof(expected.viewToClipMatrixPrev));         // :3456
  std::memcpy(expected.worldToViewMatrix, given.worldToViewMatrix, sizeof(expected.worldToViewMatrix));              // :3457
  std::memcpy(expected.worldToViewMatrixPrev, given.worldToViewMatrix, sizeof(expected.worldToViewMatrixPrev));      // :3458
  expected.motionVectorScale[0] = 1.f / RECT_WIDTH;   // :3459
  expected.motionVectorScale[1] = 1.f / RECT_HEIGHT;  // :3460
  expected.motionVectorScale[2] = 1.f;                // :3461, 2.5D motion
  std::memcpy(expected.cameraJitter, given.cameraJitter, sizeof(expected.cameraJitter));      // :3462-3463
  std::memcpy(expected.cameraJitterPrev, given.cameraJitter, sizeof(expected.cameraJitterPrev));  // :3464-3465
  expected.resourceSize[0] = expected.resourceSizePrev[0] = TARGET_WIDTH;   // :3466, :3468
  expected.resourceSize[1] = expected.resourceSizePrev[1] = TARGET_HEIGHT;  // :3467, :3469
  expected.rectSize[0] = expected.rectSizePrev[0] = RECT_WIDTH;             // :3470, :3472
  expected.rectSize[1] = expected.rectSizePrev[1] = RECT_HEIGHT;            // :3471, :3473
  expected.viewZScale = 1.f;                                                // :3474
  expected.denoisingRange = 2468.f;                                         // :3475: what the test sets
  expected.disocclusionThreshold = 0.01f;                                   // :3476
  expected.disocclusionThresholdAlternate = 0.1f;                           // :3477
  expected.splitScreen = 0.f;                                               // :3478, `separator`'s default
  expected.frameIndex = 70;                                                 // :3480
  expected.accumulationMode = nrd::AccumulationMode::CLEAR_AND_RESTART;     // :3481
  expected.isMotionVectorInWorldSpace = false;                              // :3482
  expected.isHistoryConfidenceAvailable = false;  // the helper's, until SHaRC's gradient; the sample's is on with SHaRC (:3483)
  expected.enableValidation = false;              // :3484
  expected.strandMaterialID = 2.f;                // :3488, MATERIAL_ID_HAIR (Shared.hlsli:62): the guide's grass, leaves and cloth
  expected.strandThickness = 80e-6f;              // :3489, PT_STRAND_THICKNESS (Shared.hlsli:100) at a metre a unit
  return expected;
}

// 1.
bool TestCommon(const Helper& helper) {
  const std::unique_ptr<Nrd12> nrd = MakeNrd(helper);
  if (!nrd) return false;
  nrd->denoising_range = 2468.f;
  const nrd::ReblurSettings settings = {.maxAccumulatedFrameNum = 17};
  const Camera last = CameraAt(0.31f, -0.12f, {1.f, 2.f, -3.f}, {0.7f / RECT_WIDTH, -0.4f / RECT_HEIGHT}, 1.1f);
  const Camera now = CameraAt(0.33f, -0.10f, {1.2f, 2.1f, -2.8f}, {-0.5f / RECT_WIDTH, 0.9f / RECT_HEIGHT});
  constexpr uint32_t LAST_WIDTH = 2400;
  constexpr uint32_t LAST_HEIGHT = 1350;
  constexpr float CAMPAIGN_UNITS_PER_METRE = 1.f / 25.f;
  if (!nrd->Run(helper.list.Get(), 0, last.registers, {}, {}, 70, false, LAST_WIDTH, LAST_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) return false;
  nrd::CommonSettings expected = SampleCommon(common);
  expected.motionVectorScale[0] = 1.f / LAST_WIDTH;
  expected.motionVectorScale[1] = 1.f / LAST_HEIGHT;
  expected.rectSize[0] = expected.rectSizePrev[0] = LAST_WIDTH;
  expected.rectSize[1] = expected.rectSizePrev[1] = LAST_HEIGHT;
  ExpectSame("first", common, expected);
  if (!nrd->Run(helper.list.Get(), 0, now.registers, {}, {}, 71, false, RECT_WIDTH, RECT_HEIGHT, CAMPAIGN_UNITS_PER_METRE, &settings, helper.motion.Get(), true)) return false;
  const auto jitter = [&](const std::string& row, const Camera& camera, double width, double height, const float* given) {
    const std::array<double, 2> still = PixelOf(camera.still, POINT, width, height);
    const std::array<double, 2> jittered = PixelOf(camera.registers, POINT, width, height);
    Expect(row + "_x", given[0], still[0] - jittered[0], 2e-3);
    Expect(row + "_y", given[1], still[1] - jittered[1], 2e-3);
  };
  jitter("cameraJitter", now, RECT_WIDTH, RECT_HEIGHT, common.cameraJitter);
  jitter("cameraJitterPrev", last, LAST_WIDTH, LAST_HEIGHT, common.cameraJitterPrev);
  const std::array<nrd::CommonSettings, 1> held = {common};
  const std::unique_ptr<Nrd12> named = MakeNrd(helper);
  if (!named) return false;
  const auto shift = [](const Camera& camera) {
    const std::array<double, 2> still = PixelOf(camera.still, POINT, 1.0, 1.0);
    const std::array<double, 2> jittered = PixelOf(camera.registers, POINT, 1.0, 1.0);
    return std::array<float, 2>{static_cast<float>(jittered[0] - still[0]), static_cast<float>(jittered[1] - still[1])};
  };
  if (!named->Run(helper.list.Get(), 0, last.still, {}, shift(last), 70, false, LAST_WIDTH, LAST_HEIGHT, 1.f, &settings, helper.motion.Get(), true)
      || !named->Run(helper.list.Get(), 0, now.still, {}, shift(now), 71, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) {
    return false;
  }
  jitter("named.cameraJitter", now, RECT_WIDTH, RECT_HEIGHT, common.cameraJitter);
  jitter("named.cameraJitterPrev", last, LAST_WIDTH, LAST_HEIGHT, common.cameraJitterPrev);
  common = held[0];
  const auto matrices = [&](const std::string& row, const Camera& camera, const float* to_view, const float* to_clip) {
    const std::array<double, 4> wanted = ClipOf(camera.still, POINT);
    const std::array<double, 4> clip = Through(to_view, to_clip, POINT);
    for (size_t axis = 0; axis < 4; ++axis) Expect(row, clip[axis], wanted[axis], 1e-3);
  };
  matrices("matrices", now, common.worldToViewMatrix, common.viewToClipMatrix);
  matrices("matricesPrev", last, common.worldToViewMatrixPrev, common.viewToClipMatrixPrev);
  expected = SampleCommon(common);
  std::memcpy(expected.viewToClipMatrixPrev, common.viewToClipMatrixPrev, sizeof(expected.viewToClipMatrixPrev));
  std::memcpy(expected.worldToViewMatrixPrev, common.worldToViewMatrixPrev, sizeof(expected.worldToViewMatrixPrev));
  std::memcpy(expected.cameraJitterPrev, common.cameraJitterPrev, sizeof(expected.cameraJitterPrev));
  expected.rectSizePrev[0] = LAST_WIDTH;
  expected.rectSizePrev[1] = LAST_HEIGHT;
  expected.frameIndex = 71;
  expected.accumulationMode = nrd::AccumulationMode::CONTINUE;
  expected.strandThickness = 80e-6f * CAMPAIGN_UNITS_PER_METRE;
  ExpectSame("common", common, expected);
  Expect("settings_reach_NRD", given_reblur.maxAccumulatedFrameNum, 17);

  const std::array<float, 4> last_eye = {1.f, 2.f, -3.f, 1.f};
  const std::array<float, 4> now_eye = {1.2f, 2.1f, -2.8f, 1.f};
  const auto from_eye = [](const Camera& camera, const std::array<float, 4>& eye) {
    const std::array<double, 16> rows = twattila::frame_history::RowsFromEye(camera.registers, std::span(eye).first<3>());
    std::array<float, 16> stored = {};
    for (size_t element = 0; element < stored.size(); ++element) stored[element] = static_cast<float>(rows[element]);
    return stored;
  };
  const std::array<float, 16> last_rows = from_eye(last, last_eye);
  const std::array<float, 16> now_rows = from_eye(now, now_eye);
  const std::unique_ptr<Nrd12> eyed = MakeNrd(helper);
  if (!eyed) return false;
  if (!eyed->Run(helper.list.Get(), 0, last_rows, last_eye, {}, 70, false, LAST_WIDTH, LAST_HEIGHT, 1.f, &settings, helper.motion.Get(), true)
      || !eyed->Run(helper.list.Get(), 0, now_rows, now_eye, {}, 71, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) {
    return false;
  }
  const auto eyed_matrices = [&](const std::string& row, const Camera& camera, const float* to_view, const float* to_clip) {
    const std::array<double, 4> wanted = ClipOf(camera.still, POINT);
    const std::array<double, 4> clip = Through(to_view, to_clip, {POINT[0] - now_eye[0], POINT[1] - now_eye[1], POINT[2] - now_eye[2]});
    for (size_t axis = 0; axis < 4; ++axis) Expect(row, clip[axis], wanted[axis], 1e-3);
  };
  eyed_matrices("eyed.matrices", now, common.worldToViewMatrix, common.viewToClipMatrix);
  eyed_matrices("eyed.matricesPrev", last, common.worldToViewMatrixPrev, common.viewToClipMatrixPrev);

  // J2e: a still camera, each frame with its own jitter.
  const std::unique_ptr<Nrd12> steady = MakeNrd(helper);
  if (!steady) return false;
  const Camera before = CameraAt(0.31f, -0.12f, {1.f, 2.f, -3.f}, {0.6f / RECT_WIDTH, -0.82f / RECT_HEIGHT});
  const Camera after = CameraAt(0.31f, -0.12f, {1.f, 2.f, -3.f}, {-0.7f / RECT_WIDTH, 0.56f / RECT_HEIGHT});
  if (!steady->Run(helper.list.Get(), 0, before.still, {}, shift(before), 70, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), true)
      || !steady->Run(helper.list.Get(), 0, after.still, {}, shift(after), 71, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) {
    return false;
  }
  std::array<double, 16> drawn = {};
  for (size_t element = 0; element < drawn.size(); ++element) drawn[element] = after.registers[element];
  const std::array<double, 16> to_place = twattila::dlaa_helper::InverseMatrix(drawn.data());
  std::mt19937_64 generator(1222);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(generator); };
  uint32_t seen = 0;
  uint32_t right = 0;
  for (uint32_t sample = 0; sample < 200000; ++sample) {
    const std::array<double, 2> pixel = {std::floor(uniform(0.0, RECT_WIDTH)), std::floor(uniform(0.0, RECT_HEIGHT))};
    const double depth = std::exp(uniform(std::log(2.0), std::log(500.0)));
    const std::array<double, 4> clip = {(((pixel[0] + 0.5) / RECT_WIDTH * 2.0) - 1.0) * depth, (1.0 - ((pixel[1] + 0.5) / RECT_HEIGHT * 2.0)) * depth,
                                        (double{1.0001f} * depth) - double{0.50005f}, depth};
    std::array<float, 3> place = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      double sum = 0.0;
      for (size_t column = 0; column < 4; ++column) sum += to_place[(axis * 4) + column] * clip[column];
      place[axis] = static_cast<float>(sum);
    }
    const std::array<double, 2> was = PixelOf(before.registers, place, RECT_WIDTH, RECT_HEIGHT);
    if (was[0] < 0.0 || was[1] < 0.0 || was[0] >= RECT_WIDTH || was[1] >= RECT_HEIGHT) continue;
    ++seen;
    // [NV: NRD SIGMA_TemporalStabilization.cs.hlsl:138 "smbPixelUv = pixelUv + mv.xy + jitter - jitterPrev", a penumbra of half a pixel
    // at least; Sigma.cpp:132-133 the two over the rect], the motion 0.
    right += (std::floor(pixel[0] + 0.5 + common.cameraJitter[0] - common.cameraJitterPrev[0]) == std::floor(was[0])
              && std::floor(pixel[1] + 0.5 + common.cameraJitter[1] - common.cameraJitterPrev[1]) == std::floor(was[1])) ? 1u : 0u;
  }
  std::printf("J2e: %.3f %% of %u pixels (bar 99.9)\n", 100.0 * right / seen, seen);
  Expect("J2e", 100.0 * right / seen, 100.0, 0.1);

  // Without a motion texture NRD follows the camera by the matrices alone, its IN_MV world-space motion of 0 [NV: NRD
  // README.md:882].
  const std::unique_ptr<Nrd12> still = MakeNrd(helper);
  if (!still) return false;
  if (!still->Run(helper.list.Get(), 0, now.registers, {}, {}, 70, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, true)) return false;
  // The helper's own, set by no caller: past every surface (the games' far planes end below 20 km), short of what
  // rt_nrd_front.hlsl gives the sky (SKY_VIEW_Z, 1e7).
  if (!(common.denoisingRange > 1e5f && common.denoisingRange < 1e7f)) Expect("still.denoisingRange", common.denoisingRange, 1e6);
  expected = SampleCommon(common);
  expected.denoisingRange = common.denoisingRange;
  expected.motionVectorScale[0] = expected.motionVectorScale[1] = expected.motionVectorScale[2] = 0.f;
  expected.isMotionVectorInWorldSpace = true;
  ExpectSame("still", common, expected);

  // A motion texture whose host says nothing of its depth (an older add-on, another game): 2D motion.
  const std::unique_ptr<Nrd12> flat = MakeNrd(helper);
  if (!flat) return false;
  if (!flat->Run(helper.list.Get(), 0, now.registers, {}, {}, 70, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), false)) return false;
  expected = SampleCommon(common);
  expected.denoisingRange = common.denoisingRange;
  expected.motionVectorScale[2] = 0.f;
  ExpectSame("flat", common, expected);

  // A play-back's denoiser goes on as the one it was saved from.
  if (!still->Run(helper.list.Get(), 0, last_rows, last_eye, {}, 71, false, LAST_WIDTH, LAST_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) return false;
  const std::unique_ptr<Nrd12> restored = MakeNrd(helper);
  if (!restored) return false;
  restored->Restore(still->Saved());
  Expect("restored_since", restored->FramesSinceReset(72, false), still->FramesSinceReset(72, false));
  if (!still->Run(helper.list.Get(), 0, now_rows, now_eye, {}, 72, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) return false;
  const nrd::CommonSettings saved_from = common;
  if (!restored->Run(helper.list.Get(), 0, now_rows, now_eye, {}, 72, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, helper.motion.Get(), true)) return false;
  ExpectSame("restored", common, saved_from);
  return true;
}

// The sample's (:1771-1789, :547-556, :3729-3731) at a frame rate `frames_since` after a reset.
struct SampleFrames {
  double delta_ms = 0.0;
  uint32_t whole = 0;      // min(max(uint(0.33 fps + 0.5), 1), 60), its fps at most 121
  uint32_t occlusion = 0;  // the same of 0.5 s (s:29)
  uint32_t shadow = 0;     // min(uint(0.084 fps + 0.5), 7)
};

// The sample's GetDefaultReblurSettings (:547-558; the occlusion's s:616-624) with its frames of :1775-1780 and its hit
// distances of :3744-3746.
nrd::ReblurSettings SampleReblur(const SampleFrames& rate, uint32_t frames_since, float units_per_metre, bool occlusion, bool quarter) {
  nrd::ReblurSettings expected = {};
  expected.checkerboardMode = nrd::CheckerboardMode::OFF;  // :549
  expected.minMaterialForDiffuse = 0.f;   // :550; vk_denoise_nrd nrd_sample.cpp:786-807
  expected.minMaterialForSpecular = 2.f;  // the same lines (this sample's 1 keeps metal apart, :551: the guide has none)
  expected.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::OFF;  // the helper's; the sample's lobes are drawn by chance (:552)
  const uint32_t whole = occlusion ? rate.occlusion : rate.whole;
  const uint32_t frames = (frames_since < whole) ? frames_since : whole;
  expected.maxAccumulatedFrameNum = frames;          // :1775-1777, :553
  expected.maxFastAccumulatedFrameNum = frames / 5;  // :1778, :554
  expected.maxStabilizedFrameNum = frames;           // :1780, :555
  expected.fastHistoryClampingSigmaScale = 1.5f;     // :556
  if (occlusion) {
    expected.historyFixFrameNum = 2;                // s:618
    expected.fastHistoryClampingSigmaScale = 1.1f;  // s:619
    expected.minBlurRadius = 5.f;                   // s:622
    expected.lobeAngleFraction = 0.5f;              // s:623
  }
  expected.hitDistanceParameters.A = 3.f * units_per_metre;  // :255, :3745; B and C the library's (:3744)
  // NVIDIA's advice for quarter rate (README.md:936), its number NVIDIA's default until NRD 4.17.0 (OP-074); the sample has no such rate.
  if (quarter) expected.antilagSettings.luminanceSigmaScale = 4.f;
  return expected;
}

// 2.
bool TestSettings(const Helper& helper) {
  constexpr std::array<SampleFrames, 4> RATES = {{
      {.delta_ms = 1000.0 / 30.0, .whole = 10, .occlusion = 15, .shadow = 3},
      {.delta_ms = 1000.0 / 60.0, .whole = 20, .occlusion = 30, .shadow = 5},
      {.delta_ms = 1000.0 / 121.0, .whole = 40, .occlusion = 60, .shadow = 7},
      {.delta_ms = 1000.0 / 240.0, .whole = 40, .occlusion = 60, .shadow = 7},
  }};
  constexpr std::array<float, 3> TOWARD = {0.6f, 0.48f, 0.64f};
  const Camera camera = CameraAt(0.31f, -0.12f, {1.f, 2.f, -3.f}, {0.f, 0.f});
  for (const SampleFrames& rate : RATES) {
    const std::unique_ptr<Nrd12> nrd = MakeNrd(helper);
    if (!nrd) return false;
    NrdFrameClock clock;
    uint32_t frame = 0;
    for (; frame < 8000; ++frame) clock.Tick(frame, frame * rate.delta_ms);
    const float fps = nrd->Fps(clock);
    Expect("fps", fps, std::min(1000.0 / rate.delta_ms, 121.0), 0.02);
    for (uint32_t since = 0; since <= 100; ++since, ++frame) {
      const uint32_t counted = nrd->FramesSinceReset(frame, false);
      Expect("frames_since_reset", counted, since);
      const nrd::ReblurSettings settings = NrdRadianceSettings(fps, counted, 1.f, false, NRD_LIGHT_SECONDS, 1.f);
      if (!nrd->Run(helper.list.Get(), 0, camera.registers, {}, {}, frame, false, RECT_WIDTH, RECT_HEIGHT, 1.f, &settings, nullptr, true)) return false;
      if (since != 0 && since != 1 && since != 3 && since != 10 && since != 100) continue;
      for (const float units_per_metre : {1.f, 1.f / 25.f}) {  // the campaign's world unit: 25 m
        for (const bool quarter : {false, true}) {
          nrd::ReblurSettings radiance = SampleReblur(rate, since, units_per_metre, false, quarter);
          ExpectSame("radiance", NrdRadianceSettings(fps, counted, units_per_metre, quarter, NRD_LIGHT_SECONDS, 1.f), radiance);
          radiance.lobeAngleFraction *= 1.333f;  // :3751-3752, SH resolved
          ExpectSame("resolved", NrdRadianceSettings(fps, counted, units_per_metre, quarter, NRD_LIGHT_SECONDS, NRD_RESOLVED_LOBE_FACTOR), radiance);
          ExpectSame("occlusion", twattila::NrdOcclusionSettings(fps, counted, units_per_metre, quarter),
                     SampleReblur(rate, since, units_per_metre, true, quarter));
        }
      }
      nrd::SigmaSettings shadow = {};
      for (size_t axis = 0; axis < 3; ++axis) shadow.lightDirection[axis] = TOWARD[axis];  // :3729-3731
      shadow.maxStabilizedFrameNum = rate.shadow;             // :1783-1785, not held by a reset
      ExpectSame("sigma", twattila::NrdShadowSettings(fps, TOWARD), shadow);
      shadow.maxStabilizedFrameNum = 0;  // Built-in: no history [NV: NRDSettings.h SigmaSettings], all else as above
      ExpectSame("sigma without history", twattila::NrdShadowSettings(fps, TOWARD, false), shadow);
    }
  }
  // FullSample's 0.334 s: min(uint(0.334 fps + 0.5), 40), a sixth of it (2 at least) for the fast history.
  struct ResampledFrames {
    float fps = 0.f;
    uint32_t whole = 0;
    uint32_t fast = 0;
  };
  constexpr std::array<ResampledFrames, 6> RESAMPLED = {{{24.f, 8, 2}, {30.f, 10, 2}, {60.f, 20, 3}, {100.f, 33, 5}, {121.f, 40, 6}, {144.f, 40, 6}}};
  for (const ResampledFrames& rate : RESAMPLED) {
    for (const float units_per_metre : {1.f, 1.f / 25.f}) {
      nrd::ReblurSettings expected = {};
      expected.maxAccumulatedFrameNum = rate.whole;
      expected.maxFastAccumulatedFrameNum = rate.fast;
      expected.maxStabilizedFrameNum = rate.whole;
      expected.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3;
      expected.enableAntiFirefly = true;
      expected.minMaterialForDiffuse = 0.f;  // as the radiance's
      expected.minMaterialForSpecular = 2.f;
      expected.hitDistanceParameters.A = 3.f * units_per_metre;  // the front's packing
      ExpectSame("resampled", twattila::NrdResampledSettings(rate.fps, units_per_metre), expected);
    }
  }
  // Below 1 fps the sample still accumulates one frame (:1775's max).
  Expect("one_frame_at_least", NrdRadianceSettings(0.5f, 100, 1.f, false, NRD_LIGHT_SECONDS, 1.f).maxAccumulatedFrameNum, 1);
  return true;
}

// 3.
bool TestResets(const Helper& helper) {
  // NRIFramework's Timer::UpdateFrameTime: n = (1000 / smoothed) x 0.2 s, smoothed += (delta - smoothed) / (1 + n), from 1.
  NrdFrameClock clock;
  double smoothed = 1.0;
  double now = 5.0;
  clock.Tick(10, now);
  for (uint32_t frame = 11; frame < 400; ++frame) {
    const double delta = (frame % 3 == 0) ? 25.0 : 11.0;
    now += delta;
    clock.Tick(frame, now);
    clock.Tick(frame, now + 3.0);  // the frame's second request
    smoothed += (delta - smoothed) / (1.0 + ((1000.0 / smoothed) * 0.2));
    Expect("clock", clock.SmoothedMs(), smoothed, 1e-3);
  }
  clock.Tick(900, now + 60000.0);  // back after frames without a request
  Expect("clock_gap", clock.SmoothedMs(), smoothed, 1e-3);

  const std::unique_ptr<Nrd12> nrd = MakeNrd(helper);
  if (!nrd) return false;
  nrd->fixed_frame_ms = 20.f;
  Expect("fixed_fps", nrd->Fps(clock), 50.0, 1e-3);
  const Camera camera = CameraAt(0.31f, -0.12f, {1.f, 2.f, -3.f}, {0.f, 0.f});
  const nrd::ReblurSettings settings = {};
  struct Step {
    std::string row;
    uint32_t frame = 0;
    bool restart = false;
    uint32_t width = RECT_WIDTH;
    uint32_t since = 0;
  };
  const std::array<Step, 9> steps = {{
      {.row = "reset_first", .frame = 1},
      {.row = "continues", .frame = 2, .since = 1},
      {.row = "continues", .frame = 3, .since = 2},
      {.row = "size_change_continues", .frame = 4, .width = RECT_WIDTH - 64, .since = 3},
      {.row = "reset_restart", .frame = 5, .restart = true},
      {.row = "continues", .frame = 6, .since = 1},
      {.row = "reset_gap", .frame = 8},
      {.row = "continues", .frame = 9, .since = 1},
      {.row = "reset_same_frame", .frame = 9},
  }};
  for (const Step& step : steps) {
    Expect(step.row, nrd->FramesSinceReset(step.frame, step.restart), step.since);
    if (!nrd->Run(helper.list.Get(), 0, camera.registers, {}, {}, step.frame, step.restart, step.width, RECT_HEIGHT, 1.f, &settings, nullptr, true)) return false;
    Expect(step.row + "_mode", static_cast<double>(common.accumulationMode),
           static_cast<double>((step.since == 0) ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE));  // :3481
  }
  return true;
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  Helper helper;
  if (!Setup(&helper) || !TestCommon(helper) || !TestSettings(helper) || !TestResets(helper)) {
    std::printf("setup failed\n");
    return 2;
  }
  std::printf("%s (%zu rows differ)\n", failed.empty() ? "PASS" : "FAILED", failed.size());
  return failed.empty() ? 0 : 1;
}
