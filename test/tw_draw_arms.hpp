/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One draw of a recorded "draws" frame made again in several ways over the same picture, their pictures compared: for the tests
// that include tw_d3d11_replay's replay.cpp (its device, context, Frame and Compile in scope; `#define main` before it, as
// tw_surface_targets).
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace draw_arms {

static void Check(bool good, const std::string& name, const std::string& detail = {}) {
  std::printf("%s %s%s%s\n", (good ? "PASS" : "FAIL"), name.c_str(), (detail.empty() ? "" : ": "), detail.c_str());
  failures += (good ? 0 : 1);
}

static bool OpenDevice() {
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  return SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                     context.GetAddressOf()));
}

// A command list with the game's bound vertex and pixel shader (renodx::utils::state GetCurrentShaderHash), as test\tw_ruse_bridge's.
struct GameList : mock::CommandList {
  mock::Device game_device;
  renodx::utils::state::internal::CommandListState<reshade::api::device_api::d3d11> bound;
  renodx::utils::pipeline::PipelineInfo vertex_shader;
  renodx::utils::pipeline::PipelineInfo pixel_shader;

  GameList() {
    game_device.native = device;
    owner = &game_device;
    native = context;
  }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    *data = std::memcmp(guid, &__uuidof(renodx::utils::state::internal::CommandListStateHandle), sizeof(GUID)) == 0 ? reinterpret_cast<uint64_t>(&bound.handle) : 0u;
  }
  void Bind(uint32_t vertex_hash, uint32_t pixel_hash) {
    using reshade::api::pipeline_stage;
    for (const auto& [stage, info, hash] : {std::tuple{pipeline_stage::vertex_shader, &vertex_shader, vertex_hash},
                                            std::tuple{pipeline_stage::pixel_shader, &pixel_shader, pixel_hash}}) {
      info->shader_details.clear();
      info->shader_details.push_back({.shader_hash = hash, .stage = stage});
      bound.snapshot.bound_pipeline_infos[renodx::utils::pipeline::GetShaderStageIndex(stage)] = info;
    }
  }
};

// What a draw reads of the context's state (its constants, textures and samplers apart: no hook tested here changes them).
struct Bound {
  static constexpr UINT BUFFERS = 4;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> indices;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  std::array<ComPtr<ID3D11Buffer>, BUFFERS> vertices;
  std::array<UINT, BUFFERS> strides = {};
  std::array<UINT, BUFFERS> offsets = {};
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;

  bool operator==(const Bound&) const = default;
};

static Bound Now() {
  Bound now;
  context->VSGetShader(now.vertex_shader.GetAddressOf(), nullptr, nullptr);
  context->PSGetShader(now.pixel_shader.GetAddressOf(), nullptr, nullptr);
  context->IAGetInputLayout(now.layout.GetAddressOf());
  context->IAGetIndexBuffer(now.indices.GetAddressOf(), &now.index_format, &now.index_offset);
  std::array<ID3D11Buffer*, Bound::BUFFERS> vertices = {};
  context->IAGetVertexBuffers(0, Bound::BUFFERS, vertices.data(), now.strides.data(), now.offsets.data());
  for (size_t slot = 0; slot < vertices.size(); ++slot) now.vertices[slot].Attach(vertices[slot]);
  context->IAGetPrimitiveTopology(&now.topology);
  context->RSGetState(now.rasterizer.GetAddressOf());
  context->OMGetDepthStencilState(now.depth_state.GetAddressOf(), &now.stencil_reference);
  context->OMGetBlendState(now.blend.GetAddressOf(), now.blend_factor.data(), &now.sample_mask);
  context->OMGetRenderTargets(1, now.target.GetAddressOf(), now.depth.GetAddressOf());
  return now;
}

static ComPtr<ID3D11Texture2D> TextureOf(ID3D11View* view) {
  ComPtr<ID3D11Texture2D> texture;
  if (view != nullptr) {
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    resource.As(&texture);
  }
  return texture;
}

// A copy of a texture's contents, for CopyResource back.
static ComPtr<ID3D11Texture2D> Kept(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  ComPtr<ID3D11Texture2D> kept;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, kept.GetAddressOf()))) throw std::runtime_error("a picture could not be kept");
  context->CopyResource(kept.Get(), texture);
  return kept;
}

