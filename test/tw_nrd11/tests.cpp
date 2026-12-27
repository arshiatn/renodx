/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's NRD inside the add-on (nrd_d3d11.hpp, class Nrd11) on a D3D11 device of feature level 11_0 alone, over scene.hlsl's picture
// (one ray a pixel). Bars set before the first run, but for the one marked CHANGED.
// D1 REBLUR_DIFFUSE_SH, REBLUR_SPECULAR and REBLUR_SPECULAR_SH, 64 frames with a reset at frame 20, 640 x 360 and 3840 x 2160: no message
//    of the debug layer, no pass over 8 write views, every number finite, not black.
//    The validation pass, never dispatched here, has a typed read too: which shaders do is said, what is made without the option is D6's.
// D2 the proof: the same picture through Nrd12 (helper.cpp: D3D12, the helper's own library) and through Nrd11, 32 frames of 16.66 ms, three
//    cameras (still; moving, no texture of motion; moving, a walker and his motion): mean luminance within 1 %, 99 % of the pixels within
//    5 % (of the pixel or of the picture's mean, the larger), after frame 3 and after frame 31. NRD's DXIL shaders use quads, its DXBC ones
//    can not: equal bits are not expected.
//    SH1's direction the same way, against SH0's luminance.
// D4 nrd/reblur_temporal.hlsli's loads in the place of the gathers NRD's own shader does from a R16_UINT texture (neither D3D11 nor D3D12 lists
//    gather4 for a UINT format; this card reads it as NRD means it).
//    The loads: loads.hlsl, each four of them against this card's gather, at every place of a texture and past its edges: the same numbers.
//    Our build: the same file with her gathers (run.ps1 makes it) is NRD's own shader, byte for byte.
//    The pictures against NRD's own shader, after frames 3, 11 and 19, over the whole textures and over a part of them that grows, the camera
//    moving: the diffuse the same bits; the specular every pixel within 5 % and the mean within .01 %. There fxc writes the first two terms of
//    one mean of four history lengths as mul + mad beside the loads and as dp2 beside the gathers: the only arithmetic the two listings
//    do not share, apart from the loads' own places.
//    CHANGED after the first two runs: the same bits were asked of the specular too, last of a third picture, the same file with her
//    gathers, which is her own shader once more.
// W  the wiring: what NRD is told in each of those frames (CommonSettings) is the same on both sides: matrices within 1e-4, the jitter
//    within 1e-5, all else equal.
// D3 the compute stage, the render targets and the predicate are the game's again, its target's content untouched, and a predicate that
//    would skip every dispatch changes nothing in the output.
// D6 a device without typed reads (the stabilization's shader is never made, the picture stays), a refused shader (a reason, then the next
//    Run starts anew), a refused texture (a reason), a texture nobody made (a reason), a camera NRD does not take (no reason: this frame alone).
// D7 made and destroyed 50 times with other sizes between: as many nrd::DestroyInstance as CreateInstance, the device's live objects as
//    before.
// D8 a rect of 2227 x 1253 in 3840 x 2160, then the whole, without a reset; beside the rect the inputs and the outputs hold a loud light:
//    every output pixel as with black there, and beside the rect nothing written.
//    CHANGED after the first runs: judged where a surface is. NRD writes nothing where the sky is (its passes return there), so the light
//    the test itself put into the output stayed in those pixels. And it is put beside the rect alone, no longer into the whole output.
//    It found NRD reading its own memory past the rect, never cleared: the textures begin as zeros since then.
// M  2.5D motion (OP-257): a walker comes straight at a still camera, 0.2 m a frame, his front 5.2 m away in frame 31 (NRD drops the history
//    of a depth 1 % off), through Nrd11 and through Nrd12. The noise that is left on him in frame 31: the spread of his pixels' luminance
//    over eight plays with other rays, over their mean. The truth is NRD's own 3D form of the same motion in the same frames, metres in the
//    world, through Nrd11 [NV: NRDSettings.h isMotionVectorInWorldSpace; REBLUR_TemporalAccumulation.cs.hlsl "Xprev += mv"]: with the motion's z
//    the noise is within 10 % of it (D2's 5 % between the two sides and as much for the two forms' rounding) and the mean within 1 % (D2's).
//    Without z (2D motion, before), and with z's sign turned, at least 1.5 x the noise with it. A matte walker's light: at most 1.25 x the noise
//    of the walker who stood there all the time.
//    CHANGED after the first run: the 1.25 x was asked of the shine too. NRD keeps less of a shine whose view turns (surfaceHistoryConfidence,
//    the same file), so the walker who stands is no truth for it; the 3D form is.
// T  a report for a quiet card (part t alone): ms of a Run on each side at 1920 x 1080 and 3840 x 2160.
// tests.exe <folder of scene.cso, finish.cso, helper.dll> <parts, such as 1234678m or t> [small: D2 at 640 x 360 alone]
#include <windows.h>

#include <d3d11_3.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <NRD.h>

namespace {
nrd::CommonSettings told;
bool world_motion = false;  // Play::world_motion of the frame that runs
int instances_made = 0;
int instances_gone = 0;
}  // namespace

namespace nrd {
inline Result KeepCommonSettings(Instance& instance, const CommonSettings& common) {
  told = common;
  if (world_motion) {
    told.isMotionVectorInWorldSpace = true;
    std::ranges::fill(told.motionVectorScale, 1.f);
  }
  return SetCommonSettings(instance, told);
}
inline Result CountedCreateInstance(const InstanceCreationDesc& desc, Instance*& instance) {
  ++instances_made;
  return CreateInstance(desc, instance);
}
inline void CountedDestroyInstance(Instance& instance) {
  ++instances_gone;
  DestroyInstance(instance);
}
}  // namespace nrd
#define SetCommonSettings KeepCommonSettings
#define CreateInstance CountedCreateInstance
#define DestroyInstance CountedDestroyInstance
#include "nrd_d3d11.hpp"
#include <gathers_diffuse_sh.h>
#include <gathers_specular.h>
#include <gathers_specular_sh.h>
#include <loads.h>
#undef SetCommonSettings
#undef CreateInstance
#undef DestroyInstance
#include "scene.hpp"
#include "tw_device.hpp"

using Microsoft::WRL::ComPtr;
using scene::Play;
using scene::Signal;
using twattila::Nrd11;

extern "C" __declspec(dllexport) const char* const NAME = "NRD on Direct3D 11 test";

namespace {

constexpr DXGI_FORMAT SIGNAL_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr std::array<uint32_t, 2> SMALL = {640, 360};
constexpr std::array<uint32_t, 2> LARGE = {3840, 2160};

std::string folder;
bool all_passed = true;

void Judge(const std::string& row, bool passed, const std::string& said) {
  std::printf("%s %s: %s\n", passed ? "PASS" : "FAIL", row.c_str(), said.c_str());
  all_passed = all_passed && passed;
}

template <typename... Values>
std::string Text(const char* format, Values... values) {
  std::array<char, 512> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

struct Card {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11InfoQueue> messages;
  ComPtr<ID3D11ComputeShader> scene;
  ComPtr<ID3D11ComputeShader> mark;
  ComPtr<ID3D11Buffer> constants;

  // Messages of the debug layer but for the plain information, printed (the first ones) and taken off.
  size_t Messages() const {
    size_t count = 0;
    for (UINT64 index = 0; messages && index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> data(bytes);
      auto* const message = reinterpret_cast<D3D11_MESSAGE*>(data.data());
      if (FAILED(messages->GetMessage(index, message, &bytes)) || message->Severity == D3D11_MESSAGE_SEVERITY_INFO) continue;
      if (++count <= 5) std::printf("  debug layer: %s\n", message->pDescription);
    }
    if (messages) messages->ClearStoredMessages();
    return count;
  }
};

std::optional<Card> MakeCard(bool debug) {
  Card card;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;  // the Total War games' own
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  const auto shader = [&](const char* name, ComPtr<ID3D11ComputeShader>* made) {
    std::ifstream file(folder + "\\" + name + ".cso", std::ios::binary);
    const std::vector<char> code(std::istreambuf_iterator<char>(file), {});
    return SUCCEEDED(card.device->CreateComputeShader(code.data(), code.size(), nullptr, made->GetAddressOf()));
  };
  const D3D11_BUFFER_DESC constants = {.ByteWidth = sizeof(scene::Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, debug ? D3D11_CREATE_DEVICE_DEBUG : 0, &LEVEL, 1, D3D11_SDK_VERSION, card.device.GetAddressOf(),
                                  nullptr, card.context.GetAddressOf()))
      || !shader("scene", &card.scene) || !shader("mark", &card.mark)
      || FAILED(card.device->CreateBuffer(&constants, nullptr, card.constants.GetAddressOf())) || (debug && FAILED(card.device.As(&card.messages)))) {
    return std::nullopt;
  }
  if (debug) card.messages->SetMessageCountLimit(~UINT64{0});
  return card;
}

// Nrd11 with a signal's inputs and outputs.
struct Denoiser {
  Nrd11 nrd;
  std::array<const Nrd11::Texture*, 5> inputs = {};  // scene.hlsl's u0 on
  std::array<const Nrd11::Texture*, 2> outputs = {};

