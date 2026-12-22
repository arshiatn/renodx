/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldiers' records (soldier_motion.hpp TakeRecords, R-2397) on the card. B-ALL: the stress battle's 173,725 instances in the first frame, in draws
// of every size, streamed out by a point an instance as the add-on does: none lost while the buffer grows inside the frame, every draw's first record
// the one it reads at b10 by offset, every block's start a multiple of 64; last frame's records whole beside this frame's.
// A control's exe (run.ps1) has one line of the header changed and must fail.

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "src/games/twattila/soldier_motion.hpp"
#include "test/tw_device.hpp"

using Microsoft::WRL::ComPtr;
namespace sm = twattila::soldier_motion;

static void Require(bool good, const char* what) {
  if (!good) throw std::runtime_error(what);
}

int main(int argc, char**) try {
  const bool control = argc > 1;
  constexpr UINT INSTANCES = 173725;
  constexpr int FRAMES = 3;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  Require(adapter != nullptr, "no adapter");
  Require(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "no device");
  ComPtr<ID3D11DeviceContext1> context1;
  Require(SUCCEEDED(context.As(&context1)), "D3D11.1");
  const std::string code = R"(
    cbuffer first_record : register(b10) { uint first; }
    cbuffer draw : register(b0) { uint number; uint frame; }
    void main(uint instance : SV_InstanceID, out float4 position : SV_Position, out uint4 a : RECORD0, out uint4 b : RECORD1, out uint4 c : RECORD2, out uint4 d : RECORD3) {
      position = 0; a = uint4(number, instance, first, frame); b = a + 1; c = a + 2; d = a + 3; })";
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  Require(SUCCEEDED(D3DCompile(code.data(), code.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &blob, &errors)), "the point shader");
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> output;
  Require(SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader)), "the vertex shader");
  constexpr D3D11_SO_DECLARATION_ENTRY ENTRIES[] = {{0, "RECORD", 0, 0, 4, 0}, {0, "RECORD", 1, 0, 4, 0}, {0, "RECORD", 2, 0, 4, 0}, {0, "RECORD", 3, 0, 4, 0}};
  constexpr UINT STRIDE = sm::RECORD_BYTES;
  Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(blob->GetBufferPointer(), blob->GetBufferSize(), ENTRIES, 4, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                 nullptr, &output)), "the stream output");
  const D3D11_BUFFER_DESC draw_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> draw_constants;
  Require(SUCCEEDED(device->CreateBuffer(&draw_desc, nullptr, &draw_constants)), "constants");
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->GSSetShader(output.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, draw_constants.GetAddressOf());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);

  struct Draw {
    UINT first = 0;
    UINT instances = 0;
  };
  sm::Records records;
  std::array<std::vector<Draw>, FRAMES> frames;
  size_t refused = 0;
  size_t apart = 0;  // first records that are no block's start, or lie in another draw's
  size_t wrong = 0;  // records with another draw's, instance's or first record's number than their own
  size_t checked = 0;
  const auto check = [&](int frame, const sm::Records::Side& side) {
    D3D11_BUFFER_DESC desc = {.ByteWidth = side.capacity * sm::RECORD_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)), "staging");
    context->CopyResource(staging.Get(), side.buffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
    const auto* words = static_cast<const uint32_t*>(mapped.pData);
    for (size_t draw = 0; draw < frames[frame].size(); ++draw) {
      for (UINT instance = 0; instance < frames[frame][draw].instances; ++instance) {
        const uint32_t expected[4] = {static_cast<uint32_t>(draw), instance, frames[frame][draw].first, static_cast<uint32_t>(frame)};
        const uint32_t* record = words + ((size_t{frames[frame][draw].first} + instance) * 16);
        bool good = true;
        for (uint32_t word = 0; word < 16; ++word) good = good && record[word] == expected[word % 4] + (word / 4);
        wrong += (good ? 0u : 1u);
        ++checked;
      }
    }
    context->Unmap(staging.Get(), 0);
  };
  for (int frame = 0; frame < FRAMES; ++frame) {
    UINT left = INSTANCES;
    UINT end = 0;
    for (uint32_t number = 0; left != 0; ++number) {
      // 1 to 210 instances a draw, whole blocks and one past them among them.
      const UINT size = (number % 5 == 0 ? 64u : (number % 5 == 1 ? 65u : 1u + ((number * 37u) % 210u)));
      const UINT instances = std::min(left, size);
      left -= instances;
      UINT first = 0;
      if (FAILED(sm::TakeRecords(device.Get(), context.Get(), 100 + static_cast<uint64_t>(frame), instances, &records, &first))) {
        ++refused;
        frames[frame].push_back({});
        continue;
      }
      apart += (first % sm::BLOCK != 0 || first < end ? 1u : 0u);
      end = first + instances;
      frames[frame].push_back({.first = first, .instances = instances});
      const std::array<uint32_t, 4> constants = {number, static_cast<uint32_t>(frame), 0, 0};
      context->UpdateSubresource(draw_constants.Get(), 0, nullptr, constants.data(), 0, 0);
      const UINT constant = first / sm::BLOCK * sm::FIRST_RECORD_CONSTANTS;
      context1->VSSetConstantBuffers1(10, 1, records.first_records.GetAddressOf(), &constant, &sm::FIRST_RECORD_CONSTANTS);
      const UINT offset = first * sm::RECORD_BYTES;
      context->SOSetTargets(1, records.sides[records.index].buffer.GetAddressOf(), &offset);
      context->DrawInstanced(1, instances, 0, 0);
      ID3D11Buffer* none = nullptr;
      context->SOSetTargets(1, &none, nullptr);
    }
    check(frame, records.sides[records.index]);
    if (frame != 0) check(frame - 1, records.sides[records.index ^ 1]);
  }
  Require(device->GetDeviceRemovedReason() == S_OK, "the device was lost");
  const bool good = refused == 0 && apart == 0 && wrong == 0 && checked == size_t{INSTANCES} * (FRAMES + FRAMES - 1);
  std::printf("%s: B-ALL %u instances a frame in %zu draws: %zu draws refused, %zu first records apart, %zu of %zu records wrong; grown inside a frame %u times, %u records of room\n",
              (good ? "PASS" : "FAIL"), INSTANCES, frames[0].size(), refused, apart, wrong, checked, records.grown, records.sides[records.index].capacity);
  if (control) std::printf("%s\n", (good ? "MISSED control" : "CAUGHT control"));
  return (good != control ? 0 : 1);
} catch (const std::exception& error) {
  std::printf("FAIL: %s\n", error.what());
  return 2;
}
