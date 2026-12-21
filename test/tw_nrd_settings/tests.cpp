// NRD's settings from the helper (dlaa_helper/nrd_d3d12.hpp) against NVIDIA's NRD-Sample (NRDSample.cpp, its sandbox branch
// 515d0d5, unreleased; :lines below are that file's): what Nrd12 and the settings functions hand NRD, read back in stubs
// of NRD's own functions (no NRD.lib). The literals are the sample's, worked out by hand from its lines, not the header's.
// 1. CommonSettings, a row each, over a moving, turned camera with a jittered projection. The jitter's sign and unit come
//    from the projection: a point's pixel with the jitter and without ([NV: NRDSettings.h:124 "sampleUv = pixelUv +
//    cameraJitter"]: the jittered picture shows at pixel p what lies at p + cameraJitter).
// 2. REBLUR's (radiance, occlusion) and SIGMA's settings at 30 / 60 / 121 / 240 fps, on the reset frame and 1, 3, 10 and
//    100 frames after it, the frame rate through NrdFrameClock.
// 3. The frame clock against NRIFramework's formula, and what a reset is: the first frame, `restart`, a skipped frame, a
//    second call in one frame; not a new rect size.
// Prints a FAIL line with the row's name for each row that differs. run.ps1 also builds this against one changed copy of
// the header a row (its mutants), where that row must fail.
// Three of the sample's settings are left at the library's values, without any effect here: disocclusionThresholdAlternate
// (:3945, for its hair: strandMaterialID stays 999 and no threshold mix is bound) and minMaterialForDiffuse /
// minMaterialForSpecular (:608-609: rt_nrd_front.hlsl packs material 0 everywhere).
// isHistoryConfidenceAvailable (:3953) follows with the gradient passes (R-2378 item 9).
#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <set>
#include <string>

#include "nrd_d3d12.hpp"

using Microsoft::WRL::ComPtr;
using twattila::dlaa_helper::Nrd12;
using twattila::dlaa_helper::NrdFrameClock;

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
  ComPtr<IDXGIFactory4> factory;
  ComPtr<IDXGIAdapter> warp;  // no pass runs: any adapter would do, and WARP needs no GPU lock
  constexpr char FINISH[] = "[numthreads(8, 8, 1)] void main() {}";
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC motion = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 16, .Height = 16, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = DXGI_FORMAT_R16G16_FLOAT, .SampleDesc = {.Count = 1}};
  return SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf()))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(warp.GetAddressOf())))
         && SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(helper->device.GetAddressOf())))
         && SUCCEEDED(helper->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(helper->allocator.GetAddressOf())))
         && SUCCEEDED(helper->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, helper->allocator.Get(), nullptr, IID_PPV_ARGS(helper->list.GetAddressOf())))
         && SUCCEEDED(D3DCompile(FINISH, sizeof(FINISH) - 1, "finish", nullptr, nullptr, "main", "cs_5_0", 0, 0, helper->finish.GetAddressOf(), nullptr))
         && SUCCEEDED(helper->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &motion, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr,
                                                              IID_PPV_ARGS(helper->motion.GetAddressOf())));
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
  if (!nrd->Run(helper.list.Get(), 0, last.registers.data(), 70, false, LAST_WIDTH, LAST_HEIGHT, &settings, helper.motion.Get())) return false;
  const uint32_t first_index = common.frameIndex;
  if (!nrd->Run(helper.list.Get(), 0, now.registers.data(), 71, false, RECT_WIDTH, RECT_HEIGHT, &settings, helper.motion.Get())) return false;
  const auto jitter = [&](const std::string& row, const Camera& camera, double width, double height, const float* given) {
    const std::array<double, 2> still = PixelOf(camera.still, POINT, width, height);
    const std::array<double, 2> jittered = PixelOf(camera.registers, POINT, width, height);
    Expect(row + "_x", given[0], still[0] - jittered[0], 2e-3);
    Expect(row + "_y", given[1], still[1] - jittered[1], 2e-3);
  };
  jitter("cameraJitter", now, RECT_WIDTH, RECT_HEIGHT, common.cameraJitter);                  // :3930-3931
  jitter("cameraJitterPrev", last, LAST_WIDTH, LAST_HEIGHT, common.cameraJitterPrev);  // :3932-3933
  const auto matrices = [&](const std::string& row, const Camera& camera, const float* to_view, const float* to_clip) {
    const std::array<double, 4> expected = ClipOf(camera.still, POINT);
    const std::array<double, 4> clip = Through(to_view, to_clip, POINT);
    for (size_t axis = 0; axis < 4; ++axis) Expect(row, clip[axis], expected[axis], 1e-3);
  };
  matrices("matrices", now, common.worldToViewMatrix, common.viewToClipMatrix);               // :3923, :3925
  matrices("matricesPrev", last, common.worldToViewMatrixPrev, common.viewToClipMatrixPrev);  // :3924, :3926
  Expect("motionVectorScale", common.motionVectorScale[0], 1.0 / RECT_WIDTH, 1e-9);           // :3927
  Expect("motionVectorScale", common.motionVectorScale[1], 1.0 / RECT_HEIGHT, 1e-9);          // :3928
  Expect("motionVectorScale", common.motionVectorScale[2], 0.0);                              // :3929 (MV_2D)
  Expect("isMotionVectorInWorldSpace", common.isMotionVectorInWorldSpace ? 1 : 0, 0);         // :3952
  Expect("resourceSize", common.resourceSize[0], TARGET_WIDTH);                               // :3934-3935
  Expect("resourceSize", common.resourceSize[1], TARGET_HEIGHT);
  Expect("resourceSizePrev", common.resourceSizePrev[0], TARGET_WIDTH);  // :3936-3937
  Expect("resourceSizePrev", common.resourceSizePrev[1], TARGET_HEIGHT);
  Expect("rectSize", common.rectSize[0], RECT_WIDTH);  // :3938-3939
  Expect("rectSize", common.rectSize[1], RECT_HEIGHT);
  Expect("rectSizePrev", common.rectSizePrev[0], LAST_WIDTH);  // :3940-3941
  Expect("rectSizePrev", common.rectSizePrev[1], LAST_HEIGHT);
  Expect("viewZScale", common.viewZScale, 1.0);                                      // :3942
  Expect("denoisingRange", common.denoisingRange, 2468.0);                           // :3943, the caller's
  Expect("disocclusionThreshold", common.disocclusionThreshold, 0.01, 1e-9);         // :3944
  Expect("strandMaterialID", common.strandMaterialID, 999.0);                        // no hair: the alternate threshold rests
  Expect("isDisocclusionThresholdMixAvailable", common.isDisocclusionThresholdMixAvailable ? 1 : 0, 0);
  Expect("splitScreen", common.splitScreen, 0.0);                                    // :3946
  Expect("frameIndex", common.frameIndex, first_index + 1.0);                        // :3950
  Expect("rectSize_continues", static_cast<double>(common.accumulationMode), static_cast<double>(nrd::AccumulationMode::CONTINUE));  // :3951
  Expect("isHistoryConfidenceAvailable", common.isHistoryConfidenceAvailable ? 1 : 0, 0);
  Expect("enableValidation", common.enableValidation ? 1 : 0, 0);
  Expect("settings_reach_NRD", given_reblur.maxAccumulatedFrameNum, 17);
  return true;
}