  bool Create(ID3D11Device* device, Signal signal, const std::array<uint32_t, 2>& textures, std::string* error) {
    const auto& types = scene::RESOURCES[static_cast<size_t>(signal)];
    if (!nrd.Create(device, scene::DENOISERS[static_cast<size_t>(signal)], textures[0], textures[1], error)) return false;
    nrd.fixed_frame_ms = scene::FRAME_MS;
    const bool two = scene::Outputs(signal) == 2;
    inputs = {nrd.Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT), nrd.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM),
              nrd.Add(nrd::ResourceType::IN_MV, Nrd11::MOTION_FORMAT), nrd.Add(types[0], SIGNAL_FORMAT), two ? nrd.Add(types[1], SIGNAL_FORMAT) : nullptr};
    outputs = {nrd.Add(types[2], SIGNAL_FORMAT), two ? nrd.Add(types[3], SIGNAL_FORMAT) : nullptr};
    return std::ranges::all_of(std::span(inputs).first(two ? 5 : 4), [](const auto* texture) { return texture != nullptr; }) && outputs[0] != nullptr
           && (!two || outputs[1] != nullptr);
  }
};

void DrawScene(const Card& card, const Denoiser& denoiser, const Play& play, uint32_t frame, const std::array<uint32_t, 2>& rect, float fill) {
  const scene::Constants constants = scene::ConstantsAt(play, frame, rect, fill);
  card.context->UpdateSubresource(card.constants.Get(), 0, nullptr, &constants, 0, 0);
  std::array<ID3D11UnorderedAccessView*, 5> writes = {};
  std::ranges::transform(denoiser.inputs, writes.begin(), [](const auto* texture) { return texture != nullptr ? texture->write.Get() : nullptr; });
  card.context->CSSetShader(card.scene.Get(), nullptr, 0);
  card.context->CSSetConstantBuffers(0, 1, card.constants.GetAddressOf());
  card.context->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
  card.context->Dispatch((play.textures[0] + 7) / 8, (play.textures[1] + 7) / 8, 1);
  writes = {};
  card.context->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
}

twattila::frame_history::HistoryCameras CamerasAt(const Play& play, uint32_t frame, const std::array<uint32_t, 2>& rect, const std::array<uint32_t, 2>& last_rect) {
  const scene::Camera now = scene::CameraAt(play, frame, rect);
  const scene::Camera last = scene::CameraAt(play, (frame == 0) ? 0 : (frame - 1), last_rect);
  twattila::frame_history::HistoryCameras cameras = {
      .view_projection = now.rows,
      .previous_view_projection = last.rows,
      .jitter = {2.f * now.drawn_jitter[0], -2.f * now.drawn_jitter[1]},
      .previous_jitter = {2.f * last.drawn_jitter[0], -2.f * last.drawn_jitter[1]},
  };
  // Last frame's rows for places from this frame's eye.
  const std::array<float, 3> step = {now.eye[0] - last.eye[0], now.eye[1] - last.eye[1], now.eye[2] - last.eye[2]};
  for (size_t row = 0; row < 16; row += 4) {
    cameras.previous_view_projection[row + 3] += scene::Dot({last.rows[row], last.rows[row + 1], last.rows[row + 2]}, step);
  }
  return cameras;
}

bool RunFrame(const Card& card, Denoiser* denoiser, const Play& play, uint32_t frame, bool restart, const std::array<uint32_t, 2>& rect, const std::array<uint32_t, 2>& last_rect,
              std::string* error) {
  world_motion = play.world_motion;
  return denoiser->nrd.Run(card.context.Get(), CamerasAt(play, frame, rect, last_rect), frame, restart, rect, 1.f, play.screen_motion, play.motion_depth,
                           scene::Settings(play.signal, denoiser->nrd.FramesSinceReset(frame, restart)), error);
}

