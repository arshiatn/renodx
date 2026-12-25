/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The motion of what the wind moves (twattila/unreal_motion.hpp) in both Unreal games, on the graphics card at 3840x2160: tests/leaf_motion.cpp of
 * Tales of Arise and Expeditions: Rome run it with their own host, rows and input shader.
 *  Always: a leaf of our own (a quad the time or a SpeedTree buffer moves) through the add-on's callbacks in a base pass, the camera moving, both
 *   frames jittered, a wall drawn over it later; then the game's input shader. The truth is another shader with last frame's numbers of its own.
 *   Bars: within 0.05 pixels of the truth on the leaf; the same bits as without our picture everywhere else, and where the game has a velocity;
 *   nothing while the world stands still, without history, in the first frame, with a hull shader, too few targets or another depth; every
 *   binding back; a new size works; SpeedTree's leaves only once their buffer holds the frame before's rows.
 *  With the games' own shaders (arguments: their folder, then the lists moving_base, velocity, pairs and mixed, text files of hashes):
 *   every listed moving base pass shader is found and patched, the card makes it.
 *   Every velocity shader patched the same way gives, to 1e-4, the place that the game's own shader gives on this frame's View and the one it gives on
 *   last frame's (its TEXCOORD6: what the game drew then, for a thing that stands still while the camera and the time go on), in every point. Last
 *   frame's View is the rows that the add-on maps: a row that is missing in its table is not seen here. Both programs run every operation as written.
 *   Not tessellated ones, whose places come out of a later stage: as many as the game has.
 *   Epic's own last place (TEXCOORD7) is the same one, so the table of the View's rows is Epic's; but for `mixed`, shaders whose material reads this
 *   frame's View once for both places, and for the particles (cards, beams, trails: as many as the game has), which take this frame's translation for
 *   both: each of those has to come out apart, or the truth could not tell the two frames from each other.
 *   A base pass shader's second draw at the depth of the game's own pre-pass shader stamps at least 99.9 % of the pixels. (Cards are never redrawn; a
 *   solid beam or trail is, as a thing that stands.)
 */

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <d3d11_1.h>
#include <wrl/client.h>

#include "../../twattila/unreal_motion.hpp"
#include "../../expeditionsrome/tests/reshade_mocks.hpp"
#include "./warp.hpp"

namespace leaf_motion {

namespace motion = twattila::unreal_motion;
namespace dxbc = twattila::dxbc;
using Microsoft::WRL::ComPtr;
using Row = std::array<float, 4>;
using Size = std::array<uint32_t, 2>;
using Code = std::vector<uint8_t>;

struct Game {
  std::string name;
  const motion::Host* host = nullptr;
  std::span<const uint8_t> prepare;  // its input shader
  UINT leaf_slot = 0;                // our picture there
  DXGI_FORMAT depth = DXGI_FORMAT_UNKNOWN;
  DXGI_FORMAT depth_target = DXGI_FORMAT_UNKNOWN;
  DXGI_FORMAT depth_read = DXGI_FORMAT_UNKNOWN;
  void (*next_frames)(uint64_t count) = nullptr;
  void (*set_active)(bool active) = nullptr;
  // Of its velocity shaders (Shipped::Velocity).
  size_t particles = 0;
  size_t tessellated = 0;
};

constexpr Size SCREEN = {3840, 2160};
constexpr float NEAR_PLANE = 10.f;
constexpr size_t VIEW_ROWS = 200;
constexpr uint32_t WIND_READ = 7;  // the rows of SpeedTree's buffer that a shader declares

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11DepthStencilView> dsv;
};

inline void Expect(bool condition, const std::string& label) {
  if (!condition) throw std::runtime_error(label);
}

// The same numbers in every run.
class Random {
 public:
  explicit Random(uint32_t seed) : state_(seed | 1u) {}
  float Next(float low, float high) {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return low + ((high - low) * static_cast<float>(state_ >> 8) / 16777216.f);
  }

 private:
  uint32_t state_;
};

struct Camera {
  std::array<float, 3> place = {};
  float yaw = 0.f;  // it looks up by half of it, so that each of the matrix's first three rows moves
  // World minus place to clip, without jitter: reversed depth, no far plane, 90 degrees across.
  [[nodiscard]] std::array<Row, 4> Rows() const {
    const float across = std::cos(yaw);
    const float along = std::sin(yaw);
    const float level = std::cos(yaw / 2.f);
    const float rise = std::sin(yaw / 2.f);
    const float up = static_cast<float>(SCREEN[0]) / static_cast<float>(SCREEN[1]);
    return {{{across, -along * rise * up, 0.f, along * level}, {0.f, level * up, 0.f, rise}, {-along, -across * rise * up, 0.f, across * level}, {0.f, 0.f, NEAR_PLANE, 0.f}}};
  }
};

struct Moment {
  Camera camera;
  std::array<float, 2> jitter = {};  // NDC
  float time = 0.f;
  std::array<Row, dxbc::WIND_LAST_ROWS> wind = {};
};

// The View with both frames' rows; the others as they are in `view`.
inline void SetView(const Game& game, const Moment& now, const Moment& last, std::vector<Row>* view) {
  const auto& rows = game.host->view_rows;
  constexpr size_t PRE_VIEW_TRANSLATION = 4;
  constexpr size_t TIME = 5;
  constexpr size_t CAMERA_PLACE = 6;
  const auto set = [&](const Moment& moment, auto place) {
    const auto picture = moment.camera.Rows();
    for (size_t row = 0; row < picture.size(); ++row) {
      (*view)[rows[row].*place] = {picture[row][0] + (moment.jitter[0] * picture[row][3]), picture[row][1] + (moment.jitter[1] * picture[row][3]), picture[row][2], picture[row][3]};
    }
    const auto& at = moment.camera.place;
    (*view)[rows[PRE_VIEW_TRANSLATION].*place] = {-at[0], -at[1], -at[2], 0.f};
    (*view)[rows[TIME].*place] = {0.f, 0.f, moment.time, moment.time + 100.f};
    (*view)[rows[CAMERA_PLACE].*place] = {at[0], at[1], at[2], 1.f};
  };
  set(now, &dxbc::LastPlace::Row::now);
  set(last, &dxbc::LastPlace::Row::last);
  (*view)[game.host->jitter_row] = {now.jitter[0], now.jitter[1], last.jitter[0], last.jitter[1]};
}

// A leaf as Unreal compiles one: the object's rows, the time or SpeedTree's wind, the View; outputs the base pass's axes.
inline std::string LeafText(const Game& game, bool wind) {
  std::ostringstream text;
  text << "#define PRE " << game.host->view_rows[4].now << "\n#define TIME " << game.host->time_row << "\n#define WIND " << (wind ? 1 : 0) << R"(
cbuffer View : register(b1) { float4 view[TIME + 1]; }
cbuffer Object : register(b2) { float4 object[4]; }
cbuffer Wind : register(b3) { float4 wind[7]; }
void main(float4 local : ATTRIBUTE0, out float4 axis0 : TEXCOORD10, out float4 axis2 : TEXCOORD11, out float4 position : SV_Position) {
  float3 world = local.x * object[0].xyz + local.y * object[1].xyz + local.z * object[2].xyz + object[3].xyz;
#if WIND
  world += wind[0].xyz * wind[1].x + wind[6].xyz;
#else
  world += float3(sin(view[TIME].z * 2) * 30, cos(view[TIME].w * 3) * 10, 0);
#endif
  world += view[PRE].xyz;
  position = world.x * view[0] + world.y * view[1] + world.z * view[2] + view[3];
  axis0 = object[0];
  axis2 = object[2];
})";
  return text.str();
}

inline std::array<float, 3> Sway(const Moment& moment, bool wind) {
  if (!wind) return {std::sin(moment.time * 2.f) * 30.f, std::cos((moment.time + 100.f) * 3.f) * 10.f, 0.f};
  std::array<float, 3> sway;
  for (size_t axis = 0; axis < 3; ++axis) {
    sway[axis] = (moment.wind[0][axis] * moment.wind[1][0]) + moment.wind[6][axis];
  }
  return sway;
}

// The truth, by other means: both frames' numbers handed over apart, nothing of the game's rows; what stands takes the same shader, no sway.
constexpr const char* TRUTH_VERTEX = R"(
cbuffer Truth : register(b0) { float4 now_rows[4]; float4 last_rows[4]; float4 to_now; float4 to_last; float4 jitter; float4 screen; }
void main(float4 local : ATTRIBUTE0, out float4 now : NOW, out float4 last : LAST, out float4 position : SV_Position) {
  const float4 a = float4(local.xyz + to_now.xyz, 1);
  const float4 b = float4(local.xyz + to_last.xyz, 1);
  now = a.x * now_rows[0] + a.y * now_rows[1] + a.z * now_rows[2] + now_rows[3];
  last = b.x * last_rows[0] + b.y * last_rows[1] + b.z * last_rows[2] + last_rows[3];
  position = float4(now.xy + jitter.xy * now.w, now.zw);
})";
constexpr const char* TRUTH_PIXEL = R"(
cbuffer Truth : register(b0) { float4 now_rows[4]; float4 last_rows[4]; float4 to_now; float4 to_last; float4 jitter; float4 screen; }
float4 main(float4 now : NOW, float4 last : LAST) : SV_Target {
  return float4((last.xy / last.w - now.xy / now.w) * screen.xy * float2(0.5, -0.5), screen.z, 1);
})";
struct TruthConstants {
  std::array<Row, 4> now_rows;
  std::array<Row, 4> last_rows;
  Row to_now;
  Row to_last;
  Row jitter;
  Row screen;
};
constexpr const char* BASE_PASS_PIXEL = R"(
struct Targets { float4 colour[4] : SV_Target0; };
Targets main() { Targets targets; [unroll] for (uint index = 0; index < 4; ++index) targets.colour[index] = 0.5; return targets; })";

