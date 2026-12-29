/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers_dlssd_d3d.h>

#include <include/reshade.hpp>

namespace twattila::dlaa_helper {

// Tests only (rr_d3d12.hpp takes it in with rt_recorder_build.h alone): every texture Ray Reconstruction reads, and its output, as files.
// The same set as NVIDIA's sample shows at a click [NV: vk_denoise_dlssrr dlssrr_sample.cpp:555-593]; read and judged by
// test/tw_check_pictures/read.py. The textures are those of the evaluation's own parameters, so a wrong one there is seen.
//
// RENODX_TW_TEST_RR_PICTURES=<folder>: while a file `take` lies there, the next two evaluations are written as `a` and `b`, then it is
// removed: done [OURS OP-573: our helper has no window to click in; motion, jitter and depth can only be proven between two pictures].
// <a|b>_<name>.raw: the render rect's rows without padding (the output: its own size), as they lie in the texture. <a|b>.txt, written
// last: a line for each texture (its name, DXGI format, width, height, bytes a row; `none`: not given), then the numbers NVIDIA got.
//
// RENODX_TW_TEST_RR_FAULT=<name>: one wrong input that the pictures must show.
class RrPictures {
 public:
  RrPictures() = default;
  RrPictures(const RrPictures&) = delete;
  RrPictures& operator=(const RrPictures&) = delete;
  ~RrPictures() { Finish(); }

  // What the evaluation's parameters do not hold.
  struct Facts {
    uint32_t preset = 0;
    uint32_t output_width = 0;
    uint32_t output_height = 0;
    uint32_t paths_frame = 0;                    // the frame whose paths the picture shows
    ID3D12Resource* mirror_motion = nullptr;     // what the mirrors show, before it was painted over the guides (rr_psr.hlsl): xy the
    ID3D12Resource* mirror_normal = nullptr;     // motion, w its frame's stamp; the normal and the roughness
  };

  // The planted fault, in the parameters themselves. None changes a texture's state or size: the inputs all lie in the same state.
  static void Plant(NVSDK_NGX_D3D12_DLSSD_Eval_Params* parameters) {
    static const std::wstring fault = Read(L"RENODX_TW_TEST_RR_FAULT");
    if (fault.empty()) return;
    if (fault == L"color_albedo") {
      parameters->pInColor = parameters->pInDiffuseAlbedo;
    } else if (fault == L"albedos_swapped") {
      std::swap(parameters->pInDiffuseAlbedo, parameters->pInSpecularAlbedo);
    } else if (fault == L"view_identity") {
      for (size_t index = 0; index < MATRIX; ++index) {
        parameters->pInWorldToViewMatrix[index] = ((index % 5) == 0 ? 1.f : 0.f);
      }
    } else if (fault == L"roughness_depth") {
      parameters->pInRoughness = parameters->pInDepth;
    } else if (fault == L"depth_roughness") {
      parameters->pInDepth = parameters->pInRoughness;
    } else if (fault == L"motion_sign") {
      parameters->InMVScaleX *= -1.f;
      parameters->InMVScaleY *= -1.f;
    } else if (fault == L"jitter_sign") {
      parameters->InJitterOffsetX *= -1.f;
      parameters->InJitterOffsetY *= -1.f;
    } else {
      static const bool said = [] {
        reshade::log::message(reshade::log::level::error, "[TW DLAA helper] Test: RENODX_TW_TEST_RR_FAULT names no fault.");
        return true;
      }();
      return;
    }
    static const bool said = [] {
      reshade::log::message(reshade::log::level::info, "[TW DLAA helper] Test: a wrong input of Ray Reconstruction is planted.");
      return true;
    }();
  }