// A texture's values, `CHANNELS` of them a pixel.
template <typename Value = uint16_t, size_t CHANNELS = 4>
std::vector<Value> ReadBack(const Card& card, ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11Texture2D> staging;
  D3D11_TEXTURE2D_DESC desc = {};
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(resource.As(&texture))) return {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (FAILED(card.device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {};
  card.context->CopyResource(staging.Get(), texture.Get());
  if (FAILED(card.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<Value> pixels(size_t{desc.Width} * desc.Height * CHANNELS);
  for (size_t y = 0; y < desc.Height; ++y) {
    std::memcpy(pixels.data() + (y * desc.Width * CHANNELS), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), desc.Width * CHANNELS * sizeof(Value));
  }
  card.context->Unmap(staging.Get(), 0);
  return pixels;
}

struct Difference {
  double mean = 0.0;       // `a`'s luminance
  double mean_other = 0.0;
  double within = 0.0;     // the share of pixels within 5 % of `b`'s, or of `scale` where that is more
  size_t beyond = 0;       // the others
  double largest = 0.0;    // `a`'s most
  size_t not_finite = 0;   // in either, any channel
  size_t other_bits = 0;   // values that are not the same bit by bit, any channel
};

// Two outputs over `rect` of a texture `width` wide: the first channel is NRD's luminance (YCoCg). With `view_z` the surfaces alone. `scale`:
// 0 is `b`'s mean; more is SH1's, whose first three channels are a direction: each within the bar.
Difference Compare(const uint16_t* a, const uint16_t* b, uint32_t width, const std::array<uint32_t, 2>& rect, const float* view_z = nullptr, double scale = 0.0) {
  Difference made;
  const auto row_of = [&](const uint16_t* pixels, size_t y, std::vector<float>* row) {
    DirectX::PackedVector::XMConvertHalfToFloatStream(row->data(), sizeof(float), pixels + (y * width * 4), sizeof(uint16_t), row->size());
  };
  std::vector<float> row_a(size_t{rect[0]} * 4);
  std::vector<float> row_b(size_t{rect[0]} * 4);
  const auto judged = [&](size_t x, size_t y) { return view_z == nullptr || view_z[(y * width) + x] < twattila::NRD_DENOISING_RANGE; };
  double count = 0.0;
  for (size_t y = 0; y < rect[1]; ++y) {
    for (size_t x = 0; x < rect[0]; ++x) count += judged(x, y) ? 1.0 : 0.0;
  }
  for (size_t y = 0; y < rect[1]; ++y) {
    row_of(a, y, &row_a);
    row_of(b, y, &row_b);
    for (size_t x = 0; x < row_a.size(); ++x) {
      if (!judged(x / 4, y)) continue;
      made.not_finite += (std::isfinite(row_a[x]) && std::isfinite(row_b[x])) ? 0 : 1;
      made.other_bits += (a[(y * width * 4) + x] != b[(y * width * 4) + x]) ? 1 : 0;
      if ((x % 4) != 0) continue;
      made.mean += row_a[x] / count;
      made.mean_other += row_b[x] / count;
      made.largest = std::max(made.largest, double{row_a[x]});
    }
  }
  for (size_t y = 0; y < rect[1]; ++y) {
    row_of(a, y, &row_a);
    row_of(b, y, &row_b);
    for (size_t x = 0; x < row_a.size(); x += 4) {
      if (!judged(x / 4, y)) continue;
      const auto beyond = [&](size_t channel) {
        const double bar = 0.05 * std::max(std::abs(double{row_b[x + channel]}), (scale > 0.0) ? scale : made.mean_other);
        return std::abs(double{row_a[x + channel]} - double{row_b[x + channel]}) > bar;
      };
      made.beyond += (beyond(0) || (scale > 0.0 && (beyond(1) || beyond(2)))) ? 1 : 0;
    }
  }
  made.within = 1.0 - (static_cast<double>(made.beyond) / count);
  return made;
}

// D3D_SHADER_REQUIRES_TYPED_UAV_LOAD_ADDITIONAL_FORMATS in a DXBC container's SFI0 part.
bool NeedsTypedReads(const void* bytecode) {
  const auto* const bytes = static_cast<const uint8_t*>(bytecode);
  uint32_t parts = 0;
  std::memcpy(&parts, bytes + 28, sizeof(parts));
  for (uint32_t part = 0; part < parts; ++part) {
    uint32_t offset = 0;
    uint64_t flags = 0;
    std::memcpy(&offset, bytes + 32 + (part * 4), sizeof(offset));
    if (std::memcmp(bytes + offset, "SFI0", 4) != 0) continue;
    std::memcpy(&flags, bytes + offset + 8, sizeof(flags));
    return (flags & 0x800u) != 0;
  }
  return false;
}

void D1() {
  auto card = MakeCard(true);
  if (!card) return Judge("D1 setup", false, "no D3D11 device with the debug layer");
  std::printf("feature level %#x\n", static_cast<unsigned>(card->device->GetFeatureLevel()));
  for (size_t index = 0; index < scene::DENOISERS.size(); ++index) {
    const std::string name = scene::SIGNAL_NAMES[index];
    nrd::Instance* instance = nullptr;
    const nrd::DenoiserDesc denoiser_desc = {.identifier = 0, .denoiser = scene::DENOISERS[index]};
    if (nrd::CreateInstance({.denoisers = &denoiser_desc, .denoisersNum = 1}, instance) != nrd::Result::SUCCESS) return Judge("D1 " + name, false, "no instance");
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance);
    std::set<std::string> typed;
    uint32_t most_writes = 0;
    for (const nrd::PipelineDesc& pipeline : std::span(desc.pipelines, desc.pipelinesNum)) {
      uint32_t writes = 0;
      for (const nrd::ResourceRangeDesc& range : std::span(pipeline.resourceRanges, pipeline.resourceRangesNum)) {
        writes += (range.descriptorType == nrd::DescriptorType::STORAGE_TEXTURE) ? range.descriptorsNum : 0;
      }
      most_writes = std::max(most_writes, writes);
      if (NeedsTypedReads(pipeline.computeShaderDXBC.bytecode)) typed.insert(pipeline.shaderIdentifier);
    }
    std::string typed_names;
    for (const std::string& shader : typed) typed_names += " " + shader.substr(0, shader.find('.'));
    Judge("D1 " + name + " needs", most_writes <= 8, Text("%u shaders, at most %u write views, typed reads:", desc.pipelinesNum, most_writes) + typed_names);
    nrd::DestroyInstance(*instance);
    for (const auto& size : {SMALL, LARGE}) {
      const Play play = {.signal = static_cast<Signal>(index), .textures = size, .moves = true, .screen_motion = true, .frames = 64};
      Denoiser denoiser;
      std::string error;
      bool ran = denoiser.Create(card->device.Get(), play.signal, size, &error);
      for (uint32_t frame = 0; ran && frame < play.frames; ++frame) {
        DrawScene(*card, denoiser, play, frame, size, 0.f);
        ran = RunFrame(*card, &denoiser, play, frame, frame == 20, size, size, &error);
      }
      const std::vector<uint16_t> picture = ran ? ReadBack(*card, denoiser.outputs[0]->read.Get()) : std::vector<uint16_t>{};
      const Difference seen = picture.empty() ? Difference{} : Compare(picture.data(), picture.data(), size[0], size);
      const size_t said = card->Messages();
      Judge(Text("D1 %s %ux%u", name.c_str(), size[0], size[1]), !picture.empty() && said == 0 && seen.not_finite == 0 && seen.mean > 0.01,
            Text("%zu messages, typed reads %s, mean %.4f, %zu not finite %s", said, denoiser.nrd.TypedReads() ? "yes" : "no", seen.mean, seen.not_finite, error.c_str()));
    }
  }
}

// What NRD was told, apart from `other`'s.
std::string Untold(const nrd::CommonSettings& mine, const nrd::CommonSettings& other) {
  std::string found;
  const auto near_by = [&](const char* name, std::span<const float> a, std::span<const float> b, float tolerance) {
    if (!std::ranges::equal(a, b, [&](float left, float right) { return std::abs(left - right) <= tolerance; })) found += std::string(" ") + name;
  };
  const auto same = [&](const char* name, const auto& a, const auto& b) {
    if (std::memcmp(&a, &b, sizeof(a)) != 0) found += std::string(" ") + name;
  };
  near_by("viewToClipMatrix", mine.viewToClipMatrix, other.viewToClipMatrix, 1e-4f);
  near_by("viewToClipMatrixPrev", mine.viewToClipMatrixPrev, other.viewToClipMatrixPrev, 1e-4f);
  near_by("worldToViewMatrix", mine.worldToViewMatrix, other.worldToViewMatrix, 1e-4f);
  near_by("worldToViewMatrixPrev", mine.worldToViewMatrixPrev, other.worldToViewMatrixPrev, 1e-4f);
  near_by("cameraJitter", mine.cameraJitter, other.cameraJitter, 1e-5f);
  near_by("cameraJitterPrev", mine.cameraJitterPrev, other.cameraJitterPrev, 1e-5f);
#define SAME(field) same(#field, mine.field, other.field)
  SAME(motionVectorScale);
  SAME(resourceSize);
  SAME(resourceSizePrev);
  SAME(rectSize);
  SAME(rectSizePrev);
  SAME(viewZScale);
  SAME(timeDeltaBetweenFrames);
  SAME(denoisingRange);
  SAME(disocclusionThreshold);
  SAME(disocclusionThresholdAlternate);
  SAME(strandMaterialID);
  SAME(strandThickness);
  SAME(frameIndex);
  SAME(accumulationMode);
  SAME(isMotionVectorInWorldSpace);
  SAME(isHistoryConfidenceAvailable);
#undef SAME
  return found;
}

struct View {
  const char* name;
  bool moves;
  bool screen_motion;
};
constexpr std::array<View, 3> VIEWS = {{{"still", false, false}, {"moving", true, false}, {"moving, a walker", true, true}}};

void D2(scene::HelperPlay* helper, const std::array<uint32_t, 2>& size) {
  auto card = MakeCard(false);
  if (!card) return Judge("D2 setup", false, "no D3D11 device");
  for (size_t index = 0; index < scene::DENOISERS.size(); ++index) {
    for (const View& view : VIEWS) {
      const Play play = {.signal = static_cast<Signal>(index), .textures = size, .moves = view.moves, .screen_motion = view.screen_motion, .frames = 32, .judged = {3, 31}, .motion_depth = view.screen_motion};
      const std::string name = Text("%s, %s, %ux%u", scene::SIGNAL_NAMES[index], view.name, size[0], size[1]);
      const uint32_t outputs = scene::Outputs(play.signal);
      const size_t values = size_t{size[0]} * size[1] * 4;
      std::vector<uint16_t> others(values * outputs * play.judged.size());
      std::vector<nrd::CommonSettings> told_other(play.frames);
      double ms = 0.0;
      Denoiser denoiser;
      std::string error;
      if (!helper(folder.c_str(), &play, others.data(), told_other.data(), &ms) || !denoiser.Create(card->device.Get(), play.signal, size, &error)) {
        Judge("D2 " + name, false, "setup " + error);
        continue;
      }
      std::string untold;
      for (uint32_t frame = 0; frame < play.frames; ++frame) {
        DrawScene(*card, denoiser, play, frame, size, 0.f);
        if (!RunFrame(*card, &denoiser, play, frame, false, size, size, &error)) {
          Judge("D2 " + name, false, Text("frame %u did not run ", frame) + error);
          break;
        }
        const std::string now = Untold(told, told_other[frame]);
        if (untold.empty() && !now.empty()) {
          untold = Text("frame %u:", frame) + now;
        }
        const auto judged = std::ranges::find(play.judged, frame);
        if (judged == play.judged.end()) continue;
        double luminance = 0.0;
        for (uint32_t output = 0; output < outputs; ++output) {
          const std::vector<uint16_t> picture = ReadBack(*card, denoiser.outputs[output]->read.Get());
          const uint16_t* const other = others.data() + (((static_cast<size_t>(judged - play.judged.begin()) * outputs) + output) * values);
          if (picture.empty()) return Judge("D2 " + name, false, "nothing read back");
          const Difference seen = Compare(picture.data(), other, size[0], size, nullptr, luminance);
          if (output == 0) {
            luminance = seen.mean_other;
            Judge(Text("D2 %s, frame %u", name.c_str(), frame),
                  seen.not_finite == 0 && seen.mean_other > 0.01 && std::abs(seen.mean - seen.mean_other) <= 0.01 * seen.mean_other && seen.within >= 0.99,
                  Text("mean %.5f, D3D12 %.5f (%+.3f %%), within 5 %%: %.3f %%, %zu not finite", seen.mean, seen.mean_other,
                       100.0 * ((seen.mean / seen.mean_other) - 1.0), 100.0 * seen.within, seen.not_finite));
          } else {
            Judge(Text("D2 %s, frame %u, SH1", name.c_str(), frame), seen.not_finite == 0 && std::abs(seen.mean_other) > 0.001 && seen.within >= 0.99,
                  Text("x's mean %.5f, D3D12 %.5f, within 5 %% of the light: %.3f %%, %zu not finite", seen.mean, seen.mean_other, 100.0 * seen.within, seen.not_finite));
          }
        }
      }
      Judge("W " + name, untold.empty(), untold.empty() ? "NRD is told the same" : untold);
    }
  }
}

// The pixels of SMALL that show the front of Play::ahead's walker in its last frame, two inside his edges.
std::vector<size_t> WalkerPixels() {
  const scene::Camera camera = scene::CameraAt({.textures = SMALL}, 0, SMALL);
  const auto on_front = [&](double x, double y) {
    const std::array<double, 2> clip = {(2.0 * x / SMALL[0]) - 1.0, 1.0 - (2.0 * y / SMALL[1])};
    std::array<double, 3> ray = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      ray[axis] = camera.forward[axis] + (camera.right[axis] * clip[0] / camera.scale[0]) + (camera.up[axis] * clip[1] / camera.scale[1]);
    }
    const double far_to = (double{scene::AHEAD_Z} - 0.2 - camera.eye[2]) / ray[2];
    const double height = camera.eye[1] + (ray[1] * far_to);
    return std::abs(camera.eye[0] + (ray[0] * far_to) - scene::AHEAD_X) < 0.3 && height > 0.0 && height < 1.8;
  };
  std::vector<size_t> pixels;
  for (uint32_t y = 2; y + 2 < SMALL[1]; ++y) {
    for (uint32_t x = 2; x + 2 < SMALL[0]; ++x) {
      if (on_front(x - 1.5, y - 1.5) && on_front(x + 2.5, y - 1.5) && on_front(x - 1.5, y + 2.5) && on_front(x + 2.5, y + 2.5)) {
        pixels.push_back((size_t{y} * SMALL[0]) + x);
      }
    }
  }
  return pixels;
}

void M(scene::HelperPlay* helper) {
  constexpr uint32_t SEEDS = 8;
  constexpr uint32_t FRAMES = 32;
  auto card = MakeCard(false);
  if (!card) return Judge("M setup", false, "no D3D11 device");
  const std::vector<size_t> walker = WalkerPixels();
  struct Arm {
    const char* name;
    float step;
    bool motion_depth;
    float sign;
    bool world_motion;
  };
  constexpr std::array<Arm, 5> ARMS = {{{"stands", 0.f, true, 1.f, false}, {"2.5D", -0.2f, true, 1.f, false}, {"2D", -0.2f, false, 1.f, false}, {"z turned", -0.2f, true, -1.f, false},
                                        {"3D", -0.2f, true, 1.f, true}}};
  for (const Signal signal : {Signal::DIFFUSE_SH, Signal::SPECULAR}) {
    for (const bool twelve : {false, true}) {
      std::array<double, ARMS.size()> noise = {};
      std::array<double, ARMS.size()> mean = {};
      for (size_t arm = 0; arm < ARMS.size(); ++arm) {
        std::vector<double> sums(walker.size());
        std::vector<double> squares(walker.size());
        for (uint32_t seed = 0; seed < SEEDS; ++seed) {
          const Play play = {.signal = signal, .textures = SMALL, .screen_motion = true, .frames = FRAMES, .judged = {FRAMES - 2, FRAMES - 1},
                             .motion_depth = ARMS[arm].motion_depth, .ahead = true, .ahead_step = ARMS[arm].step, .depth_sign = ARMS[arm].sign, .world_motion = ARMS[arm].world_motion,
                             .seed = seed};
          std::vector<uint16_t> picture;
          const size_t values = size_t{SMALL[0]} * SMALL[1] * 4;
          std::string error;
          if (twelve && !play.world_motion) {
            std::vector<uint16_t> both(values * scene::Outputs(signal) * play.judged.size());
            std::vector<nrd::CommonSettings> commons(FRAMES);
            double ms = 0.0;
            if (!helper(folder.c_str(), &play, both.data(), commons.data(), &ms)) return Judge("M", false, "the helper's play failed");
            const auto first = both.begin() + static_cast<ptrdiff_t>(values * scene::Outputs(signal));
            picture.assign(first, first + static_cast<ptrdiff_t>(values));
          } else {
            Denoiser denoiser;
            if (!denoiser.Create(card->device.Get(), signal, SMALL, &error)) return Judge("M", false, error);
            for (uint32_t frame = 0; frame < FRAMES; ++frame) {
              DrawScene(*card, denoiser, play, frame, SMALL, 0.f);
              if (!RunFrame(*card, &denoiser, play, frame, false, SMALL, SMALL, &error)) return Judge("M", false, "a frame did not run " + error);
            }
            picture = ReadBack(*card, denoiser.outputs[0]->read.Get());
          }
          if (picture.size() != values) return Judge("M", false, "nothing read back");
          for (size_t pixel = 0; pixel < walker.size(); ++pixel) {
            const double luminance = DirectX::PackedVector::XMConvertHalfToFloat(picture[walker[pixel] * 4]);
            sums[pixel] += luminance / SEEDS;
            squares[pixel] += luminance * luminance / SEEDS;
          }
        }
        double spread = 0.0;
        for (size_t pixel = 0; pixel < walker.size(); ++pixel) {
          spread += std::max(squares[pixel] - (sums[pixel] * sums[pixel]), 0.0) * SEEDS / (SEEDS - 1) / static_cast<double>(walker.size());
          mean[arm] += sums[pixel] / static_cast<double>(walker.size());
        }
        noise[arm] = std::sqrt(spread) / mean[arm];
      }
      const std::string name = Text("M %s, %s", scene::SIGNAL_NAMES[static_cast<size_t>(signal)], twelve ? "Nrd12" : "Nrd11");
      Judge(name,
            walker.size() > 2000 && std::isfinite(noise[1]) && mean[1] > 0.01 && std::abs(noise[1] - noise[4]) <= 0.1 * noise[4] && std::abs(mean[1] - mean[4]) <= 0.01 * mean[4] &&
                (signal == Signal::SPECULAR || noise[1] <= 1.25 * noise[0]) && noise[2] >= 1.5 * noise[1] && noise[3] >= 1.5 * noise[1],
            Text("noise on %zu pixels: he stands %.4f, comes with z %.4f, without z %.4f, z turned %.4f, in the world %.4f; means %.4f %.4f %.4f %.4f %.4f", walker.size(), noise[0],
                 noise[1], noise[2], noise[3], noise[4], mean[0], mean[1], mean[2], mean[3], mean[4]));
    }
  }
}

// Every compute slot, the outputs and the predicate, as addresses.
std::vector<const void*> State(ID3D11DeviceContext* context) {
  std::vector<const void*> state;
  const auto keep = [&](auto* object) {
    state.push_back(object);
    if (object != nullptr) object->Release();
  };
  std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> writes = {};
  std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
  std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants = {};
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ID3D11ComputeShader* shader = nullptr;
  ID3D11DepthStencilView* depth = nullptr;
  ID3D11Predicate* predicate = nullptr;
  BOOL value = FALSE;
  context->CSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->CSGetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data());
  context->CSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->CSGetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->CSGetShader(&shader, nullptr, nullptr);
  context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
  context->GetPredication(&predicate, &value);
  std::ranges::for_each(views, keep);
  std::ranges::for_each(writes, keep);
  std::ranges::for_each(samplers, keep);
  std::ranges::for_each(constants, keep);
  std::ranges::for_each(targets, keep);
  keep(shader);
  keep(depth);
  keep(predicate);
  state.push_back(reinterpret_cast<const void*>(static_cast<uintptr_t>(value)));
  return state;
}