struct PrepareConstants {
  std::array<Row, 4> clip_to_previous = {Row{1.f, 0.f, 0.f, 0.f}, Row{0.f, 1.f, 0.f, 0.f}, Row{0.f, 0.f, 1.f, 0.f}, Row{0.25f, 0.f, 0.f, 1.f}};
  Size extent = {};
  std::array<float, 2> jitter = {};
  std::array<uint32_t, 4> switches = {};
};

// What a draw may not change.
struct Bound {
  std::array<ComPtr<ID3D11RenderTargetView>, 6> targets;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil = 0;
  bool operator==(const Bound&) const = default;
};

class Stage {
 public:
  explicit Stage(const Game& game) : game_(game) {
    list_.owner = &device_;
    device_.native = warp::Device(&list_.native);
    warp::Check(list_.native.As(&context_));
    const std::array<std::array<float, 4>, 4> corners = {{{-150.f, -100.f, 0.f, 1.f}, {150.f, -100.f, 0.f, 1.f}, {-150.f, 100.f, 0.f, 1.f}, {150.f, 100.f, 0.f, 1.f}}};
    corners_ = Buffer(corners, D3D11_BIND_VERTEX_BUFFER);
    constexpr std::array<uint16_t, 6> ORDER = {0, 1, 2, 2, 1, 3};
    order_ = Buffer(ORDER, D3D11_BIND_INDEX_BUFFER);
    for (const bool wind : {false, true}) {
      Code& code = leaf_code_[wind ? 1 : 0];
      const auto compiled = Compile(LeafText(game, wind), "vs_5_0");
      const auto* bytes = static_cast<const uint8_t*>(compiled->GetBufferPointer());
      code.assign(bytes, bytes + compiled->GetBufferSize());
      warp::Check(Native()->CreateVertexShader(code.data(), code.size(), nullptr, leaf_[wind ? 1 : 0].GetAddressOf()));
    }
    const D3D11_INPUT_ELEMENT_DESC element = {.SemanticName = "ATTRIBUTE", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    warp::Check(Native()->CreateInputLayout(&element, 1, leaf_code_[0].data(), leaf_code_[0].size(), layout_.GetAddressOf()));
    const auto truth = Compile(TRUTH_VERTEX, "vs_5_0");
    warp::Check(Native()->CreateVertexShader(truth->GetBufferPointer(), truth->GetBufferSize(), nullptr, truth_vertex_.GetAddressOf()));
    truth_pixel_ = Pixel(TRUTH_PIXEL);
    base_pass_pixel_ = Pixel(BASE_PASS_PIXEL);
    warp::Check(Native()->CreateComputeShader(game.prepare.data(), game.prepare.size(), nullptr, prepare_.GetAddressOf()));
    const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    warp::Check(Native()->CreateRasterizerState(&rasterizer, rasterizer_.GetAddressOf()));
    const D3D11_DEPTH_STENCIL_DESC depth = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_GREATER_EQUAL, .StencilEnable = TRUE,
                                            .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF,
                                            .FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS},
                                            .BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS}};
    warp::Check(Native()->CreateDepthStencilState(&depth, depth_state_.GetAddressOf()));
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_BLEND_FACTOR, .DestBlend = D3D11_BLEND_INV_BLEND_FACTOR, .BlendOp = D3D11_BLEND_OP_ADD,
                             .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
    warp::Check(Native()->CreateBlendState(&blend, blend_.GetAddressOf()));
    SetSize(SCREEN);
  }

  [[nodiscard]] ID3D11Device* Native() const { return device_.native.Get(); }
  [[nodiscard]] ID3D11DeviceContext1* Context() const { return context_.Get(); }
  [[nodiscard]] mock::Device* Device() { return &device_; }
  [[nodiscard]] const ID3D11Resource* Depth() const { return depth_.texture.Get(); }

  ComPtr<ID3DBlob> Compile(const std::string& text, const char* target) const { return warp::Compile(text, std::filesystem::path("leaf_motion.hlsl"), target); }

  ComPtr<ID3D11PixelShader> Pixel(const std::string& text) const {
    const auto code = Compile(text, "ps_5_0");
    ComPtr<ID3D11PixelShader> shader;
    warp::Check(Native()->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()));
    return shader;
  }

  ComPtr<ID3D11Buffer> Buffer(const auto& values, UINT bind) const {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(((values.size() * sizeof(values[0])) + 15) / 16 * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    std::vector<uint8_t> bytes(desc.ByteWidth);
    std::memcpy(bytes.data(), values.data(), values.size() * sizeof(values[0]));
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
    ComPtr<ID3D11Buffer> buffer;
    warp::Check(Native()->CreateBuffer(&desc, &data, buffer.GetAddressOf()));
    return buffer;
  }

  Picture Make(const Size& size, DXGI_FORMAT format) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS};
    Picture picture;
    warp::Check(Native()->CreateTexture2D(&desc, nullptr, picture.texture.GetAddressOf()));
    warp::Check(Native()->CreateShaderResourceView(picture.texture.Get(), nullptr, picture.srv.GetAddressOf()));
    warp::Check(Native()->CreateRenderTargetView(picture.texture.Get(), nullptr, picture.rtv.GetAddressOf()));
    warp::Check(Native()->CreateUnorderedAccessView(picture.texture.Get(), nullptr, picture.uav.GetAddressOf()));
    return picture;
  }

  Picture MakeDepth(const Size& size) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = game_.depth, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL};
    const D3D11_DEPTH_STENCIL_VIEW_DESC target = {.Format = game_.depth_target, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    const D3D11_SHADER_RESOURCE_VIEW_DESC read = {.Format = game_.depth_read, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    Picture picture;
    warp::Check(Native()->CreateTexture2D(&desc, nullptr, picture.texture.GetAddressOf()));
    warp::Check(Native()->CreateDepthStencilView(picture.texture.Get(), &target, picture.dsv.GetAddressOf()));
    warp::Check(Native()->CreateShaderResourceView(picture.texture.Get(), &read, picture.srv.GetAddressOf()));
    return picture;
  }

  template <typename Value>
  std::vector<Value> Read(ID3D11Texture2D* texture) const {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    warp::Check(Native()->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
    context_->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    warp::Check(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
    std::vector<Value> values(size_t{desc.Width} * desc.Height);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(values.data() + (size_t{y} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{desc.Width} * sizeof(Value));
    }
    context_->Unmap(staging.Get(), 0);
    return values;
  }

  void SetSize(const Size& size) {
    size_ = size;
    for (Picture& target : targets_) {
      target = Make(size, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    depth_ = MakeDepth(size);
    truth_ = Make(size, DXGI_FORMAT_R32G32B32A32_FLOAT);
    truth_depth_ = MakeDepth(size);
    velocity_ = Make(size, DXGI_FORMAT_R16G16_UNORM);
    colour_ = Make(size, DXGI_FORMAT_R16G16B16A16_FLOAT);
    depth_out_ = Make(size, DXGI_FORMAT_R32_FLOAT);
    motion_out_ = Make(size, DXGI_FORMAT_R32G32_FLOAT);
    colour_out_ = Make(size, DXGI_FORMAT_R16G16B16A16_FLOAT);
    side_ = Make({4, 4}, DXGI_FORMAT_R32_UINT);
  }

  // The game's shader made, as ReShade tells of it.
  void Create(std::span<const uint8_t> code) {
    reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::vertex_shader, .count = 1, .data = &desc};
    motion::internal::OnCreatePipeline(&device_, {}, 1, &subobject);
  }

  void CreateLeaves() {
    for (const Code& code : leaf_code_) {
      Create(code);
    }
  }

  [[nodiscard]] uint32_t LeafHash(bool wind) const { return renodx::utils::hash::ComputeCRC32(leaf_code_[wind ? 1 : 0].data(), leaf_code_[wind ? 1 : 0].size()); }

  struct Scene {
    Moment now;
    Moment last;
    std::array<float, 3> leaf = {0.f, 0.f, 600.f};
    bool wind = false;
    bool leaf_drawn = true;
    bool wall = true;                         // drawn later, in front of the leaf's left third
    std::optional<std::array<float, 3>> board;  // the leaf's plane, drawn later too, not by a moving shader
    UINT targets = 6;
    bool other_depth = false;
    bool hull = false;
    bool indexed = true;
  };

  // One frame of the game: its base pass with the add-on's callback around the leaf, and the truth beside it.
  void Draw(const Scene& scene) {
    game_.next_frames(1);
    context_->ClearState();
    constexpr Row ZERO = {};
    for (const Picture& target : targets_) {
      context_->ClearRenderTargetView(target.rtv.Get(), ZERO.data());
    }
    context_->ClearRenderTargetView(truth_.rtv.Get(), ZERO.data());
    context_->ClearRenderTargetView(velocity_.rtv.Get(), ZERO.data());
    const Picture& depth = (scene.other_depth ? truth_depth_ : depth_);
    context_->ClearDepthStencilView(depth_.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.f, 0);
    context_->ClearDepthStencilView(truth_depth_.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.f, 0);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size_[0]), .Height = static_cast<float>(size_[1]), .MaxDepth = 1.f};
    context_->RSSetViewports(1, &viewport);
    context_->RSSetState(rasterizer_.Get());
    context_->IASetInputLayout(layout_.Get());
    constexpr UINT STRIDE = sizeof(Row);
    constexpr UINT OFFSET = 0;
    context_->IASetVertexBuffers(0, 1, corners_.GetAddressOf(), &STRIDE, &OFFSET);
    context_->IASetIndexBuffer(order_.Get(), DXGI_FORMAT_R16_UINT, 0);
    constexpr Row FACTOR = {0.25f, 0.5f, 0.75f, 1.f};
    constexpr UINT STENCIL = 77;
    context_->OMSetBlendState(blend_.Get(), FACTOR.data(), 0xFFFFFFF7u);
    context_->OMSetDepthStencilState(depth_state_.Get(), STENCIL);
    std::array<ID3D11RenderTargetView*, 6> targets = {};
    for (UINT index = 0; index < scene.targets; ++index) {
      targets[index] = targets_[index].rtv.Get();
    }
    context_->OMSetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), depth.dsv.Get(), 6, 1, side_.uav.GetAddressOf(), nullptr);

    if (scene.leaf_drawn) {
      std::vector<Row> view(VIEW_ROWS);
      SetView(game_, scene.now, scene.last, &view);
      const std::array<Row, 4> object = {Row{1.f, 0.f, 0.f, 0.f}, Row{0.f, 1.f, 0.f, 0.f}, Row{0.f, 0.f, 1.f, 0.f}, Row{scene.leaf[0], scene.leaf[1], scene.leaf[2], 1.f}};
      std::vector<Row> wind(scene.now.wind.begin(), scene.now.wind.end());
      wind.insert(wind.end(), scene.last.wind.begin(), scene.last.wind.end());
      const std::array<ComPtr<ID3D11Buffer>, 3> buffers = {Buffer(view, D3D11_BIND_CONSTANT_BUFFER), Buffer(object, D3D11_BIND_CONSTANT_BUFFER), Buffer(wind, D3D11_BIND_CONSTANT_BUFFER)};
      for (UINT slot = 0; slot < buffers.size(); ++slot) {
        context_->VSSetConstantBuffers(slot + 1, 1, buffers[slot].GetAddressOf());
      }
      context_->VSSetShader(leaf_[scene.wind ? 1 : 0].Get(), nullptr, 0);
      context_->PSSetShader(base_pass_pixel_.Get(), nullptr, 0);
      if (scene.hull) {
        context_->HSSetShader(Hull(), nullptr, 0);
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
      } else {
        context_->IASetPrimitiveTopology(scene.indexed ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
      }
      const Bound before = Bindings();
      if (scene.indexed) {
        DrawWith(renodx::utils::command_action::DrawIndexedArguments{.index_count = 6, .instance_count = 1}, scene);
      } else {
        DrawWith(renodx::utils::command_action::DrawArguments{.vertex_count = 4, .instance_count = 1}, scene);
      }
      Expect(before == Bindings(), game_.name + ": the game's bindings are not back");
    }

    // What stands, by the truth's shader; the leaf's own truth first.
    context_->HSSetShader(nullptr, nullptr, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(truth_vertex_.Get(), nullptr, 0);
    const auto truth = [&](const std::array<float, 3>& place, const std::array<float, 3>& sway_now, const std::array<float, 3>& sway_last, float kind) {
      TruthConstants constants = {.now_rows = scene.now.camera.Rows(), .last_rows = scene.last.camera.Rows(), .jitter = {scene.now.jitter[0], scene.now.jitter[1], 0.f, 0.f},
                                  .screen = {static_cast<float>(size_[0]), static_cast<float>(size_[1]), kind, 0.f}};
      for (size_t axis = 0; axis < 3; ++axis) {
        constants.to_now[axis] = place[axis] + sway_now[axis] - scene.now.camera.place[axis];
        constants.to_last[axis] = place[axis] + sway_last[axis] - scene.last.camera.place[axis];
      }
      const auto buffer = Buffer(std::array{constants}, D3D11_BIND_CONSTANT_BUFFER);
      context_->VSSetConstantBuffers(0, 1, buffer.GetAddressOf());
      context_->PSSetConstantBuffers(0, 1, buffer.GetAddressOf());
      if (kind != 1.f) {
        context_->PSSetShader(base_pass_pixel_.Get(), nullptr, 0);
        context_->OMSetBlendState(blend_.Get(), FACTOR.data(), 0xFFFFFFFF);
        context_->OMSetRenderTargets(4, targets.data(), depth.dsv.Get());
        context_->DrawIndexed(6, 0, 0);
      }
      context_->PSSetShader(truth_pixel_.Get(), nullptr, 0);
      context_->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      context_->OMSetRenderTargets(1, truth_.rtv.GetAddressOf(), (scene.other_depth ? nullptr : truth_depth_.dsv.Get()));
      context_->DrawIndexed(6, 0, 0);
    };
    if (scene.leaf_drawn) {
      truth(scene.leaf, Sway(scene.now, scene.wind), Sway(scene.last, scene.wind), 1.f);
    }
    if (scene.wall) {
      truth({scene.leaf[0] - 130.f, 0.f, scene.leaf[2] / 2.f}, {}, {}, 2.f);
    }
    if (scene.board) {
      truth(*scene.board, {}, {}, 2.f);
    }
    context_->ClearState();
  }

  [[nodiscard]] ComPtr<ID3D11ShaderResourceView> Take(float time, bool reset = false) const {
    return motion::Take({.frame = game_.host->frame(), .time = time, .reset = reset, .depth = depth_.texture.Get()});
  }

  // The game's input shader; the motion in pixels it gives the upscaler.
  std::vector<std::array<float, 2>> Prepare(ID3D11ShaderResourceView* leaves, const Moment& now) const {
    PrepareConstants constants = {.extent = size_};
    constants.jitter = {now.jitter[0] * 0.5f * static_cast<float>(size_[0]), now.jitter[1] * -0.5f * static_cast<float>(size_[1])};
    const auto buffer = Buffer(std::array{constants}, D3D11_BIND_CONSTANT_BUFFER);
    std::array<ID3D11ShaderResourceView*, 7> inputs = {depth_.srv.Get(), velocity_.srv.Get(), colour_.srv.Get()};
    inputs[game_.leaf_slot] = leaves;
    const std::array<ID3D11UnorderedAccessView*, 3> outputs = {depth_out_.uav.Get(), motion_out_.uav.Get(), colour_out_.uav.Get()};
    context_->ClearState();
    context_->CSSetShader(prepare_.Get(), nullptr, 0);
    context_->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
    context_->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    context_->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
    context_->Dispatch((size_[0] + 7) / 8, (size_[1] + 7) / 8, 1);
    context_->ClearState();
    return Read<std::array<float, 2>>(motion_out_.texture.Get());
  }

  // The input shader with our picture against the truth and against itself without it. `velocity`: the game has one at the leaf's right half.
  void Check(const std::string& label, const Scene& scene, bool velocity = false) const {
    if (velocity) {
      constexpr Row WRITTEN = {0.55f, 0.45f, 0.f, 0.f};
      const D3D11_RECT right = {static_cast<LONG>(size_[0] / 2), 0, static_cast<LONG>(size_[0]), static_cast<LONG>(size_[1])};
      context_->ClearView(velocity_.rtv.Get(), WRITTEN.data(), &right, 1);
    }
    const auto leaves = Take(scene.now.time);
    Expect(leaves != nullptr, game_.name + ", " + label + ": no leaf motion");
    const auto with = Prepare(leaves.Get(), scene.now);
    const auto without = Prepare(nullptr, scene.now);
    const auto truth = Read<Row>(truth_.texture.Get());
    const size_t width = size_[0];
    size_t on_leaf = 0;
    size_t wrong = 0;
    size_t elsewhere = 0;
    size_t changed = 0;
    float worst = 0.f;
    float apart = 0.f;  // the camera's motion from the leaf's: what the feature is for
    for (size_t y = 1; y + 1 < size_[1]; ++y) {
      for (size_t x = 1; x + 1 < width; ++x) {
        const size_t at = (y * width) + x;
        bool inside = true;
        bool outside = true;
        for (size_t near_y = y - 1; near_y <= y + 1; ++near_y) {
          for (size_t near_x = x - 1; near_x <= x + 1; ++near_x) {
            const bool leaf = truth[(near_y * width) + near_x][2] == 1.f;
            inside = inside && leaf;
            outside = outside && !leaf;
          }
        }
        if (outside || (velocity && x >= width / 2)) {
          ++elsewhere;
          changed += (with[at] != without[at] ? 1 : 0);
        } else if (inside) {
          ++on_leaf;
          const float off = std::max(std::abs(with[at][0] - truth[at][0]), std::abs(with[at][1] - truth[at][1]));
          worst = std::max(worst, off);
          wrong += (off <= 0.05f ? 0 : 1);
          apart = std::max(apart, std::max(std::abs(without[at][0] - truth[at][0]), std::abs(without[at][1] - truth[at][1])));
        }
      }
    }
    const bool passed = on_leaf > 10000 && wrong == 0 && changed == 0 && elsewhere > 10000 && apart > 1.f;
    std::cout << (passed ? "PASS: " : "FAIL: ") << game_.name << ", " << label << ": " << on_leaf << " pixels of the leaf, " << wrong << " more than 0.05 off, the worst " << worst
              << " pixels; the camera's motion was up to " << apart << " off; of " << elsewhere << " others " << changed << " changed\n";
    Expect(passed, game_.name + ", " + label);
  }

  // Frames until the worker's shader is there and our picture is this frame's.
  bool DrawUntilThere(Scene scene, int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      Draw(scene);
      const bool there = motion::internal::state.frame == game_.host->frame();
      if (there) return true;
      Take(scene.now.time);
      context_->Flush();
      Sleep(5);
    }
    return false;
  }

 private:
  void DrawWith(const auto& arguments, const Scene& scene) {
    renodx::utils::command_action::CommandContext<std::remove_cvref_t<decltype(arguments)>> command = {
        .cmd_list = &list_,
        .arguments = arguments,
        .matched_shader_hash = LeafHash(scene.wind),
    };
    const auto result = motion::internal::OnMovingDraw(command);
    if (!scene.hull) {
      if constexpr (requires { arguments.index_count; }) {
        context_->DrawIndexed(arguments.index_count, 0, 0);
      } else {
        context_->Draw(arguments.vertex_count, 0);
      }
    }
    if (result.post_callback != nullptr) {
      result.post_callback(command, result.post_data);
    }
  }

  [[nodiscard]] Bound Bindings() const {
    Bound bound;
    std::array<ID3D11RenderTargetView*, 6> targets = {};
    context_->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), bound.depth.GetAddressOf(), 6, 1, bound.uav.GetAddressOf());
    for (size_t index = 0; index < targets.size(); ++index) {
      bound.targets[index].Attach(targets[index]);
    }
    context_->VSGetShader(bound.vertex_shader.GetAddressOf(), nullptr, nullptr);
    context_->PSGetShader(bound.pixel_shader.GetAddressOf(), nullptr, nullptr);
    context_->OMGetBlendState(bound.blend.GetAddressOf(), bound.blend_factor.data(), &bound.sample_mask);
    context_->OMGetDepthStencilState(bound.depth_state.GetAddressOf(), &bound.stencil);
    Expect(bound.uav == side_.uav, game_.name + ": the game's unordered view is gone");
    return bound;
  }

  ID3D11HullShader* Hull() {
    if (!hull_) {
      const auto code = Compile(R"(
struct Point { float4 position : SV_Position; };
struct Factors { float edges[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };
Factors Constant() { Factors factors; factors.edges[0] = factors.edges[1] = factors.edges[2] = factors.inside = 1; return factors; }
[domain("tri")][partitioning("integer")][outputtopology("triangle_cw")][outputcontrolpoints(3)][patchconstantfunc("Constant")]
Point main(InputPatch<Point, 3> patch, uint id : SV_OutputControlPointID) { return patch[id]; })",
                                "hs_5_0");
      warp::Check(Native()->CreateHullShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, hull_.GetAddressOf()));
    }
    return hull_.Get();
  }

  const Game& game_;
  mock::Device device_;
  mock::CommandList list_;
  ComPtr<ID3D11DeviceContext1> context_;
  Size size_ = {};
  std::array<Code, 2> leaf_code_;  // the time's, SpeedTree's
  std::array<ComPtr<ID3D11VertexShader>, 2> leaf_;
  ComPtr<ID3D11VertexShader> truth_vertex_;
  ComPtr<ID3D11PixelShader> truth_pixel_;
  ComPtr<ID3D11PixelShader> base_pass_pixel_;
  ComPtr<ID3D11ComputeShader> prepare_;
  ComPtr<ID3D11HullShader> hull_;
  ComPtr<ID3D11InputLayout> layout_;
  ComPtr<ID3D11Buffer> corners_;
  ComPtr<ID3D11Buffer> order_;
  ComPtr<ID3D11RasterizerState> rasterizer_;
  ComPtr<ID3D11DepthStencilState> depth_state_;
  ComPtr<ID3D11BlendState> blend_;
  std::array<Picture, 6> targets_;
  Picture depth_, truth_, truth_depth_, velocity_, colour_, depth_out_, motion_out_, colour_out_, side_;
};

