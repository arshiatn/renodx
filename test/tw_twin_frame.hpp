/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the tests of a game's frame with the upscaler before the tone mapper share (tw_ryse_before_tm, tw_romer_before_tm): the
// device, textures and their contents, the pictures' comparison, a stand-in for the upscaler's helper. After the game's header.
#pragma once

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "./tw_device.hpp"
#include "./tw_particle_history/mock_reshade.hpp"

static std::vector<std::string> messages;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  if (messages.size() < 400) std::printf("  log: %s\n", message);
  messages.emplace_back(message);
}

using Microsoft::WRL::ComPtr;

static int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit(1); } } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT TEXTURE = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
constexpr DXGI_FORMAT SCENE_FORMAT = DXGI_FORMAT_R11G11B10_FLOAT;
constexpr DXGI_FORMAT HALF_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;  // the add-on's upgrade of the game's 8-bit targets

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext1> context;
static mock::Device mock_device;
// No tracked state: the bound shaders come from Run itself.
struct UntrackedList : mock::CommandList {
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
};
static UntrackedList mock_list;
static twattila::dlaa_bridge::Shared shared = {};
static std::atomic<uint32_t> evaluations = 0;
static std::atomic<uint32_t> answer = 1;

struct Made {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11RenderTargetView> rtv;
};

static Made Make(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  Made made;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), made.texture.GetAddressOf())));
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) REQUIRE(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf())));
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf())));
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) REQUIRE(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.rtv.GetAddressOf())));
  return made;
}

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
  return buffer;
}

static float FromHalf(uint16_t value) {
  const uint32_t exponent = (value >> 10) & 0x1Fu;
  const uint32_t mantissa = value & 0x3FFu;
  const float result = (exponent == 0) ? std::ldexp(static_cast<float>(mantissa), -24) : std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
  return ((value & 0x8000u) != 0) ? -result : result;
}

static uint16_t ToHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 127 + 15;
  return (exponent <= 0) ? uint16_t{0} : static_cast<uint16_t>((exponent << 10) | ((bits >> 13) & 0x3FFu));
}

using Texel = std::array<uint16_t, 4>;

static std::vector<std::byte> ReadBack(ID3D11Texture2D* texture, UINT texel_bytes, UINT* width, UINT* height) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  *width = desc.Width;
  *height = desc.Height;
  std::vector<std::byte> bytes(size_t{desc.Width} * desc.Height * texel_bytes);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(&bytes[size_t{row} * desc.Width * texel_bytes], static_cast<const std::byte*>(mapped.pData) + (size_t{row} * mapped.RowPitch), size_t{desc.Width} * texel_bytes);
  }
  context->Unmap(staging.Get(), 0);
  return bytes;
}

static std::vector<Texel> Halves(ID3D11Texture2D* texture) {
  UINT width = 0;
  UINT height = 0;
  const auto bytes = ReadBack(texture, sizeof(Texel), &width, &height);
  std::vector<Texel> texels(size_t{width} * height);
  std::memcpy(texels.data(), bytes.data(), bytes.size());
  return texels;
}

static std::filesystem::path picture_folder;

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    REQUIRE(false);
  }
  return code;
}