void D3() {
  auto card = MakeCard(true);
  if (!card) return Judge("D3 setup", false, "no D3D11 device with the debug layer");
  const Play play = {.signal = Signal::DIFFUSE_SH, .textures = SMALL, .moves = true, .screen_motion = true, .frames = 6};
  // The game's: a texture a slot, all read or all written, samplers, constants, a target, a depth buffer, a predicate that skips.
  std::vector<ComPtr<IUnknown>> kept;
  const auto texture = [&](DXGI_FORMAT format, UINT bind) {
    ComPtr<ID3D11Texture2D> made;
    const D3D11_TEXTURE2D_DESC desc = {.Width = 16, .Height = 16, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
    card->device->CreateTexture2D(&desc, nullptr, made.GetAddressOf());
    kept.push_back(made);
    return made;
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views;
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT> writes;
  std::array<ComPtr<ID3D11SamplerState>, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers;
  std::array<ComPtr<ID3D11Buffer>, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11Predicate> predicate;
  for (auto& view : views) card->device->CreateShaderResourceView(texture(SIGNAL_FORMAT, D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, view.GetAddressOf());
  for (auto& view : writes) card->device->CreateUnorderedAccessView(texture(SIGNAL_FORMAT, D3D11_BIND_UNORDERED_ACCESS).Get(), nullptr, view.GetAddressOf());
  for (size_t slot = 0; slot < samplers.size(); ++slot) {
    const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                     .MipLODBias = 0.1f * static_cast<float>(slot), .MaxAnisotropy = 4, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = 8.f};
    card->device->CreateSamplerState(&desc, samplers[slot].GetAddressOf());
  }
  for (auto& buffer : constants) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    card->device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf());
  }
  card->device->CreateRenderTargetView(texture(SIGNAL_FORMAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr, target.GetAddressOf());
  card->device->CreateDepthStencilView(texture(DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, depth.GetAddressOf());
  const D3D11_QUERY_DESC predicate_desc = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
  if (FAILED(card->device->CreatePredicate(&predicate_desc, predicate.GetAddressOf()))) return Judge("D3 setup", false, "no predicate");
  card->context->Begin(predicate.Get());
  card->context->End(predicate.Get());  // nothing drawn: false
  constexpr std::array<float, 4> COLOUR = {3.f, 5.f, 7.f, 9.f};
  card->context->ClearRenderTargetView(target.Get(), COLOUR.data());
  const std::vector<uint16_t> target_before = ReadBack(*card, target.Get());

  std::array<std::vector<uint16_t>, 2> pictures;
  bool same_state = true;
  for (const bool as_game : {false, true}) {
    Denoiser denoiser;
    std::string error;
    if (!denoiser.Create(card->device.Get(), play.signal, SMALL, &error)) return Judge("D3 setup", false, error);
    for (uint32_t frame = 0; frame < play.frames; ++frame) {
      card->context->ClearState();
      DrawScene(*card, denoiser, play, frame, SMALL, 0.f);
      if (as_game) {
        for (UINT slot = 0; slot < views.size(); ++slot) card->context->CSSetShaderResources(slot, 1, views[slot].GetAddressOf());
        for (UINT slot = 0; slot < writes.size(); ++slot) card->context->CSSetUnorderedAccessViews(slot, 1, writes[slot].GetAddressOf(), nullptr);
        for (UINT slot = 0; slot < samplers.size(); ++slot) card->context->CSSetSamplers(slot, 1, samplers[slot].GetAddressOf());
        for (UINT slot = 0; slot < constants.size(); ++slot) card->context->CSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
        card->context->CSSetShader(card->scene.Get(), nullptr, 0);
        card->context->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
        card->context->SetPredication(predicate.Get(), FALSE);
      }
      const std::vector<const void*> before = State(card->context.Get());
      if (!RunFrame(*card, &denoiser, play, frame, false, SMALL, SMALL, &error)) return Judge("D3", false, "did not run " + error);
      same_state = same_state && State(card->context.Get()) == before;
    }
    card->context->ClearState();
    pictures[as_game ? 1 : 0] = ReadBack(*card, denoiser.outputs[0]->read.Get());
  }
  const Difference seen = Compare(pictures[1].data(), pictures[0].data(), SMALL[0], SMALL);
  Judge("D3 state", same_state, same_state ? "every compute slot, the targets and the predicate as before" : "something else is bound after a Run");
  Judge("D3 target", !target_before.empty() && ReadBack(*card, target.Get()) == target_before, "the game's target's content");
  Judge("D3 picture", seen.other_bits == 0 && seen.mean > 0.01, Text("under the game's state and a predicate that skips: %zu values differ, mean %.4f / %.4f", seen.other_bits, seen.mean, seen.mean_other));
  const size_t said = card->Messages();
  Judge("D3 debug layer", said == 0, Text("%zu messages", said));
}

// A device whose calls can be refused: its table of functions, copied.
struct Refusing {
  static constexpr size_t CREATE_TEXTURE = 5;
  static constexpr size_t CREATE_COMPUTE_SHADER = 18;
  static constexpr size_t CHECK_FEATURE = 33;
  using CreateTexture = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
  using CreateShader = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11ComputeShader**);
  using CheckFeature = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, D3D11_FEATURE, void*, UINT);

  static inline std::array<void*, 128> table = {};
  static inline void** original = nullptr;
  static inline bool typed_reads = true;
  static inline int textures_left = -1;  // until one is refused; below 0: never
  static inline int shaders_left = -1;
  static inline size_t typed_shaders = 0;
  static inline std::span<const BYTE> swap_from;  // this code asked for: `swap_to` made
  static inline std::span<const BYTE> swap_to;
  static inline size_t swapped = 0;

  explicit Refusing(ID3D11Device* device) : device_(device) {
    original = *reinterpret_cast<void***>(device);
    std::memcpy(table.data(), original, sizeof(table));
    typed_reads = true;
    textures_left = -1;
    shaders_left = -1;
    typed_shaders = 0;
    table[CREATE_TEXTURE] = reinterpret_cast<void*>(static_cast<CreateTexture>([](ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** made) -> HRESULT {
      if (textures_left >= 0 && textures_left-- == 0) return E_OUTOFMEMORY;
      return reinterpret_cast<CreateTexture>(original[CREATE_TEXTURE])(self, desc, data, made);
    }));
    table[CREATE_COMPUTE_SHADER] = reinterpret_cast<void*>(static_cast<CreateShader>([](ID3D11Device* self, const void* code, SIZE_T bytes, ID3D11ClassLinkage* linkage, ID3D11ComputeShader** made) -> HRESULT {
      if (shaders_left >= 0 && shaders_left-- == 0) return E_OUTOFMEMORY;
      typed_shaders += NeedsTypedReads(code) ? 1 : 0;
      if (!swap_from.empty() && std::ranges::equal(std::span(static_cast<const BYTE*>(code), bytes), swap_from)) {
        ++swapped;
        return reinterpret_cast<CreateShader>(original[CREATE_COMPUTE_SHADER])(self, swap_to.data(), swap_to.size(), linkage, made);
      }
      return reinterpret_cast<CreateShader>(original[CREATE_COMPUTE_SHADER])(self, code, bytes, linkage, made);
    }));
    table[CHECK_FEATURE] = reinterpret_cast<void*>(static_cast<CheckFeature>([](ID3D11Device* self, D3D11_FEATURE feature, void* data, UINT bytes) -> HRESULT {
      const HRESULT result = reinterpret_cast<CheckFeature>(original[CHECK_FEATURE])(self, feature, data, bytes);
      if (!typed_reads && feature == D3D11_FEATURE_D3D11_OPTIONS2) static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS2*>(data)->TypedUAVLoadAdditionalFormats = FALSE;
      return result;
    }));
    *reinterpret_cast<void***>(device) = table.data();
  }
  ~Refusing() { *reinterpret_cast<void***>(device_) = original; }
  Refusing(const Refusing&) = delete;
  Refusing& operator=(const Refusing&) = delete;

 private:
  ID3D11Device* device_;
};