inline void OwnLeaf(const Game& game, Stage* stage) {
  const auto pass = [&](bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << game.name << ", " << label << '\n';
    Expect(condition, game.name + ", " + label);
  };
  const auto jitter = [](float x, float y) { return std::array{x * 2.f / static_cast<float>(SCREEN[0]), y * -2.f / static_cast<float>(SCREEN[1])}; };
  constexpr float STEP = 0.0167f;
  Stage::Scene scene;
  // Which moment a frame shows: the camera walks and turns, ten steps there and ten back, so that the leaf stays in the picture; the time goes on.
  const auto at = [&](int step) {
    const auto walked = static_cast<float>(10 - std::abs((step % 20) - 10));
    Moment moment = {.camera = {.place = {5.f * walked, 2.f * walked, -3.f * walked}, .yaw = 0.01f * walked},
                     .jitter = (step % 2 == 0 ? jitter(0.375f, -0.25f) : jitter(-0.4375f, 0.3125f)),
                     .time = 3.f + (STEP * static_cast<float>(step))};
    Random random(static_cast<uint32_t>(step) + 77u);
    for (Row& row : moment.wind) {
      for (float& value : row) {
        value = random.Next(0.5f, 4.f);
      }
    }
    return moment;
  };
  stage->CreateLeaves();
  pass(motion::internal::state.shaders.size() == 2, "both leaves are known as moving");
  // A program that ends in two places can't be run twice in a row.
  const auto two_ends = stage->Compile(R"(
cbuffer View : register(b1) { float4 view[133]; }
void main(float4 local : ATTRIBUTE0, out float4 position : SV_Position) {
  position = local.x * view[0] + local.y * view[1] + local.z * view[2] + view[3];
  [branch] if (view[132].z > 1) return;
  position.xy += sin(position.yx * view[132].z);
})",
                                       "vs_5_0");
  pass(dxbc::AddLastPlace({static_cast<const uint8_t*>(two_ends->GetBufferPointer()), two_ends->GetBufferSize()},
                          {.view_slot = 1, .view_rows = game.host->view_rows, .jitter_row = game.host->jitter_row})
           .empty(),
       "a shader with two ends is refused");
  scene.now = at(1);
  scene.last = at(0);
  stage->Draw(scene);
  pass(stage->Take(scene.now.time) == nullptr, "the first frame: no motion yet");
  pass(stage->DrawUntilThere(scene, 400), "the second draw is made");
  // DrawUntilThere's Take saw this time already: the world stands.
  pass(stage->Take(scene.now.time) == nullptr, "the world stands still: the camera's motion");
  scene.now = at(2);
  scene.last = at(1);
  stage->Draw(scene);
  stage->Check("the time moves it, a wall drawn later", scene);
  scene.now = at(3);
  scene.last = at(2);
  scene.indexed = false;
  stage->Draw(scene);
  stage->Check("the game's velocity over its right half, drawn without an index buffer", scene, true);
  // A pause: the View says that last frame was a step ago, the camera goes on.
  Moment paused = at(3);
  paused.camera = at(4).camera;
  scene.now = paused;
  scene.last = at(3);
  scene.last.time -= STEP;
  stage->Draw(scene);
  pass(stage->Take(scene.now.time) == nullptr, "paused, the camera moving: the camera's motion");
  scene.now = at(4);
  stage->Draw(scene);
  pass(stage->Take(scene.now.time, true) == nullptr, "no history: the camera's motion");

  // What lies where a leaf was a frame before, at its depth, is no leaf.
  scene = {.wall = false};
  scene.now = at(5);
  scene.now.camera = {};
  scene.last = scene.now;
  scene.last.time -= STEP;
  stage->Draw(scene);
  stage->Take(scene.now.time);
  scene.board = scene.leaf;
  scene.leaf = {450.f, 0.f, 600.f};
  scene.now.time += STEP;
  scene.last.time += STEP;
  stage->Draw(scene);
  stage->Check("a board where the leaf was last frame, at the same depth", scene);
  scene.board.reset();

  const auto not_drawn = [&](const std::string& label, auto change) {
    Stage::Scene other = scene;
    change(&other);
    stage->Draw(other);
    pass(motion::internal::state.frame != game.host->frame(), label);
    stage->Take(0.f);
  };
  not_drawn("a hull shader: the game's draw alone", [](Stage::Scene* other) { other->hull = true; });
  not_drawn("three targets: the game's draw alone", [](Stage::Scene* other) { other->targets = 3; });
  not_drawn("another depth than the upscaler's: the game's draw alone", [](Stage::Scene* other) { other->other_depth = true; });

  stage->SetSize({2560, 1440});
  scene.wall = true;
  scene.leaf = {0.f, 0.f, 600.f};
  scene.now = at(6);
  scene.last = at(5);
  stage->Draw(scene);
  stage->Take(at(5).time);
  stage->Draw(scene);
  stage->Check("a smaller picture", scene);
  stage->SetSize(SCREEN);
  stage->Take(0.f);

  // SpeedTree: another buffer behind this frame's rows than the frame before's, then the right one.
  scene.wind = true;
  int step = 10;
  const auto next = [&](bool right) {
    ++step;
    scene.now = at(step);
    scene.last = at(right ? step - 1 : step);
    if (!right) {
      scene.last.camera = at(step - 1).camera;
    }
    stage->Draw(scene);
    stage->Context()->Flush();
    Sleep(5);
    return motion::internal::state.frame == game.host->frame();
  };
  bool drawn = false;
  for (int frame = 0; frame < 60; ++frame) {
    drawn = next(false) || drawn;
    stage->Take(scene.now.time);
  }
  pass(!drawn && motion::internal::state.wind.logged && !motion::internal::state.wind.passed, "SpeedTree without last frame's rows: its leaves stay with the camera's motion");
  game.next_frames(700);
  for (int frame = 0; frame < 60 && !drawn; ++frame) {
    drawn = next(true);
    if (!drawn) {
      stage->Take(scene.now.time);
    }
  }
  pass(drawn, "SpeedTree with last frame's rows is drawn");
  stage->Check("SpeedTree's wind moves it", scene);

  game.set_active(false);
  next(true);
  pass(motion::internal::state.frame != game.host->frame(), "no upscaler: the game's draw alone");
  motion::OnPresent();
  pass(motion::internal::state.texture == nullptr, "no upscaler: the picture is given back");
  game.set_active(true);
}