static void SavePicture(const std::vector<Texel>& texels, const std::string& name) {
  constexpr UINT STEP = 2;
  constexpr UINT WIDE = WIDTH / STEP;
  constexpr UINT HIGH = HEIGHT / STEP;
  std::vector<uint8_t> file(54 + (size_t{WIDE} * HIGH * 3));
  const uint32_t bytes = static_cast<uint32_t>(file.size());
  file[0] = 'B';
  file[1] = 'M';
  std::memcpy(&file[2], &bytes, 4);
  const std::array<uint32_t, 5> header = {54, 40, WIDE, HIGH, 1u | (24u << 16)};
  std::memcpy(&file[10], header.data(), sizeof(header));
  for (UINT y = 0; y < HIGH; ++y) {
    for (UINT x = 0; x < WIDE; ++x) {
      const Texel& texel = texels[(size_t{(HIGH - 1 - y) * STEP} * WIDTH) + (size_t{x} * STEP)];
      for (size_t channel = 0; channel < 3; ++channel) {
        const float value = std::clamp(FromHalf(texel[2 - channel]), 0.f, 1.f);
        file[54 + (((size_t{y} * WIDE) + x) * 3) + channel] = static_cast<uint8_t>((value * 255.f) + .5f);
      }
    }
  }
  std::ofstream(picture_folder / (name + ".bmp"), std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

struct Difference {
  double worst = 0.;
  size_t past = 0;
  std::array<size_t, 4> box = {WIDTH, HEIGHT, 0, 0};  // of the pixels past it
  size_t worst_index = 0;
};
static Difference Compare(const std::vector<Texel>& a, const std::vector<Texel>& b) {
  Difference difference;
  for (size_t index = 0; index < a.size(); ++index) {
    for (size_t channel = 0; channel < 3; ++channel) {
      const double off = std::abs(double{FromHalf(a[index][channel])} - FromHalf(b[index][channel]));
      if (off > difference.worst) {
        difference.worst = off;
        difference.worst_index = index;
      }
      if (off <= 1. / 1023.) continue;
      ++difference.past;
      const size_t x = index % WIDTH;
      const size_t y = index / WIDTH;
      difference.box = {std::min(difference.box[0], x), std::min(difference.box[1], y), std::max(difference.box[2], x), std::max(difference.box[3], y)};
    }
  }
  return difference;
}

static void StartDevice() {
  // A crash is a line and an end: Windows' own handling kept the program's file open.
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* pointers) -> LONG {
    std::printf("FAIL crash 0x%08lX at %p (the program at %p)\n", pointers->ExceptionRecord->ExceptionCode, pointers->ExceptionRecord->ExceptionAddress, static_cast<void*>(GetModuleHandleW(nullptr)));
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
  });
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter != nullptr);
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  ComPtr<ID3D11DeviceContext> plain;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, plain.GetAddressOf())));
  REQUIRE(SUCCEEDED(plain.As(&context)));
  mock_device.native = device;
  mock_list.owner = &mock_device;
  mock_list.native = plain;
}

// The bridge as the helper's start and Prepare leave it, a thread in the helper's place that answers at once.
struct StandInHelper {
  StandInHelper() {
    auto& bridge = twattila::dlaa_bridge::bridge;
    shared.ready = twattila::dlaa_bridge::READY_UP;
    bridge.started = true;
    bridge.failed = false;
    bridge.shared = &shared;
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    REQUIRE(bridge.request != nullptr && bridge.done != nullptr && bridge.process != nullptr);
    REQUIRE(SUCCEEDED(device.As(&bridge.device)));
    REQUIRE(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
    thread = std::thread([this] {
      auto& bridge = twattila::dlaa_bridge::bridge;
      while (!stop.load()) {
        if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
        ++evaluations;
        shared.evaluated = answer.load();
        shared.done_value = shared.value;
        SetEvent(bridge.done);
      }
    });
    const auto bridged = [](DXGI_FORMAT format, UINT width, UINT height) -> twattila::dlaa_bridge::Texture {
      const Made made = Make(width, height, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
      return {.texture = made.texture, .srv = made.srv, .uav = made.uav};
    };
    bridge.width = WIDTH;
    bridge.height = HEIGHT;
    bridge.input_width = WIDTH;
    bridge.input_height = HEIGHT;
    bridge.fg_format = twattila::frame_generation::Format();
    bridge.options.bounce = bridge.options.light_mask = bridge.options.tint = false;  // the set of a frame without ray tracing (PrepareOptions)
    bridge.color = bridged(HALF_FORMAT, WIDTH, HEIGHT);
    bridge.depth = bridged(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT);
    bridge.motion = bridged(DXGI_FORMAT_R16G16_FLOAT, WIDTH, HEIGHT);
    bridge.output = bridged(HALF_FORMAT, WIDTH, HEIGHT);
    bridge.dlss_exposure_texture = bridged(DXGI_FORMAT_R16_FLOAT, 1, 1);
  }
  ~StandInHelper() {
    stop.store(true);
    thread.join();
  }

  std::atomic<bool> stop = false;
  std::thread thread;
};