void D4() {
  auto card = MakeCard(false);
  if (!card) return Judge("D4 setup", false, "no D3D11 device");
  const Refusing refusing(card->device.Get());
  constexpr std::array<std::span<const BYTE>, 3> LOADS = {__reblur_temporal_diffuse_sh, __reblur_temporal_specular, __reblur_temporal_specular_sh};
  constexpr std::array<std::span<const BYTE>, 3> GATHERS = {__gathers_diffuse_sh, __gathers_specular, __gathers_specular_sh};
  constexpr std::array<uint32_t, 2> PART = {2227, 1253};
  const D3D11_SAMPLER_DESC nearest = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
                                      .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .ComparisonFunc = D3D11_COMPARISON_NEVER,
                                      .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11ComputeShader> loads;
  if (FAILED(card->device->CreateSamplerState(&nearest, sampler.GetAddressOf()))
      || FAILED(card->device->CreateComputeShader(__loads, sizeof(__loads), nullptr, loads.GetAddressOf()))) {
    return Judge("D4 setup", false, "no pass for the loads");
  }
  for (const std::array<uint32_t, 2>& size : {SMALL, LARGE, PART}) {
    std::vector<uint16_t> numbers(size_t{size[0]} * size[1]);  // no two near each other alike
    for (size_t at = 0; at < numbers.size(); ++at) numbers[at] = static_cast<uint16_t>((static_cast<uint32_t>(at) * 0x9E3779B1u) >> 16);
    const D3D11_TEXTURE2D_DESC desc = {.Width = size[0],
                                       .Height = size[1],
                                       .MipLevels = 1,
                                       .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R16_UINT,
                                       .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = numbers.data(), .SysMemPitch = size[0] * static_cast<UINT>(sizeof(uint16_t))};
    ComPtr<ID3D11Texture2D> history;
    ComPtr<ID3D11ShaderResourceView> history_view;
    Nrd11::Texture counts;
    if (FAILED(card->device->CreateTexture2D(&desc, &data, history.GetAddressOf()))
        || FAILED(card->device->CreateShaderResourceView(history.Get(), nullptr, history_view.GetAddressOf()))
        || !Nrd11::Make(card->device.Get(), 2, 1, DXGI_FORMAT_R32_UINT, false, &counts)) {
      return Judge("D4 setup", false, "no texture for the loads");
    }
    const std::array<uint32_t, 2> groups = {(size[0] + 15) / 8, (size[1] + 15) / 8};
    ID3D11UnorderedAccessView* write = counts.write.Get();
    card->context->CSSetShader(loads.Get(), nullptr, 0);
    card->context->CSSetSamplers(0, 1, sampler.GetAddressOf());           // gNearestClamp
    card->context->CSSetShaderResources(6, 1, history_view.GetAddressOf());  // whole_history
    card->context->CSSetUnorderedAccessViews(7, 1, &write, nullptr);
    card->context->Dispatch(groups[0], groups[1], 1);
    card->context->ClearState();
    const std::vector<uint32_t> counted = ReadBack<uint32_t, 1>(*card, counts.read.Get());
    Judge(Text("D4 the loads, %ux%u", size[0], size[1]), counted.size() == 2 && counted[0] == 0 && counted[1] == groups[0] * groups[1] * 64,
          counted.size() == 2 ? Text("%u of %u places give other numbers than the card's gather", counted[0], counted[1]) : "nothing read back");
  }
  for (size_t index = 0; index < scene::DENOISERS.size(); ++index) {
    nrd::Instance* instance = nullptr;
    const nrd::DenoiserDesc denoiser_desc = {.identifier = 0, .denoiser = scene::DENOISERS[index]};
    if (nrd::CreateInstance({.denoisers = &denoiser_desc, .denoisersNum = 1}, instance) != nrd::Result::SUCCESS) return Judge("D4 setup", false, "no instance");
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance);
    std::span<const BYTE> hers;
    for (const nrd::PipelineDesc& pipeline : std::span(desc.pipelines, desc.pipelinesNum)) {
      if (std::string_view(pipeline.shaderIdentifier).starts_with("REBLUR_TemporalAccumulation.")) {
        hers = {static_cast<const BYTE*>(pipeline.computeShaderDXBC.bytecode), pipeline.computeShaderDXBC.size};
      }
    }
    Judge(std::string("D4 our build: ") + scene::SIGNAL_NAMES[index], std::ranges::equal(GATHERS[index], hers),
          Text("%zu bytes with her gathers, %zu of NRD's own shader, the same", GATHERS[index].size(), hers.size()));
    for (const auto& [size, part] : {std::pair(SMALL, SMALL), std::pair(LARGE, LARGE), std::pair(LARGE, PART)}) {
      constexpr uint32_t GROWS = 10;
      const Play play = {.signal = static_cast<Signal>(index), .textures = size, .moves = true, .screen_motion = true, .frames = 20};
      std::array<std::vector<std::vector<uint16_t>>, 2> pictures;  // the loads, NRD's own shader
      Refusing::swapped = 0;
      std::string error;
      for (size_t arm = 0; arm < pictures.size(); ++arm) {
        Refusing::swap_from = (arm == 0) ? std::span<const BYTE>{} : LOADS[index];
        Refusing::swap_to = hers;
        Denoiser denoiser;
        bool ran = denoiser.Create(card->device.Get(), play.signal, size, &error);
        for (uint32_t frame = 0; ran && frame < play.frames; ++frame) {
          const std::array<uint32_t, 2>& rect = (frame < GROWS) ? part : size;
          DrawScene(*card, denoiser, play, frame, rect, 0.f);
          ran = RunFrame(*card, &denoiser, play, frame, false, rect, (frame <= GROWS) ? part : size, &error);
          if (frame != 3 && frame != 11 && frame != 19) continue;
          for (uint32_t output = 0; ran && output < scene::Outputs(play.signal); ++output) pictures[arm].push_back(ReadBack(*card, denoiser.outputs[output]->read.Get()));
        }
      }
      const std::string name = Text("%s, %ux%u of %ux%u", scene::SIGNAL_NAMES[index], part[0], part[1], size[0], size[1]);
      const size_t kept = 3 * scene::Outputs(play.signal);
      size_t other_bits = 0;
      size_t beyond = 0;
      double mean = 0.0;
      double off = 0.0;
      for (size_t at = 0; at < std::min(pictures[0].size(), pictures[1].size()); ++at) {
        const bool direction = scene::Outputs(play.signal) == 2 && (at % 2) == 1;  // SH1, judged against SH0's luminance
        const Difference seen = Compare(pictures[0][at].data(), pictures[1][at].data(), size[0], size, nullptr, direction ? mean : 0.0);
        other_bits += seen.other_bits;
        beyond += seen.beyond;
        if (direction) continue;
        mean = seen.mean_other;
        off = std::max(off, std::abs((seen.mean / seen.mean_other) - 1.0));
      }
      Judge("D4 NRD's own: " + name,
            Refusing::swapped == 1 && pictures[0].size() == kept && pictures[1].size() == kept && mean > 0.01
                && ((play.signal == Signal::DIFFUSE_SH) ? (other_bits == 0) : (beyond == 0 && off <= 1e-4)),
            Text("%zu values of %zu pictures have other bits, %zu pixels beyond 5 %%, the mean %.6f %% off; mean %.4f %s", other_bits, kept, beyond, 100.0 * off, mean, error.c_str()));
    }
    Refusing::swap_from = {};
    nrd::DestroyInstance(*instance);
  }
}