  // Copies of all it reads and writes onto `list`, every texture in COMMON before and after. Nothing without `take`.
  void Record(ID3D12Device* device, ID3D12GraphicsCommandList* list, const NVSDK_NGX_D3D12_DLSSD_Eval_Params& parameters, const Facts& facts) {
    static const std::filesystem::path folder = Read(L"RENODX_TW_TEST_RR_PICTURES");
    picture_ = {};
    if (folder.empty()) return;
    if (taken_ == FRAMES.size() && !writing_) {
      Finish();
    }
    std::error_code error;
    if (taken_ == FRAMES.size() || !std::filesystem::exists(folder / "take", error)) return;
    picture_.path = folder / FRAMES[taken_];
    const UINT width = parameters.InRenderSubrectDimensions.Width;
    const UINT height = parameters.InRenderSubrectDimensions.Height;
    struct Texture {
      std::string_view name;
      ID3D12Resource* resource;
    };
    for (const Texture& texture : {
             Texture{.name = "color", .resource = parameters.pInColor},
             Texture{.name = "diffuse_albedo", .resource = parameters.pInDiffuseAlbedo},
             Texture{.name = "specular_albedo", .resource = parameters.pInSpecularAlbedo},
             Texture{.name = "normals", .resource = parameters.pInNormals},
             Texture{.name = "roughness", .resource = parameters.pInRoughness},
             Texture{.name = "depth", .resource = parameters.pInDepth},
             Texture{.name = "motion", .resource = parameters.pInMotionVectors},
             Texture{.name = "specular_hit_distance", .resource = parameters.pInSpecularHitDistance},
             Texture{.name = "output", .resource = parameters.pInOutput},
             Texture{.name = "transparency_layer", .resource = parameters.pInTransparencyLayer},
             Texture{.name = "color_before", .resource = parameters.pInColorBeforeTransparency},
             Texture{.name = "dof_guide", .resource = parameters.pInDepthOfFieldGuide},
             Texture{.name = "motion_reflections", .resource = parameters.pInMotionVectorsReflections},
             Texture{.name = "mirror_motion", .resource = facts.mirror_motion},
             Texture{.name = "mirror_normal", .resource = facts.mirror_normal},
         }) {
      const bool output = texture.resource == parameters.pInOutput;
      if (texture.resource == nullptr) {
        picture_.text += std::format("{} none\n", texture.name);
      } else if (!Copy(device, list, texture.name, texture.resource, (output ? facts.output_width : width), (output ? facts.output_height : height))) {
        picture_.text += std::format("{} failed\n", texture.name);
      }
    }
    picture_.text += std::format("jitter {} {}\nmv_scale {} {}\nreset {}\nrender {} {}\noutput_size {} {}\npreset {}\nframe_ms {}\npaths_frame {}\n",
                                 parameters.InJitterOffsetX, parameters.InJitterOffsetY, parameters.InMVScaleX, parameters.InMVScaleY,
                                 parameters.InReset, width, height, facts.output_width, facts.output_height, facts.preset,
                                 parameters.InFrameTimeDeltaInMsec, facts.paths_frame);
    for (const auto& [name, matrix] :
         {std::pair{"world_to_view", parameters.pInWorldToViewMatrix}, std::pair{"view_to_clip", parameters.pInViewToClipMatrix}}) {
      picture_.text += name;
      for (const float value : std::span(matrix, MATRIX)) {
        picture_.text += std::format(" {}", value);
      }
      picture_.text += '\n';
    }
  }

  // The list recorded last is submitted, done at `fence`'s `value`: its files are written by a thread of their own, for the game waits for
  // this one.
  void Submitted(ID3D12Fence* fence, uint64_t value) {
    if (picture_.path.empty()) return;
    writing_ = true;
    // The second picture's thread waits for the first's: `take` goes when both stand.
    writer_ = std::thread([this, picture = std::exchange(picture_, {}), before = std::move(writer_), last = ++taken_ == FRAMES.size(),
                           fence = Microsoft::WRL::ComPtr<ID3D12Fence>(fence), value]() mutable {
      if (before.joinable()) {
        before.join();
      }
      Write(&picture, fence.Get(), value);
      if (last) {
        std::error_code error;
        std::filesystem::remove(picture.path.parent_path() / "take", error);
        writing_ = false;
      }
    });
  }

  // The files under way written, the threads ended. The next `take` starts with `a` again.
  void Finish() {
    if (writer_.joinable()) {
      writer_.join();
    }
    taken_ = 0;
  }