inline std::vector<std::string> Words(const std::filesystem::path& file) {
  std::ifstream input(file);
  Expect(input.good(), "cannot open " + file.string());
  std::vector<std::string> words;
  for (std::string word; input >> word;) {
    words.push_back(word);
  }
  return words;
}

// The games' own shaders on numbers made up here, the same for every shader: what stands in a row of any buffer, but the View's, depends on the row
// alone, so that two shaders that keep the object's rows in other slots read the same.
class Shipped {
 public:
  Shipped(const Game& game, Stage* stage, std::filesystem::path folder) : game_(game), stage_(*stage), folder_(std::move(folder)) {
    Random random(1224);
    const auto fill = [&](size_t rows, float low, float high) {
      std::vector<Row> values(rows);
      for (Row& row : values) {
        for (float& value : row) {
          value = random.Next(low, high);
        }
      }
      return values;
    };
    rows_ = fill(4096, 0.1f, 1.f);
    // An object turned and moved: with one that is not, every order of rounding gives the same place, and the depth rows could not differ.
    rows_[0] = {0.8f, 0.6f, 0.f, 0.f};
    rows_[1] = {-0.6f, 0.8f, 0.f, 0.f};
    rows_[2] = {0.f, 0.f, 1.f, 0.f};
    rows_[3] = {7.f, -3.f, 11.f, 1.f};
    // Expeditions keeps the object's last rows behind this frame's.
    std::copy_n(rows_.begin(), 4, rows_.begin() + 10);
    // b0 where it is not the View: a mesh's own numbers. Foliage: its scale 1, no fade between its levels, its first instance and vertex 0; cloth:
    // no share of the simulated place, no offset; splines: an up vector and axes.
    first_rows_ = rows_;
    first_rows_[2][0] = 0.f;
    first_rows_[5][3] = first_rows_[6][3] = 0.f;
    first_rows_[7] = {0.f, 0.f, 0.5f, 1.f};
    first_rows_[8][0] = first_rows_[8][1] = 0.f;
    first_rows_[10] = {0.5f, 0.f, 0.f, 0.f};
    first_rows_[11] = {0.f, 1.f, 1.f, 0.f};
    first_rows_[12] = first_rows_[13] = {0.f, 0.f, 1.f, 1.f};
    first_rows_[14] = {0.f, 0.01f, 1.f, 1.f};
    first_rows_[16] = {0.f, 1.f, 1.f, 0.f};
    // Where the View is b0: an instanced mesh's flag that its last places are in the instances' buffer; a geometry cache's last places: no way.
    own_rows_ = rows_;
    own_rows_[1][2] = 1.f;
    own_rows_[2] = {};
    own_rows_[3] = {0.f, 0.f, 0.f, 1.f};
    view_ = fill(VIEW_ROWS, 0.1f, 1.f);
    for (size_t row = dxbc::WIND_LAST_ROWS; row < 2 * size_t{dxbc::WIND_LAST_ROWS}; ++row) {
      wind_.push_back(rows_[row - dxbc::WIND_LAST_ROWS]);
    }
    wind_.insert(wind_.begin(), rows_.begin(), rows_.begin() + dxbc::WIND_LAST_ROWS);
    wind_buffer_ = stage_.Buffer(wind_, D3D11_BIND_CONSTANT_BUFFER);

    // Simulated cloth reads by 16-bit numbers, three rows each. The first instance's rows are its place, as in the attributes 8 to 10.
    auto resource_values = fill(200000, 0.05f, 1.f);
    constexpr std::array<Row, 3> INSTANCE = {Row{1.f, 0.2f, 0.1f, 3.f}, Row{0.1f, 1.f, 0.2f, 2.f}, Row{0.2f, 0.1f, 1.f, 1.f}};
    std::ranges::copy(INSTANCE, resource_values.begin());

    // A grid of quads; every attribute but the place at random, as floats and as small whole numbers.
    for (uint32_t y = 0; y < GRID; ++y) {
      for (uint32_t x = 0; x < GRID; ++x) {
        const auto corner = [&](uint32_t right, uint32_t up) { return ((y + up) * (GRID + 1)) + x + right; };
        for (const uint32_t index : {corner(0, 0), corner(1, 0), corner(0, 1), corner(0, 1), corner(1, 0), corner(1, 1)}) {
          order_.push_back(index);
        }
      }
    }
    for (uint32_t y = 0; y <= GRID; ++y) {
      for (uint32_t x = 0; x <= GRID; ++x) {
        Vertex vertex;
        for (Row& row : vertex.floats) {
          for (float& value : row) {
            value = random.Next(0.05f, 1.f);
          }
        }
        for (auto& row : vertex.integers) {
          for (uint32_t& value : row) {
            value = static_cast<uint32_t>(random.Next(0.f, 4.f));
          }
        }
        std::ranges::copy(INSTANCE, vertex.floats.begin() + 8);
        vertex.floats[0] = {(static_cast<float>(x) / GRID * 300.f) - 150.f, (static_cast<float>(y) / GRID * 200.f) - 100.f, random.Next(-5.f, 5.f), 1.f};
        vertices_.push_back(vertex);
      }
    }
    vertex_buffer_ = stage_.Buffer(vertices_, D3D11_BIND_VERTEX_BUFFER);
    index_buffer_ = stage_.Buffer(order_, D3D11_BIND_INDEX_BUFFER);
    // Expeditions' objects: 35 rows each, 0 to 3 this frame's place, 10 to 13 last frame's (vs 007E4C59).
    constexpr size_t OBJECT_ROWS = 35;
    std::vector<Row> objects(resource_values.begin(), resource_values.begin() + 4096);
    for (size_t first = 0; first + OBJECT_ROWS <= objects.size(); first += OBJECT_ROWS) {
      std::copy_n(rows_.begin(), 4, objects.begin() + static_cast<std::ptrdiff_t>(first));
      std::copy_n(rows_.begin(), 4, objects.begin() + static_cast<std::ptrdiff_t>(first + 10));
    }
    for (const DXGI_FORMAT format : {DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32B32A32_SINT}) {
      const auto buffer = stage_.Buffer(resource_values, D3D11_BIND_SHADER_RESOURCE);
      const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.NumElements = static_cast<UINT>(resource_values.size())}};
      warp::Check(stage_.Native()->CreateShaderResourceView(buffer.Get(), &desc, buffers_.emplace_back().GetAddressOf()));
    }
    const D3D11_BUFFER_DESC structured = {.ByteWidth = static_cast<UINT>(objects.size() * sizeof(Row)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                                          .StructureByteStride = 16};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = objects.data()};
    ComPtr<ID3D11Buffer> buffer;
    warp::Check(stage_.Native()->CreateBuffer(&structured, &data, buffer.GetAddressOf()));
    warp::Check(stage_.Native()->CreateShaderResourceView(buffer.Get(), nullptr, structured_.GetAddressOf()));
    const D3D11_TEXTURE2D_DESC picture = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                          .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA texels = {.pSysMem = resource_values.data(), .SysMemPitch = 64 * 16};
    ComPtr<ID3D11Texture2D> texture;
    warp::Check(stage_.Native()->CreateTexture2D(&picture, &texels, texture.GetAddressOf()));
    warp::Check(stage_.Native()->CreateShaderResourceView(texture.Get(), nullptr, texture_.GetAddressOf()));
    // Without one Direct3D clamps, and a wind texture read at the time times its speed would be one edge texel for ever.
    const D3D11_SAMPLER_DESC wraps = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                      .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    warp::Check(stage_.Native()->CreateSamplerState(&wraps, sampler_.GetAddressOf()));
    material_rows_ = fill(4096, 0.1f, 1.f);
  }

  // Every shipped vertex shader through the add-on's own choice.
  void MovingBase(const std::vector<std::string>& listed) {
    const std::set<std::string> known(listed.begin(), listed.end());
    auto& shaders = motion::internal::state.shaders;
    shaders.clear();
    size_t files = 0;
    std::vector<Code> kept;
    for (const auto& entry : std::filesystem::directory_iterator(folder_)) {
      if (!entry.path().filename().string().ends_with(".vs_5_0.cso")) continue;
      ++files;
      kept.push_back(ReadFile(entry.path()));
      stage_.Create(kept.back());
    }
    size_t missing = 0;
    size_t more = 0;
    size_t refused = 0;
    std::string names;
    std::set<std::string> found;
    for (const auto& [hash, moving] : shaders) {
      const std::string name = Name(hash);
      found.insert(name);
      if (!known.contains(name)) {
        ++more;
        names += " +" + name;
      }
      const auto patched = dxbc::AddLastPlace(moving.code, Place(moving.view_slot, moving.wind_slot));
      ComPtr<ID3D11VertexShader> made;
      if (patched.empty() || FAILED(stage_.Native()->CreateVertexShader(patched.data(), patched.size(), nullptr, made.GetAddressOf()))) {
        ++refused;
        names += " refused " + name;
      }
    }
    for (const std::string& name : known) {
      if (!found.contains(name)) {
        ++missing;
        names += " -" + name;
      }
    }
    const bool passed = missing == 0 && more == 0 && refused == 0;
    std::cout << (passed ? "PASS: " : "FAIL: ") << game_.name << ", the base pass's moving shaders: " << files << " vertex shaders read, " << shaders.size() << " found, " << known.size()
              << " listed, " << missing << " missing, " << more << " more, " << refused << " refused" << names.substr(0, 400) << '\n';
    failed_ = failed_ || !passed;
  }

  // Epic's own velocity shaders against the patch of the same shaders. `mixed`: those whose own last place mixes both frames' rows.
  void Velocity(const std::vector<std::string>& listed, const std::vector<std::string>& mixed) {
    // Whether the program adds the View's `row` somewhere.
    const auto adds_row = [](const Code& code, uint32_t view_slot, uint32_t row) {
      const dxbc::Program program = dxbc::Read(code);
      size_t length = 0;
      for (size_t at = 2; at < program.tokens.size(); at += length) {
        length = dxbc::Length(program.tokens, at);
        if (length == 0) return false;
        const uint32_t opcode = program.tokens[at] & 0x7FF;
        if (opcode == dxbc::OP_CUSTOMDATA || opcode == dxbc::OP_DCL_CONSTANT_BUFFER) continue;
        for (size_t next = dxbc::internal::FirstOperand(program.tokens, at); next < at + length;) {
          dxbc::Operand operand;
          const size_t operand_length = dxbc::ParseOperand(program.tokens, next, at + length, &operand);
          if (operand_length == 0) break;
          next += operand_length;
          if (operand.type == twattila::unreal_meshes::internal::OPERAND_CONSTANT_BUFFER && operand.index[0] == view_slot && operand.index[1] == row
              && !operand.negated && !operand.relative) return true;
        }
      }
      return false;
    };
    constexpr float LIMIT = 1e-4f;
    constexpr uint32_t REFACTORING_ALLOWED = 1u << 11;
    size_t particles = 0;
    size_t tessellated = 0;
    size_t same = 0;
    size_t still = 0;
    size_t mixes = 0;
    float worst = 0.f;
    std::map<std::string, std::vector<std::string>> others;
    for (const std::string& name : listed) {
      Code code = Load(name);
      // Every operation as written, in the patched program too. With the flag the driver may fuse a product and a sum in one of two programs and not in
      // the other (D3D11.3 functional spec 22.3.2), and a material that takes the fraction of a large number then gives another place.
      dxbc::Program program = dxbc::Read(code);
      for (size_t at = 2; at < program.tokens.size(); at += dxbc::Length(program.tokens, at)) {
        if ((program.tokens[at] & 0x7FF) != dxbc::OP_DCL_GLOBAL_FLAGS) continue;
        program.tokens[at] &= ~REFACTORING_ALLOWED;
        break;
      }
      code = dxbc::Write(code, program);
      const auto layout = twattila::unreal_meshes::Read(code, game_.host->time_row);
      if (layout.view_slot == twattila::unreal_meshes::NO_SLOT) {
        others["no View"].push_back(name);
        continue;
      }
      const auto patched = dxbc::AddLastPlace(code, Place(layout.view_slot, layout.wind_slot == twattila::unreal_meshes::NO_SLOT ? std::nullopt : std::optional<uint32_t>(layout.wind_slot)));
      if (patched.empty()) {
        others["refused"].push_back(name);
        continue;
      }
      const Streamed epics = MakeStreamed(code, "TEXCOORD", {6, 7});
      if (!epics.output) {
        others["tessellated, no TEXCOORD6 and 7"].push_back(name);
        ++tessellated;
        continue;
      }
      // Unreal's particles (cards, beams, trails) add this frame's PreViewTranslation for their last place too.
      const bool particle = !adds_row(code, layout.view_slot, game_.host->view_rows[4].last);
      particles += (particle ? 1 : 0);
      // An object that stands has the same rows twice; where a shader keeps the last ones, and which flag says that it has them, its own answer
      // tells: with last frame's View the same as this frame's, its two places are one.
      std::string answer = "its two places differ on a still picture";
      for (uint32_t variant = 0; variant < VARIANTS && answer.starts_with("its two"); ++variant) {
        const auto standing = Stream(epics, code, layout, Frames::STILL, variant);
        size_t finite = 0;
        if (Apart(standing, standing, true, &finite) > LIMIT) continue;
        if (finite < POINTS / 2) {
          answer = "no finite places";
          break;
        }
        const auto moved = Stream(epics, code, layout, Frames::MOVED, variant);
        const auto before = Stream(epics, code, layout, Frames::BEFORE, variant);
        std::vector<Places> truth(POINTS);
        for (size_t point = 0; point < POINTS; ++point) {
          truth[point] = {moved[point][0], before[point][0]};
        }
        size_t whole = 0;
        still += (Apart(truth, truth, true, &whole) < 1e-3f ? 1 : 0);
        const float off = Apart(truth, Stream(MakeStreamed(patched, "MOTION", {0, 1}), code, layout, Frames::MOVED, variant), false, &finite);
        if (off > LIMIT || finite != whole || whole < POINTS / 2) {
          answer = "another place than the game's own shader on last frame's View";
          break;
        }
        worst = std::max(worst, off);
        const bool epics_apart = Apart(truth, moved, false, &finite) > LIMIT;
        if (finite != whole) {
          answer = "Epic's own last place is not finite";
          break;
        }
        if (particle && !epics_apart) {
          answer = "a particle whose own last place is the truth";
          break;
        }
        if (!particle && epics_apart) {
          if (std::ranges::find(mixed, name) == mixed.end()) {
            answer = "Epic's own last place is another, and it is not in the list of mixed ones";
            break;
          }
          ++mixes;
        }
        ++same;
        answer.clear();
      }
      if (!answer.empty()) others[answer].push_back(name);
    }
    for (const auto& [reason, names] : others) {
      std::cout << "  " << game_.name << ", velocity shaders, " << reason << ": " << names.size();
      for (const std::string& name : std::span(names).first(std::min<size_t>(names.size(), 12))) {
        std::cout << ' ' << name;
      }
      std::cout << '\n';
    }
    const size_t asked = listed.size() - tessellated;
    const bool passed = same == asked && still == 0 && particles == game_.particles && tessellated == game_.tessellated;
    std::cout << (passed ? "PASS: " : "FAIL: ") << game_.name << ", Epic's velocity shaders: " << same << " of " << asked << " give the patch's two places, the worst " << worst << " apart; "
              << still << " without any way between the two; Epic's own last place is another in " << mixes << " of the " << mixed.size() << " mixed ones; of all " << listed.size() << ", " << particles
              << " are particles (" << game_.particles << " counted), " << tessellated << " tessellated (" << game_.tessellated << ")\n";
    failed_ = failed_ || !passed;
  }

  // The second draw at the pre-pass's depth. `pairs`: a base pass shader, then a shader that may have laid its depth ("itself": the base pass).
  void Depth(const std::vector<std::string>& pairs, const std::vector<std::string>& moving) {
    std::map<std::string, std::pair<double, std::string>> best;
    std::vector<std::string> unseen;
    const auto draw = [&](const std::string& base, const std::string& before) {
      size_t pixels = 0;
      const double share = Stamped(Load(base), Load(before == "itself" ? base : before), &pixels);
      if (pixels < 1000) return -1.;
      return share;
    };
    for (size_t index = 0; index + 1 < pairs.size(); index += 2) {
      auto& [share, before] = best.try_emplace(pairs[index], -1., "none").first->second;
      const double now = draw(pairs[index], pairs[index + 1]);
      if (now > share) {
        share = now;
        before = pairs[index + 1];
      }
    }
    size_t below = 0;
    size_t seen = 0;
    double least = 1.;
    for (const auto& [base, answer] : best) {
      std::cout << "  " << game_.name << ", " << base << " after " << answer.second << ": " << answer.first * 100. << " % stamped\n";
      if (answer.first < 0.) continue;
      ++seen;
      below += (answer.first < 0.999 ? 1 : 0);
      least = std::min(least, answer.first);
    }
    const bool passed = below == 0 && seen * 4 >= best.size() * 3;
    std::cout << (passed ? "PASS: " : "FAIL: ") << game_.name << ", the depth of the game's pre-pass: " << seen << " of " << best.size() << " drawn shaders in the picture, " << below
              << " below 99.9 %, the least " << least * 100. << " %\n";
    failed_ = failed_ || !passed;
    // Those the pre-pass leaves out lay their depth themselves: one in eight of all.
    below = seen = 0;
    least = 1.;
    size_t tried = 0;
    std::string names;
    for (size_t index = 0; index < moving.size(); index += 8) {
      ++tried;
      const double share = draw(moving[index], "itself");
      if (share < 0.) continue;
      ++seen;
      least = std::min(least, share);
      if (share < 0.999) {
        ++below;
        names += ' ' + moving[index];
      }
    }
    const bool own = below == 0 && seen * 2 >= tried;
    std::cout << (own ? "PASS: " : "FAIL: ") << game_.name << ", the depth of the base pass itself: " << seen << " of " << tried << " in the picture, " << below << " below 99.9 %, the least "
              << least * 100. << " %" << names.substr(0, 300) << '\n';
    failed_ = failed_ || !own;
  }

  [[nodiscard]] bool Failed() const { return failed_; }

 private:
  static constexpr uint32_t GRID = 40;
  static constexpr uint32_t ATTRIBUTES = 17;
  static constexpr size_t POINTS = 64;
  static constexpr uint32_t VARIANTS = 3;  // Stream
  struct Vertex {
    std::array<Row, ATTRIBUTES> floats;
    std::array<std::array<uint32_t, 4>, ATTRIBUTES> integers;
  };
  using Places = std::array<Row, 2>;
  // The View's two frames: this one and last one, or one of them in both places.
  enum class Frames : uint8_t { STILL, MOVED, BEFORE };
  // A vertex shader whose two places are streamed out.
  struct Streamed {
    ComPtr<ID3D11VertexShader> vertex_shader;
    ComPtr<ID3D11GeometryShader> output;
  };

  static std::string Name(uint32_t hash) { return std::format("{:08X}", hash); }

  static Code ReadFile(const std::filesystem::path& path) {
    const std::string bytes = warp::Read(path);
    return {bytes.begin(), bytes.end()};
  }
  Code Load(const std::string& name) const { return ReadFile(folder_ / ("0x" + name + ".vs_5_0.cso")); }

  [[nodiscard]] dxbc::LastPlace Place(uint32_t view_slot, std::optional<uint32_t> wind_slot) const {
    return {.view_slot = view_slot, .view_rows = game_.host->view_rows, .jitter_row = game_.host->jitter_row, .wind_slot = wind_slot};
  }

  ComPtr<ID3D11InputLayout> Layout(const Code& code) const {
    const dxbc::Program program = dxbc::Read(code);
    std::vector<dxbc::internal::Element> inputs;
    Expect(dxbc::internal::ReadElements(code, program, dxbc::internal::FindChunk(code, program, "ISGN"), &inputs), "no inputs");
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    for (const auto& input : inputs) {
      if (input.system_value != 0 || input.name.starts_with("SV_")) continue;
      Expect(input.name == "ATTRIBUTE" && input.index < ATTRIBUTES, "another input: " + input.name);
      constexpr uint32_t UINT32 = 1;
      constexpr uint32_t SINT32 = 2;
      const bool whole = input.component_type == UINT32 || input.component_type == SINT32;
      elements.push_back({.SemanticName = "ATTRIBUTE",
                          .SemanticIndex = input.index,
                          .Format = (input.component_type == UINT32   ? DXGI_FORMAT_R32G32B32A32_UINT
                                     : input.component_type == SINT32 ? DXGI_FORMAT_R32G32B32A32_SINT
                                                                      : DXGI_FORMAT_R32G32B32A32_FLOAT),
                          .AlignedByteOffset = static_cast<UINT>(((whole ? ATTRIBUTES : 0u) + input.index) * sizeof(Row))});
    }
    ComPtr<ID3D11InputLayout> layout;
    if (!elements.empty()) {
      warp::Check(stage_.Native()->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), layout.GetAddressOf()));
    }
    return layout;
  }

  // Everything a vertex shader of the game reads.
  void Bind(const Code& code, const twattila::unreal_meshes::Layout& layout, ID3D11Buffer* view, const std::vector<Row>& first) const {
    auto* context = stage_.Context();
    const auto rows = stage_.Buffer(rows_, D3D11_BIND_CONSTANT_BUFFER);
    const auto first_rows = stage_.Buffer(first, D3D11_BIND_CONSTANT_BUFFER);
    const auto own_rows = stage_.Buffer(own_rows_, D3D11_BIND_CONSTANT_BUFFER);
    const auto material_rows = stage_.Buffer(material_rows_, D3D11_BIND_CONSTANT_BUFFER);
    const auto input_layout = Layout(code);
    context->IASetInputLayout(input_layout.Get());
    constexpr UINT STRIDE = sizeof(Vertex);
    constexpr UINT OFFSET = 0;
    context->IASetVertexBuffers(0, 1, vertex_buffer_.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
    const std::vector<ID3D11SamplerState*> samplers(D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT, sampler_.Get());
    context->VSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    const dxbc::Program program = dxbc::Read(code);
    const auto& tokens = program.tokens;
    // Which buffer is which, by its length: the material's own comes last, a parameter collection's has three rows here, the instances' flag stands
    // in one of two rows (b1 or b2), a geometry cache's in one of four.
    std::array<uint32_t, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> declared = {};
    uint32_t last_slot = 0;
    for (size_t at = 2; at < tokens.size(); at += dxbc::Length(tokens, at)) {
      if ((tokens[at] & 0x7FF) != dxbc::OP_DCL_CONSTANT_BUFFER) continue;
      declared[tokens[at + 2]] = tokens[at + 3];
      last_slot = std::max(last_slot, tokens[at + 2]);
    }
    for (UINT slot = 0; slot < D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT; ++slot) {
      ID3D11Buffer* buffer = rows.Get();
      if (slot == layout.view_slot) {
        buffer = view;
      } else if (slot == layout.wind_slot) {
        buffer = wind_buffer_.Get();
      } else if (slot == 0) {
        buffer = first_rows.Get();
      } else if ((slot == last_slot && declared[slot] > 3) || declared[slot] == 3) {
        buffer = material_rows.Get();  // no zeros: materials divide by them
      } else if (layout.view_slot == 0 && (declared[slot] == 2 || (slot == 2 && declared[slot] == 4))) {
        buffer = own_rows.Get();
      }
      context->VSSetConstantBuffers(slot, 1, &buffer);
    }
    for (size_t at = 2; at < tokens.size(); at += dxbc::Length(tokens, at)) {
      const uint32_t opcode = tokens[at] & 0x7FF;
      ID3D11ShaderResourceView* resource = nullptr;
      if (opcode == dxbc::OP_DCL_RESOURCE) {
        constexpr uint32_t BUFFER = 1;
        constexpr uint32_t TEXTURE_2D = 3;
        constexpr uint32_t RETURNS_SINT = 3;
        constexpr uint32_t RETURNS_UINT = 4;
        const uint32_t dimension = (tokens[at] >> 11) & 0x1F;
        const uint32_t returned = tokens[at + 3] & 0xF;
        if (dimension == BUFFER) {
          resource = buffers_[returned == RETURNS_UINT ? 1 : (returned == RETURNS_SINT ? 2 : 0)].Get();
        } else if (dimension == TEXTURE_2D) {
          resource = texture_.Get();
        }
      } else if (opcode == twattila::unreal_meshes::internal::OP_DCL_RESOURCE_STRUCTURED) {
        resource = structured_.Get();
      } else {
        continue;
      }
      context->VSSetShaderResources(tokens[at + 2], 1, &resource);
    }
  }

  // No `output`: it has no such outputs.
  Streamed MakeStreamed(const Code& shader, const char* name, const std::array<UINT, 2>& indices) const {
    const std::array<D3D11_SO_DECLARATION_ENTRY, 3> entries = {{
        {.SemanticName = name, .SemanticIndex = indices[0], .ComponentCount = 4},
        {.SemanticName = name, .SemanticIndex = indices[1], .ComponentCount = 2},
        {.SemanticName = name, .SemanticIndex = indices[1], .StartComponent = 3, .ComponentCount = 1},
    }};
    constexpr UINT STRIDE = 7 * sizeof(float);
    Streamed made;
    if (FAILED(stage_.Native()->CreateGeometryShaderWithStreamOutput(shader.data(), shader.size(), entries.data(), static_cast<UINT>(entries.size()), &STRIDE, 1,
                                                                     D3D11_SO_NO_RASTERIZED_STREAM, nullptr, made.output.GetAddressOf()))) return {};
    warp::Check(stage_.Native()->CreateVertexShader(shader.data(), shader.size(), nullptr, made.vertex_shader.GetAddressOf()));
    return made;
  }

  // The two places a shader gives the first points. `game`: the game's shader it was made from. `variant`: Tales' velocity shaders have the object's
  // last rows in b0 from row 3 (0) or 4 (1), before the mesh's own; the others not (2).
  std::vector<Places> Stream(const Streamed& shader, const Code& game, const twattila::unreal_meshes::Layout& layout, Frames frames, uint32_t variant) const {
    std::vector<Row> view = view_;
    const Moment now = {.camera = {.place = {5.f, 2.f, -603.f}, .yaw = 0.02f}, .time = 3.7f};
    const Moment last = {.camera = {.place = {1.f, 0.f, -600.f}, .yaw = 0.01f}, .time = 3.5f};
    SetView(game_, (frames == Frames::BEFORE ? last : now), (frames == Frames::STILL ? now : last), &view);
    for (const auto& row : game_.host->view_rows.subspan(7)) {
      // The rows behind the camera's place that a game maps too.
      Row before = view[row.now];
      before[0] += 4.f;
      before[2] -= 3.f;
      view[row.last] = (frames == Frames::STILL ? view[row.now] : before);
      if (frames == Frames::BEFORE) {
        view[row.now] = before;
      }
    }
    std::vector<Row> first_rows = first_rows_;
    if (variant < 2) {
      std::copy_n(rows_.begin(), 4, first_rows.begin() + 3 + variant);
    }
    auto* context = stage_.Context();
    context->ClearState();
    Bind(game, layout, stage_.Buffer(view, D3D11_BIND_CONSTANT_BUFFER).Get(), first_rows);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    context->VSSetShader(shader.vertex_shader.Get(), nullptr, 0);
    context->GSSetShader(shader.output.Get(), nullptr, 0);
    const auto output = stage_.Buffer(std::vector<std::array<float, 7>>(POINTS), D3D11_BIND_STREAM_OUTPUT);
    constexpr UINT OFFSET = 0;
    context->SOSetTargets(1, output.GetAddressOf(), &OFFSET);
    context->Draw(POINTS, 0);
    context->ClearState();
    D3D11_BUFFER_DESC desc = {};
    output->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    warp::Check(stage_.Native()->CreateBuffer(&desc, nullptr, staging.GetAddressOf()));
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    warp::Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
    std::vector<Places> places(POINTS);
    for (size_t point = 0; point < POINTS; ++point) {
      std::array<float, 7> values;
      std::memcpy(values.data(), static_cast<const uint8_t*>(mapped.pData) + (point * sizeof(values)), sizeof(values));
      places[point] = {Row{values[0], values[1], values[2], values[3]}, Row{values[4], values[5], 0.f, values[6]}};
    }
    context->Unmap(staging.Get(), 0);
    return places;
  }

  // The largest step between two shaders' places, by the place's size; `between_frames`: between one shader's two places.
  static float Apart(const std::vector<Places>& first, const std::vector<Places>& second, bool between_frames, size_t* finite) {
    float worst = 0.f;
    *finite = 0;
    for (size_t point = 0; point < first.size(); ++point) {
      bool counted = true;
      float apart = 0.f;
      float size = 1e-6f;
      for (size_t place = 0; place < 2; ++place) {
        for (const size_t part : {size_t{0}, size_t{1}, size_t{3}}) {
          const float a = first[point][place][part];
          const float b = (between_frames ? second[point][1 - place][part] : second[point][place][part]);
          counted = counted && std::isfinite(a) && std::isfinite(b);
          apart = std::max(apart, std::abs(a - b));
          size = std::max(size, std::abs(a));
        }
      }
      if (!counted) continue;
      ++*finite;
      worst = std::max(worst, apart / size);
    }
    return worst;
  }

  // The share of the picture's pixels that the second draw stamps with the very depth `before` laid.
  double Stamped(const Code& base, const Code& before, size_t* pixels) const {
    auto* native = stage_.Native();
    auto* context = stage_.Context();
    const auto base_layout = twattila::unreal_meshes::Read(base, game_.host->time_row);
    const auto before_layout = twattila::unreal_meshes::Read(before, game_.host->time_row);
    const auto patched = dxbc::AddLastPlace(base, Place(base_layout.view_slot, base_layout.wind_slot == twattila::unreal_meshes::NO_SLOT ? std::nullopt : std::optional<uint32_t>(base_layout.wind_slot)));
    Expect(!patched.empty(), "refused");
    ComPtr<ID3D11VertexShader> before_shader;
    ComPtr<ID3D11VertexShader> patched_shader;
    ComPtr<ID3D11PixelShader> pixel_shader;
    warp::Check(native->CreateVertexShader(before.data(), before.size(), nullptr, before_shader.GetAddressOf()));
    warp::Check(native->CreateVertexShader(patched.data(), patched.size(), nullptr, patched_shader.GetAddressOf()));
    warp::Check(native->CreatePixelShader(game_.host->pixel_shader.data(), game_.host->pixel_shader.size(), nullptr, pixel_shader.GetAddressOf()));
    std::vector<Row> view = view_;
    const Moment now = {.camera = {.place = {5.f, 2.f, -500.f}, .yaw = 0.02f}, .jitter = {0.2f / SCREEN[0], 0.3f / SCREEN[1]}, .time = 3.7f};
    const Moment last = {.camera = {.place = {1.f, 0.f, -495.f}, .yaw = 0.01f}, .jitter = {-0.4f / SCREEN[0], 0.1f / SCREEN[1]}, .time = 3.68f};
    SetView(game_, now, last, &view);
    const auto view_buffer = stage_.Buffer(view, D3D11_BIND_CONSTANT_BUFFER);
    if (!depth_.texture) {
      depth_ = stage_.MakeDepth(SCREEN);
      stamps_ = stage_.Make(SCREEN, DXGI_FORMAT_R32G32_UINT);
      const D3D11_DEPTH_STENCIL_DESC laid = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_GREATER_EQUAL};
      const D3D11_DEPTH_STENCIL_DESC equal = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
      warp::Check(native->CreateDepthStencilState(&laid, laid_.GetAddressOf()));
      warp::Check(native->CreateDepthStencilState(&equal, equal_.GetAddressOf()));
      const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
      warp::Check(native->CreateRasterizerState(&rasterizer, rasterizer_.GetAddressOf()));
      const auto copy = stage_.Compile(R"(
Texture2D<float> depth : register(t0); Texture2D<uint2> stamps : register(t1); RWByteAddressBuffer counts : register(u0);
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {
  const uint2 stamp = stamps[id.xy];
  uint before;
  if (depth[id.xy] != 0) counts.InterlockedAdd(0, 1, before);
  if (depth[id.xy] != 0 && stamp.y != 0 && abs(asfloat(stamp.y) - depth[id.xy]) <= 2.0 / 16777216) counts.InterlockedAdd(4, 1, before);
})",
                                       "cs_5_0");
      warp::Check(native->CreateComputeShader(copy->GetBufferPointer(), copy->GetBufferSize(), nullptr, count_.GetAddressOf()));
      const D3D11_BUFFER_DESC counts = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
      warp::Check(native->CreateBuffer(&counts, nullptr, counts_.GetAddressOf()));
      const D3D11_UNORDERED_ACCESS_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
      warp::Check(native->CreateUnorderedAccessView(counts_.Get(), &raw, counts_view_.GetAddressOf()));
      const D3D11_BUFFER_DESC staging = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      warp::Check(native->CreateBuffer(&staging, nullptr, counts_read_.GetAddressOf()));
    }
    context->ClearState();
    constexpr Row ZERO = {};
    constexpr std::array<UINT, 4> NONE = {};
    context->ClearDepthStencilView(depth_.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.f, 0);
    context->ClearRenderTargetView(stamps_.rtv.Get(), ZERO.data());
    context->ClearUnorderedAccessViewUint(counts_view_.Get(), NONE.data());
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(SCREEN[0]), .Height = static_cast<float>(SCREEN[1]), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->RSSetState(rasterizer_.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    Bind(before, before_layout, view_buffer.Get(), first_rows_);
    context->VSSetShader(before_shader.Get(), nullptr, 0);
    context->OMSetDepthStencilState(laid_.Get(), 0);
    context->OMSetRenderTargets(0, nullptr, depth_.dsv.Get());
    context->DrawIndexed(static_cast<UINT>(order_.size()), 0, 0);
    Bind(base, base_layout, view_buffer.Get(), first_rows_);
    context->VSSetShader(patched_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->OMSetDepthStencilState(equal_.Get(), 0);
    context->OMSetRenderTargets(1, stamps_.rtv.GetAddressOf(), depth_.dsv.Get());
    context->DrawIndexed(static_cast<UINT>(order_.size()), 0, 0);
    context->ClearState();
    const std::array<ID3D11ShaderResourceView*, 2> read = {depth_.srv.Get(), stamps_.srv.Get()};
    context->CSSetShader(count_.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 2, read.data());
    context->CSSetUnorderedAccessViews(0, 1, counts_view_.GetAddressOf(), nullptr);
    context->Dispatch(SCREEN[0] / 8, SCREEN[1] / 8, 1);
    context->ClearState();
    context->CopyResource(counts_read_.Get(), counts_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    warp::Check(context->Map(counts_read_.Get(), 0, D3D11_MAP_READ, 0, &mapped));
    std::array<uint32_t, 2> counted;
    std::memcpy(counted.data(), mapped.pData, sizeof(counted));
    context->Unmap(counts_read_.Get(), 0);
    *pixels = counted[0];
    return static_cast<double>(counted[1]) / std::max(counted[0], 1u);
  }

  const Game& game_;
  Stage& stage_;
  std::filesystem::path folder_;
  bool failed_ = false;
  std::vector<Row> rows_;
  std::vector<Row> first_rows_;  // b0
  std::vector<Row> own_rows_;    // a mesh's own where the View is b0
  std::vector<Row> material_rows_;
  std::vector<Row> view_;
  std::vector<Row> wind_;
  std::vector<Vertex> vertices_;
  std::vector<uint32_t> order_;
  ComPtr<ID3D11Buffer> wind_buffer_;
  ComPtr<ID3D11Buffer> vertex_buffer_;
  ComPtr<ID3D11Buffer> index_buffer_;
  std::vector<ComPtr<ID3D11ShaderResourceView>> buffers_;  // floats, unsigned, signed
  ComPtr<ID3D11ShaderResourceView> structured_;
  ComPtr<ID3D11ShaderResourceView> texture_;
  ComPtr<ID3D11SamplerState> sampler_;
  mutable Picture depth_, stamps_;
  mutable ComPtr<ID3D11DepthStencilState> laid_, equal_;
  mutable ComPtr<ID3D11RasterizerState> rasterizer_;
  mutable ComPtr<ID3D11ComputeShader> count_;
  mutable ComPtr<ID3D11Buffer> counts_, counts_read_;
  mutable ComPtr<ID3D11UnorderedAccessView> counts_view_;
};

// `arguments`: the add-on's source folder; then, for the games' own shaders, their folder and the four lists.
inline int Run(const Game& game, std::span<wchar_t* const> arguments) {
  try {
    std::cout << std::unitbuf;
    const auto began = std::chrono::steady_clock::now();
    const auto told = [&](const char* part) {
      std::cout << "  " << part << " after " << std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - began).count() << " s\n";
    };
    game.set_active(true);
    motion::Install(game.host);
    {
      Stage stage(game);
      OwnLeaf(game, &stage);
      told("our own leaf");
      motion::Release(stage.Native());
      Expect(motion::internal::state.device == nullptr, game.name + ": the device is let go");
      if (arguments.size() >= 7) {
        Shipped shipped(game, &stage, arguments[2]);
        const auto moving = Words(arguments[3]);
        shipped.MovingBase(moving);
        told("the moving shaders");
        shipped.Velocity(Words(arguments[4]), Words(arguments[6]));
        told("the velocity shaders");
        shipped.Depth(Words(arguments[5]), moving);
        told("the depth");
        Expect(!shipped.Failed(), game.name + ": the game's own shaders");
      } else {
        std::cout << "SKIP: " << game.name << ", the game's own shaders: no folder given\n";
      }
    }
    std::cout << "PASS leaf_motion: " << game.name << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}

}  // namespace leaf_motion