void D6() {
  auto card = MakeCard(true);
  if (!card) return Judge("D6 setup", false, "no D3D11 device with the debug layer");
  const Refusing refusing(card->device.Get());
  const Play play = {.signal = Signal::DIFFUSE_SH, .textures = SMALL, .moves = true, .screen_motion = true, .frames = 8};
  const auto run = [&](Denoiser* denoiser, uint32_t frame, std::string* error) {
    DrawScene(*card, *denoiser, play, frame, SMALL, 0.f);
    return RunFrame(*card, denoiser, play, frame, false, SMALL, SMALL, error);
  };
  std::string error;
  const auto play_typed = [&](size_t* typed_shaders) {
    Refusing::typed_shaders = 0;
    Denoiser denoiser;
    bool ran = denoiser.Create(card->device.Get(), play.signal, SMALL, &error) && denoiser.nrd.TypedReads() == Refusing::typed_reads;
    for (uint32_t frame = 0; ran && frame < play.frames; ++frame) ran = run(&denoiser, frame, &error);
    *typed_shaders = Refusing::typed_shaders;
    const std::vector<uint16_t> picture = ran ? ReadBack(*card, denoiser.outputs[0]->read.Get()) : std::vector<uint16_t>{};
    return picture.empty() ? Difference{} : Compare(picture.data(), picture.data(), SMALL[0], SMALL);
  };
  size_t with = 0;
  size_t without = 0;
  const Difference typed = play_typed(&with);
  Refusing::typed_reads = false;
  const Difference untyped = play_typed(&without);
  Refusing::typed_reads = true;
  Judge("D6 no typed read", with == 1 && without == 0 && untyped.not_finite == 0 && std::abs(untyped.mean - typed.mean) <= 0.05 * typed.mean && typed.mean > 0.01,
        Text("%zu shaders with a typed read made with the option, %zu without; mean %.4f / %.4f", with, without, typed.mean, untyped.mean));
  {
    Denoiser denoiser;
    error.clear();
    bool passed = denoiser.Create(card->device.Get(), play.signal, SMALL, &error) && run(&denoiser, 0, &error) && error.empty();
    Denoiser refused;
    passed = passed && refused.Create(card->device.Get(), play.signal, SMALL, &error);
    Refusing::shaders_left = 3;
    const bool ran = run(&refused, 0, &error);
    Refusing::shaders_left = -1;
    const std::string reason = error;
    const uint32_t since = refused.nrd.FramesSinceReset(1, false);
    passed = passed && !ran && !reason.empty() && since == 0 && run(&refused, 1, &error) && refused.nrd.FramesSinceReset(2, false) == 1;
    Judge("D6 a refused shader", passed, reason + Text("; %u frames of history after it, then it runs", since));
    // A camera whose clip w is not the view's depth.
    error.clear();
    auto cameras = CamerasAt(play, 1, SMALL, SMALL);
    for (size_t axis = 12; axis < 16; ++axis) cameras.view_projection[axis] *= 2.f;
    const bool taken = denoiser.nrd.Run(card->context.Get(), cameras, 1, false, SMALL, 1.f, true, false, scene::Settings(play.signal, 1), &error);
    Judge("D6 a refused camera", !taken && error.empty() && denoiser.nrd.FramesSinceReset(2, false) == 0 && run(&denoiser, 2, &error), "no reason, the next Run starts anew");
  }
  {
    Nrd11 bare;  // no input, no output
    error.clear();
    const bool ran = bare.Create(card->device.Get(), scene::DENOISERS[0], SMALL[0], SMALL[1], &error)
                     && bare.Run(card->context.Get(), CamerasAt(play, 0, SMALL, SMALL), 0, false, SMALL, 1.f, true, false, scene::Settings(play.signal, 0), &error);
    Judge("D6 a missing texture", !ran && error.starts_with("NRD: no texture for "), error);
  }
  bool every_texture = true;
  int refusals = 0;
  for (int at = 0; every_texture; ++at) {
    Refusing::textures_left = at;
    Denoiser denoiser;
    error.clear();
    const bool made = denoiser.Create(card->device.Get(), play.signal, SMALL, &error);
    if (made) break;
    ++refusals;
    every_texture = !error.empty() || denoiser.outputs[0] == nullptr || denoiser.outputs[1] == nullptr
                    || std::ranges::find(denoiser.inputs, nullptr) != denoiser.inputs.end();
  }
  Refusing::textures_left = -1;
  Judge("D6 a refused texture", every_texture && refusals > 7, Text("each of %d textures refused once: a reason or a null each time", refusals));
  const size_t said = card->Messages();
  Judge("D6 debug layer", said == 0, Text("%zu messages", said));
}