 private:
  static constexpr std::array<std::string_view, 2> FRAMES = {"a", "b"};
  static constexpr size_t MATRIX = 16;
  static constexpr DWORD GPU_WAIT_MS = 60'000;

  struct Buffer {
    std::string_view name;
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    UINT pitch = 0;
    UINT rows = 0;
    UINT64 row_bytes = 0;
  };
  struct Picture {
    std::filesystem::path path;  // without the names' ends; empty: no picture
    std::vector<Buffer> buffers;
    std::string text;
  };

  static std::wstring Read(const wchar_t* name) {
    std::array<wchar_t, MAX_PATH> value = {};
    const DWORD length = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
    return length < value.size() ? std::wstring(value.data(), length) : std::wstring();
  }

  // The first `width` x `height` texels of `texture` into a buffer of their own, and the texture's line.
  bool Copy(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::string_view name, ID3D12Resource* texture, UINT width, UINT height) {
    D3D12_RESOURCE_DESC desc = texture->GetDesc();
    desc.Width = std::min(desc.Width, UINT64{width});
    desc.Height = std::min(desc.Height, height);
    desc.MipLevels = 1;
    desc.Alignment = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    Buffer copy = {.name = name};
    UINT64 size = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &copy.rows, &copy.row_bytes, &size);
    copy.pitch = footprint.Footprint.RowPitch;
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC bytes = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                       .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bytes, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(copy.buffer.GetAddressOf())))) {
      return false;
    }
    // One texture at a time: a planted fault gives the same one twice.
    D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                      .Transition = {.pResource = texture, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                     .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
    list->ResourceBarrier(1, &barrier);
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = copy.buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_BOX box = {.right = static_cast<UINT>(desc.Width), .bottom = desc.Height, .back = 1};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(1, &barrier);
    picture_.text += std::format("{} {} {} {} {}\n", name, static_cast<uint32_t>(desc.Format), desc.Width, desc.Height, copy.row_bytes);
    picture_.buffers.push_back(std::move(copy));
    return true;
  }

  static void Write(Picture* picture, ID3D12Fence* fence, uint64_t value) {
    const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const bool finished = done != nullptr && SUCCEEDED(fence->SetEventOnCompletion(value, done)) && WaitForSingleObject(done, GPU_WAIT_MS) == WAIT_OBJECT_0;
    if (!finished) {
      // The GPU may still write them: they are never let go, nor the event it sets.
      for (Buffer& copy : picture->buffers) {
        copy.buffer.Detach();
      }
      reshade::log::message(reshade::log::level::error, "[TW DLAA helper] Test: Ray Reconstruction's pictures: the GPU did not finish.");
      return;
    }
    CloseHandle(done);
    const auto path = [picture](std::string_view end) {
      std::filesystem::path file = picture->path;
      return file += end;
    };
    bool good = true;
    for (const Buffer& copy : picture->buffers) {
      std::ofstream file(path(std::format("_{}.raw", copy.name)), std::ios::binary);
      void* rows = nullptr;
      if (FAILED(copy.buffer->Map(0, nullptr, &rows))) {
        good = false;
        break;
      }
      for (UINT row = 0; row < copy.rows; ++row) {
        file.write(static_cast<const char*>(rows) + (size_t{row} * copy.pitch), static_cast<std::streamsize>(copy.row_bytes));
      }
      copy.buffer->Unmap(0, nullptr);
      file.close();
      good = good && file.good();
    }
    if (good) {
      std::ofstream(path(".txt"), std::ios::binary) << picture->text;
    }
    reshade::log::message((good ? reshade::log::level::info : reshade::log::level::error),
                          std::format("[TW DLAA helper] Test: Ray Reconstruction's picture {} {}.", picture->path.filename().string(),
                                      (good ? "written" : "could not be written"))
                              .c_str());
  }

  Picture picture_;  // recorded, not submitted
  size_t taken_ = 0;
  std::atomic_bool writing_ = false;  // both pictures taken, `take` still there
  std::thread writer_;
};

}  // namespace twattila::dlaa_helper