static UINT TexelBytes(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
      return 16;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_SNORM:
    case DXGI_FORMAT_R32G32_TYPELESS:
    case DXGI_FORMAT_R32G32_FLOAT:
    case DXGI_FORMAT_R32G32_UINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
      return 8;
    case DXGI_FORMAT_R8_UNORM:
      return 1;
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R16_FLOAT:
    case DXGI_FORMAT_R16_UNORM:
      return 2;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R16G16_TYPELESS:
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_R32_FLOAT:
    case DXGI_FORMAT_R32_UINT:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
      return 4;
    default:
      throw std::runtime_error(std::format("a target of format {} is not known to the test", static_cast<int>(format)));
  }
}

struct Picture {
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT width = 0;
  std::vector<uint8_t> bytes;  // the first subresource, its rows without padding
};

static Picture ReadPicture(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  Picture picture = {.format = desc.Format, .width = desc.Width};
  const size_t row = size_t{desc.Width} * TexelBytes(desc.Format);
  const UINT rows = desc.Height;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) throw std::runtime_error("no staging texture");
  context->CopyResource(staging.Get(), texture);
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) throw std::runtime_error("a picture could not be read");
  picture.bytes.resize(row * rows);
  for (UINT y = 0; y < rows; ++y) std::memcpy(&picture.bytes[row * y], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), row);
  context->Unmap(staging.Get(), 0);
  return picture;
}

static std::vector<uint8_t> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const D3D11_BUFFER_DESC read = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(device->CreateBuffer(&read, nullptr, staging.GetAddressOf()))) throw std::runtime_error("no staging buffer");
  context->CopyResource(staging.Get(), buffer);
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) throw std::runtime_error("a buffer could not be read");
  std::vector<uint8_t> bytes(static_cast<const uint8_t*>(mapped.pData), static_cast<const uint8_t*>(mapped.pData) + desc.ByteWidth);
  context->Unmap(staging.Get(), 0);
  return bytes;
}

static ComPtr<ID3D11Buffer> MakeBuffer(const void* data, size_t bytes, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  if (FAILED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) throw std::runtime_error("a buffer could not be made");
  return buffer;
}

// Texels apart, and the most one channel is apart in steps of its format (the formats of the scene's light, the G-buffer, the depth and our drawn
// motion, depth and normal; others: 0).
struct Apart {
  size_t texels = 0;
  uint32_t steps = 0;
};

static Apart Compare(const Picture& one, const Picture& other) {
  if (one.format != other.format || one.bytes.size() != other.bytes.size()) throw std::runtime_error("two pictures of other sizes");
  Apart apart;
  const size_t texel = TexelBytes(one.format);
  for (size_t at = 0; at < one.bytes.size(); at += texel) {
    if (std::memcmp(&one.bytes[at], &other.bytes[at], texel) == 0) continue;
    ++apart.texels;
    // Sign apart, a float's bits rise with its value: the steps between two of one sign are their bits' difference.
    const auto steps = [&](uint32_t first, uint32_t second) { apart.steps = std::max(apart.steps, first > second ? first - second : second - first); };
    if (one.format == DXGI_FORMAT_R16G16B16A16_FLOAT || one.format == DXGI_FORMAT_R16G16B16A16_TYPELESS) {
      std::array<std::array<uint16_t, 4>, 2> halves = {};
      std::memcpy(halves[0].data(), &one.bytes[at], texel);
      std::memcpy(halves[1].data(), &other.bytes[at], texel);
      for (size_t channel = 0; channel < 4; ++channel) steps(halves[0][channel], halves[1][channel]);
    } else if (one.format == DXGI_FORMAT_R11G11B10_FLOAT) {
      std::array<uint32_t, 2> words = {};
      std::memcpy(&words[0], &one.bytes[at], texel);
      std::memcpy(&words[1], &other.bytes[at], texel);
      steps(words[0] & 0x7FFu, words[1] & 0x7FFu);
      steps((words[0] >> 11) & 0x7FFu, (words[1] >> 11) & 0x7FFu);
      steps(words[0] >> 22, words[1] >> 22);
    } else if (one.format == DXGI_FORMAT_R24G8_TYPELESS || one.format == DXGI_FORMAT_D24_UNORM_S8_UINT) {
      std::array<uint32_t, 2> words = {};
      std::memcpy(&words[0], &one.bytes[at], texel);
      std::memcpy(&words[1], &other.bytes[at], texel);
      steps(words[0] & 0xFFFFFFu, words[1] & 0xFFFFFFu);
    } else if (one.format == DXGI_FORMAT_R32G32_FLOAT) {
      std::array<std::array<uint32_t, 2>, 2> words = {};
      std::memcpy(words[0].data(), &one.bytes[at], texel);
      std::memcpy(words[1].data(), &other.bytes[at], texel);
      for (size_t channel = 0; channel < 2; ++channel) steps(words[0][channel], words[1][channel]);
    } else if (one.format == DXGI_FORMAT_R32_UINT) {  // the drawn normal, 16 bits a part
      std::array<std::array<uint16_t, 2>, 2> parts = {};
      std::memcpy(parts[0].data(), &one.bytes[at], texel);
      std::memcpy(parts[1].data(), &other.bytes[at], texel);
      for (size_t part = 0; part < 2; ++part) steps(parts[0][part], parts[1][part]);
    } else if (one.format == DXGI_FORMAT_R8G8B8A8_TYPELESS || one.format == DXGI_FORMAT_R8G8B8A8_UNORM || one.format == DXGI_FORMAT_B8G8R8A8_UNORM
               || one.format == DXGI_FORMAT_B8G8R8A8_TYPELESS) {
      for (size_t channel = 0; channel < texel; ++channel) steps(one.bytes[at + channel], other.bytes[at + channel]);
    }
  }
  return apart;
}