void D7() {
  auto card = MakeCard(true);
  ComPtr<ID3D11Debug> debug;
  if (!card || FAILED(card->device.As(&debug))) return Judge("D7 setup", false, "no D3D11 device with the debug layer");
  const auto live = [&] {
    card->context->ClearState();
    card->context->Flush();
    card->messages->ClearStoredMessages();
    debug->ReportLiveDeviceObjects(D3D11_RLDO_DETAIL);
    const UINT64 count = card->messages->GetNumStoredMessages();
    card->messages->ClearStoredMessages();
    return count;
  };
  const int made_before = instances_made;
  const int gone_before = instances_gone;
  std::string error;
  bool ran = true;
  size_t said = 0;
  const auto once = [&](uint32_t turn) {
    const Play play = {.signal = static_cast<Signal>(turn % 3), .textures = {320 + (64 * (turn % 5)), 180 + (36 * (turn % 5))}, .moves = true, .screen_motion = true, .frames = 2};
    const auto denoiser = std::make_unique<Denoiser>();
    ran = ran && denoiser->Create(card->device.Get(), play.signal, play.textures, &error);
    for (uint32_t frame = 0; ran && frame < play.frames; ++frame) {
      DrawScene(*card, *denoiser, play, frame, play.textures, 0.f);
      ran = RunFrame(*card, denoiser.get(), play, frame, false, play.textures, play.textures, &error);
    }
  };
  once(0);  // what the runtime keeps from a first use
  said += card->Messages();
  const UINT64 before = live();
  for (uint32_t turn = 1; turn <= 50; ++turn) once(turn);
  said += card->Messages();
  const UINT64 after = live();
  Judge("D7", ran && said == 0 && before > 0 && after == before && instances_made - made_before == 51 && instances_gone - gone_before == 51,
        Text("%d instances made, %d destroyed, %llu live objects before, %llu after, %zu messages %s", instances_made - made_before, instances_gone - gone_before, before, after, said, error.c_str()));
}