// The sample's (:2199-2221, :605-624, :4204-4206) at a frame rate `frames_since` after a reset.
struct SampleFrames {
  double delta_ms = 0.0;
  uint32_t whole = 0;   // min(max(uint(0.5 fps + 0.5), 1), 60), its fps at most 121
  uint32_t shadow = 0;  // min(uint(0.084 fps + 0.5), 7)
};

// 2.
bool TestSettings(const Helper& helper) {
  constexpr std::array<SampleFrames, 4> RATES = {{
      {.delta_ms = 1000.0 / 30.0, .whole = 15, .shadow = 3},
      {.delta_ms = 1000.0 / 60.0, .whole = 30, .shadow = 5},
      {.delta_ms = 1000.0 / 121.0, .whole = 60, .shadow = 7},
      {.delta_ms = 1000.0 / 240.0, .whole = 60, .shadow = 7},
  }};
  constexpr float CAMPAIGN = 1.f / 25.f;  // the campaign's world units a metre
  constexpr std::array<float, 3> TOWARD = {0.6f, 0.48f, 0.64f};
  const nrd::ReblurSettings library = {};
  const nrd::SigmaSettings library_sigma = {};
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
      const nrd::ReblurSettings radiance = twattila::dlaa_helper::NrdRadianceSettings(fps, counted, 1.f);
      const nrd::ReblurSettings occlusion = twattila::dlaa_helper::NrdOcclusionSettings(fps, counted, CAMPAIGN);
      const nrd::SigmaSettings shadow = twattila::dlaa_helper::NrdShadowSettings(fps, TOWARD);
      if (!nrd->Run(helper.list.Get(), 0, camera.registers.data(), frame, false, RECT_WIDTH, RECT_HEIGHT, &radiance, nullptr)) return false;
      if (since != 0 && since != 1 && since != 3 && since != 10 && since != 100) continue;
      const uint32_t frames = (since < rate.whole) ? since : rate.whole;
      for (const auto& [signal, reblur] : {std::pair<std::string, const nrd::ReblurSettings&>{"radiance", radiance}, {"occlusion", occlusion}}) {
        Expect(signal + ".maxAccumulatedFrameNum", reblur.maxAccumulatedFrameNum, frames);           // :2206-2209
        Expect(signal + ".maxFastAccumulatedFrameNum", reblur.maxFastAccumulatedFrameNum, frames / 5);  // :2210
        Expect(signal + ".maxStabilizedFrameNum", reblur.maxStabilizedFrameNum, frames);             // :2212
        Expect(signal + ".hitDistanceParameters.B", reblur.hitDistanceParameters.B, 0.1, 1e-7);      // the library's (:3758)
        Expect(signal + ".hitDistanceParameters.C", reblur.hitDistanceParameters.C, 20.0);
        Expect(signal + ".enableAntiFirefly", reblur.enableAntiFirefly ? 1 : 0, 1);
        Expect(signal + ".checkerboardMode", static_cast<double>(reblur.checkerboardMode), static_cast<double>(nrd::CheckerboardMode::OFF));  // :607, full
        Expect(signal + ".hitDistanceReconstructionMode", static_cast<double>(reblur.hitDistanceReconstructionMode),
               static_cast<double>(nrd::HitDistanceReconstructionMode::OFF));  // :610, full
        Expect(signal + ".library", reblur.diffusePrepassBlurRadius, library.diffusePrepassBlurRadius);
        Expect(signal + ".library", reblur.specularPrepassBlurRadius, library.specularPrepassBlurRadius);
        Expect(signal + ".library", reblur.maxBlurRadius, library.maxBlurRadius);
        Expect(signal + ".library", reblur.historyFixBasePixelStride, library.historyFixBasePixelStride);
        Expect(signal + ".library", reblur.antilagSettings.luminanceSigmaScale, library.antilagSettings.luminanceSigmaScale);
        Expect(signal + ".library", reblur.antilagSettings.luminanceSensitivity, library.antilagSettings.luminanceSensitivity);
        Expect(signal + ".library", reblur.planeDistanceSensitivity, library.planeDistanceSensitivity);
        Expect(signal + ".library", reblur.roughnessFraction, library.roughnessFraction);
      }
      Expect("radiance.hitDistanceParameters.A", radiance.hitDistanceParameters.A, 3.0);          // :3759
      Expect("occlusion.hitDistanceParameters.A", occlusion.hitDistanceParameters.A, 0.12, 1e-7);  // 3 m of 25 m units
      Expect("radiance.fastHistoryClampingSigmaScale", radiance.fastHistoryClampingSigmaScale, 1.5);  // :614
      Expect("occlusion.fastHistoryClampingSigmaScale", occlusion.fastHistoryClampingSigmaScale, 1.1, 1e-6);  // :619
      Expect("radiance.historyFixFrameNum", radiance.historyFixFrameNum, 3);  // the library's
      Expect("occlusion.historyFixFrameNum", occlusion.historyFixFrameNum, 2);  // :618
      Expect("radiance.minBlurRadius", radiance.minBlurRadius, 1.0);
      Expect("occlusion.minBlurRadius", occlusion.minBlurRadius, 5.0);  // :622
      Expect("radiance.lobeAngleFraction", radiance.lobeAngleFraction, 0.15, 1e-7);
      Expect("occlusion.lobeAngleFraction", occlusion.lobeAngleFraction, 0.5);  // :623
      Expect("sigma.maxStabilizedFrameNum", shadow.maxStabilizedFrameNum, rate.shadow);  // :2215-2217, not held by a reset
      for (size_t axis = 0; axis < 3; ++axis) Expect("sigma.lightDirection", shadow.lightDirection[axis], TOWARD[axis]);  // :4204-4206
      Expect("sigma.planeDistanceSensitivity", shadow.planeDistanceSensitivity, library_sigma.planeDistanceSensitivity);
      Expect("sigma.checkerboardMode", static_cast<double>(shadow.checkerboardMode), static_cast<double>(nrd::CheckerboardMode::OFF));  // :4207, full
    }
  }
  // Below 1 fps the sample still accumulates one frame (:2206's max).
  Expect("one_frame_at_least", twattila::dlaa_helper::NrdRadianceSettings(0.5f, 100, 1.f).maxAccumulatedFrameNum, 1);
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
    if (!nrd->Run(helper.list.Get(), 0, camera.registers.data(), step.frame, step.restart, step.width, RECT_HEIGHT, &settings, nullptr)) return false;
    Expect(step.row + "_mode", static_cast<double>(common.accumulationMode),
           static_cast<double>((step.since == 0) ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE));  // :3951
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