// The pipeline statistics of what `draw` draws.
static D3D11_QUERY_DATA_PIPELINE_STATISTICS Counted(const std::function<void()>& draw) {
  constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  ComPtr<ID3D11Query> query;
  if (FAILED(device->CreateQuery(&STATISTICS, query.GetAddressOf()))) throw std::runtime_error("no query");
  context->Begin(query.Get());
  draw();
  context->End(query.Get());
  D3D11_QUERY_DATA_PIPELINE_STATISTICS counts = {};
  HRESULT result = S_FALSE;
  while (result == S_FALSE) {
    result = context->GetData(query.Get(), &counts, sizeof(counts), 0);
    std::this_thread::yield();
  }
  if (FAILED(result)) throw std::runtime_error("the device is gone");
  return counts;
}

static uint32_t EventShader(const json& event, const char* stage) {
  const std::string hash = event["values"].value(stage, std::string());
  return hash.empty() ? 0u : static_cast<uint32_t>(std::stoul(hash, nullptr, 16));
}

// A "draws" frame up to its last draw that `asked` is true for, those draws made even where the game's own call never ran (all
// of their statistics 0: draws::Replay leaves such a draw out). False: no such frame, or none of its draws is asked for.
static bool LoadUntil(const fs::path& folder, const std::function<bool(const json& event)>& asked, Frame* frame) {
  if (!LoadFrame(folder, frame, true) || !frame->manifest.value("draws", false)) return false;
  auto& events = frame->manifest["events"];
  std::vector<int> wanted;
  size_t end = 0;
  for (size_t at = 0; at < events.size(); ++at) {
    if (events[at]["name"] != "draw" || !asked(events[at])) continue;
    wanted.push_back(events[at]["index"].get<int>());
    end = at + 1;
  }
  if (wanted.empty()) return false;
  events.erase(events.begin() + static_cast<std::ptrdiff_t>(end), events.end());
  frame->copies.resize(events.back()["copies"].get<size_t>());
  for (auto& row : frame->manifest["stats"]) {
    if (std::ranges::find(wanted, row[0].get<int>()) != wanted.end()) {
      row[1] = nullptr;
    }
  }
  return true;
}

// `source` with `line`, there once, made `fault`.
static std::string Planted(std::string source, const std::string& line, const std::string& fault) {
  const size_t at = source.find(line);
  if (at == std::string::npos || source.find(line, at + 1) != std::string::npos) throw std::runtime_error("a planted fault's line is not there once: " + line);
  return source.replace(at, line.size(), fault);
}

}  // namespace draw_arms