void D8() {
  auto card = MakeCard(false);
  if (!card) return Judge("D8 setup", false, "no D3D11 device");
  constexpr float LOUD = 5000.f;
  constexpr std::array<uint32_t, 2> PART = {2227, 1253};
  constexpr uint32_t GROWS = 12;
  constexpr std::array<uint32_t, 3> JUDGED = {GROWS - 1, GROWS, 19};
  for (size_t index = 0; index < scene::DENOISERS.size(); ++index) {
    const Play play = {.signal = static_cast<Signal>(index), .textures = LARGE, .moves = true, .screen_motion = true, .frames = 20};
    std::array<std::vector<std::vector<uint16_t>>, 2> pictures;
    std::array<std::vector<float>, JUDGED.size()> view_z;
    for (const bool loud : {false, true}) {
      Denoiser denoiser;
      std::string error;
      if (!denoiser.Create(card->device.Get(), play.signal, LARGE, &error)) return Judge("D8 setup", false, error);
      for (uint32_t frame = 0; frame < play.frames; ++frame) {
        const std::array<uint32_t, 2>& rect = (frame < GROWS) ? PART : LARGE;
        const float beside = loud ? LOUD : 0.f;
        DrawScene(*card, denoiser, play, frame, rect, beside);
        std::array<ID3D11UnorderedAccessView*, 2> marked = {denoiser.outputs[0]->write.Get(), (denoiser.outputs[1] != nullptr) ? denoiser.outputs[1]->write.Get() : nullptr};
        card->context->CSSetShader(card->mark.Get(), nullptr, 0);  // DrawScene's constants
        card->context->CSSetUnorderedAccessViews(3, static_cast<UINT>(marked.size()), marked.data(), nullptr);
        card->context->Dispatch((LARGE[0] + 7) / 8, (LARGE[1] + 7) / 8, 1);
        marked = {};
        card->context->CSSetUnorderedAccessViews(3, static_cast<UINT>(marked.size()), marked.data(), nullptr);
        if (!RunFrame(*card, &denoiser, play, frame, false, rect, (frame <= GROWS) ? PART : LARGE, &error)) return Judge("D8", false, "did not run " + error);
        const auto judged = std::ranges::find(JUDGED, frame);
        if (judged == JUDGED.end()) continue;
        pictures[loud ? 1 : 0].push_back(ReadBack(*card, denoiser.outputs[0]->read.Get()));
        view_z[static_cast<size_t>(judged - JUDGED.begin())] = ReadBack<float, 1>(*card, denoiser.inputs[0]->read.Get());
      }
    }
    for (size_t at = 0; at < JUDGED.size(); ++at) {
      const std::array<uint32_t, 2>& rect = (JUDGED[at] < GROWS) ? PART : LARGE;
      const Difference seen = Compare(pictures[1][at].data(), pictures[0][at].data(), LARGE[0], rect, view_z[at].data());
      Judge(Text("D8 %s, frame %u, %ux%u", scene::SIGNAL_NAMES[index], JUDGED[at], rect[0], rect[1]), seen.other_bits == 0 && seen.not_finite == 0 && seen.mean > 0.01 && seen.largest < 100.0,
            Text("%zu values differ from black beside the rect, brightest %.2f, mean %.4f / %.4f", seen.other_bits, seen.largest, seen.mean, seen.mean_other));
    }
    // Past the groups that reach over the rect's edge.
    size_t written = 0;
    const uint16_t loud_half = DirectX::PackedVector::XMConvertFloatToHalf(LOUD);
    const std::vector<uint16_t>& part = pictures[1][0];
    for (size_t y = 0; y < LARGE[1]; ++y) {
      for (size_t x = 0; x < LARGE[0]; ++x) {
        if (x < PART[0] + 16 && y < PART[1] + 16) continue;
        written += (part[((y * LARGE[0]) + x) * 4] != loud_half) ? 1 : 0;
      }
    }
    Judge(Text("D8 %s, beside the rect", scene::SIGNAL_NAMES[index]), written == 0, Text("%zu pixels written", written));
  }
}

void Times(scene::HelperPlay* helper) {
  auto card = MakeCard(false);
  if (!card) return Judge("T setup", false, "no D3D11 device");
  for (const auto& size : {std::array<uint32_t, 2>{1920, 1080}, LARGE}) {
    for (size_t index = 0; index < scene::DENOISERS.size(); ++index) {
      const Play play = {.signal = static_cast<Signal>(index), .textures = size, .moves = true, .screen_motion = true, .frames = 200, .judged = {198, 199}};
      std::vector<uint16_t> others(size_t{size[0]} * size[1] * 4 * scene::Outputs(play.signal) * play.judged.size());
      std::vector<nrd::CommonSettings> told_other(play.frames);
      double other_ms = 0.0;
      Denoiser denoiser;
      std::string error;
      if (!helper(folder.c_str(), &play, others.data(), told_other.data(), &other_ms) || !denoiser.Create(card->device.Get(), play.signal, size, &error)) return Judge("T", false, error);
      ComPtr<ID3D11Query> disjoint;
      std::array<ComPtr<ID3D11Query>, 2> stamps;
      const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
      const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
      if (FAILED(card->device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf())) || FAILED(card->device->CreateQuery(&stamp_desc, stamps[0].GetAddressOf()))
          || FAILED(card->device->CreateQuery(&stamp_desc, stamps[1].GetAddressOf()))) {
        return Judge("T", false, "no queries");
      }
      std::vector<double> run_ms;
      for (uint32_t frame = 0; frame < play.frames; ++frame) {
        DrawScene(*card, denoiser, play, frame, size, 0.f);
        card->context->Begin(disjoint.Get());
        card->context->End(stamps[0].Get());
        if (!RunFrame(*card, &denoiser, play, frame, false, size, size, &error)) return Judge("T", false, error);
        card->context->End(stamps[1].Get());
        card->context->End(disjoint.Get());
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
        std::array<UINT64, 2> ticks = {};
        const auto wait = [&](ID3D11Query* query, void* data, UINT bytes) {
          HRESULT result = S_FALSE;
          while (result == S_FALSE) result = card->context->GetData(query, data, bytes, 0);
          return SUCCEEDED(result);
        };
        if (!wait(disjoint.Get(), &clock, sizeof(clock)) || !wait(stamps[0].Get(), ticks.data(), sizeof(UINT64)) || !wait(stamps[1].Get(), &ticks[1], sizeof(UINT64))) return Judge("T", false, "device lost");
        if (frame >= play.frames / 2 && clock.Disjoint == FALSE) run_ms.push_back(static_cast<double>(ticks[1] - ticks[0]) * 1000.0 / static_cast<double>(clock.Frequency));
      }
      if (run_ms.empty()) return Judge("T", false, "every frame's clock jumped");
      std::ranges::nth_element(run_ms, run_ms.begin() + static_cast<ptrdiff_t>(run_ms.size() / 2));
      std::printf("T %s %ux%u: D3D11 %.3f ms, D3D12 %.3f ms (medians)\n", scene::SIGNAL_NAMES[index], size[0], size[1], run_ms[run_ms.size() / 2], other_ms);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  folder = argv[1];
  const std::string parts = argv[2];
  const bool small_alone = argc > 3 && std::string(argv[3]) == "small";
  const HMODULE dll = LoadLibraryA((folder + "\\helper.dll").c_str());
  auto* const helper = (dll != nullptr) ? reinterpret_cast<scene::HelperPlay*>(GetProcAddress(dll, "HelperPlay")) : nullptr;
  if (helper == nullptr) return 2;
  const auto has = [&](char part) { return parts.find(part) != std::string::npos; };
  if (has('1')) D1();
  if (has('2')) {
    D2(helper, SMALL);
    if (!small_alone) D2(helper, LARGE);
  }
  if (has('3')) D3();
  if (has('4')) D4();
  if (has('6')) D6();
  if (has('7')) D7();
  if (has('8')) D8();
  if (has('m')) M(helper);
  if (has('t')) Times(helper);
  std::printf("%s\n", all_passed ? "ALL PASSED" : "FAILED");
  return all_passed ? 0 : 1;
}
