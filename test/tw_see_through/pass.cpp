/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The add-on's half of rays for see-through leaves and grass around the game's draws (see_through.hpp, object_motion.hpp LayerPass), on the card at 4K
// (run.ps1): the game's own leaf program 0x6613EF33 into its lists three times in a row, its own laying pass behind them. NVIDIA room: none; what is
// asked is whether the game keeps its lists and bindings, and which of its draws is the nearest.
// draws   with ours behind each draw: every pixel's list and the lists' counter as without, every binding as before the draw; the nearest layer's
//         motion and alpha, near ones first and last, behind a wall and beside the game's stencil test; the debug layer is silent.
// left    a draw that the rays don't have, between two: marked where the scene doesn't hide it, also behind a nearer leaf.
// range   The Dawnless Days' 0x1A58532C, its near distance in a part of a larger buffer.
// lay     no answer and an answer of -1: the game's bytes; red: laid at the pixels of the nearest layer alone; every binding back; one group, one lay.
// life    another size, 600 frames without a draw, the device's end: nothing of ours stays, nothing of the game's is held.
// pass.exe <cell or all> <the game's shaders> <The Dawnless Days' shaders> [--planted <fault>]. Exit 1: a bar failed. 3: the test's own setup.
#include "../tw_particle_history/mock_reshade.hpp"

#define main shaders_main
#include "./tests.cpp"
#undef main

#include <algorithm>
#include <d3d11_1.h>
#include <d3d11sdklayers.h>

#include "src/games/twattila/object_motion.hpp"
#include "src/games/twattila/see_through.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Attila see-through pass test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}

namespace {

namespace om = twattila::object_motion;
namespace st = twattila::see_through;
namespace action = renodx::utils::command_action;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT PIECES = 2'000'000;

// The game's vertex shader and its in-draw motion version, whose motion shows which cameras and times it was given.
constexpr const char* PLANTS = R"(
cbuffer Camera : register(b0) { float4 eye; }
cbuffer Draw : register(b1) { float depth; float seed; float2 shift; }
cbuffer Past : register(b11) { float4 past_eye; }
cbuffer Motion : register(b12) { float4 times : packoffset(c8); }
float Hash(uint n, uint salt) { n = (n * 1597334677u) ^ ((salt + uint(seed)) * 3812015801u); n = (n ^ (n >> 15)) * 2246822519u; n ^= n >> 13; return float(n & 0xFFFFFFu) / 16777216.f; }
struct Leaf { precise float4 position : SV_Position; float4 v1 : TEXCOORD0; float3 v2 : TEXCOORD1; float p2 : TEXCOORD5; float4 v3 : TEXCOORD2; float4 v4 : TEXCOORD3; float3 v5 : TEXCOORD4;
              nointerpolation uint v6 : POSITION1; };
struct Moving { Leaf leaf; float4 now : MOTION0; float4 before : MOTION1; };
Leaf game(uint v : SV_VertexID)
{
  const uint2 corners[6] = {uint2(0, 0), uint2(1, 0), uint2(0, 1), uint2(1, 0), uint2(1, 1), uint2(0, 1)};
  const uint2 grid = uint2((v / 6u) % 24u, (v / 6u) / 24u) + corners[v % 6u];
  const float2 at = float2(grid) / 12.f - 1.f;
  Leaf o;
  o.position = float4(at * .25f, depth, 1.f);
  o.v1 = float4(at.x * 6.f, Hash(grid.y * 25u + grid.x, 1u) * 2.f + depth * 2.f, at.y * 6.f, 1.f); o.v2 = float3(float2(grid) / 24.f + seed * .137f, .3f); o.p2 = 0.f;
  o.v3 = float4(0.f, 1.f, 0.f, Hash(grid.y * 25u + grid.x, 2u)); o.v4 = float4(1.f, 0.f, 0.f, 1.f); o.v5 = float3(0.f, 0.f, 1.f); o.v6 = 0u;
  return o;
}
Moving moving(uint v : SV_VertexID)
{
  Moving o;
  o.leaf = game(v);
  o.now = float4(o.leaf.position.xy * 32.f, .5f, 1.f);
  o.before = o.now + float4(shift + float2(past_eye.x - eye.x, times.x), 0.f, 0.f);
  return o;
}
float4 full(uint v : SV_VertexID) : SV_Position { return float4(v == 1u ? 3.f : -1.f, v == 2u ? 3.f : -1.f, depth, 1.f); }
)";

std::vector<uint8_t> Code(const char* source, const char* entry, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, entry, target, 0, 0, &code, &errors);
  if (!code) std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
  REQUIRE(code);
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
}

mock::Device mock_device;
mock::CommandList command_list;

struct Layer {
  float depth;
  float seed;
  std::array<float, 2> shift;
};
constexpr std::array<Layer, 3> LAYERS = {{{.3f, 1.f, {3.f, -2.f}}, {.5f, 2.f, {-5.f, 1.f}}, {.7f, 3.f, {7.f, 4.f}}}};

// The host's view and the module's hooks.
uint64_t frame_number = 100;
float eye_x = 0.f;
float past_eye_x = 0.f;
constexpr float LAST_TIME = 0.375f;
ID3D11Resource* main_depth = nullptr;
UINT view_width = WIDTH;
UINT view_height = HEIGHT;
uint32_t row_now = 0;
bool in_rays = true;
bool captured_first = true;  // the rays' capture of the draw ran before ours
bool capture_ran = false;
ID3D11ShaderResourceView* answer = nullptr;
bool with_answers = false;

bool MakeView(ID3D11Buffer*, om::View* view) {
  *view = {.frame = frame_number, .width = view_width, .height = view_height, .depth = main_depth, .constants = {.times = {LAST_TIME, 1.f, 0.f, 0.f}}};
  return true;
}
constexpr om::LayerPass PASS = {.kind = [](reshade::api::command_list*) { return std::optional<uint32_t>(row_now); }, .begin = st::internal::BeginDraw, .end = st::internal::EndDraw};

// All that is bound where ours could leave something.
struct Bindings {
  std::array<void*, 8> targets = {};
  std::array<void*, 8> views = {};
  std::array<void*, 7> objects = {};  // the depth, blend, depth state, rasterizer, the three shaders
  std::array<float, 4> factor = {};
  UINT mask = 0;
  UINT stencil = 0;
  std::array<void*, 16> samplers = {};
  std::array<void*, 16> pixel_views = {};
  std::array<void*, 6> compute = {};  // its shader, two views, three written ones
  std::array<std::array<void*, 3>, 28> buffers = {};  // the pixel stage's, then the vertex stage's, with their parts
  bool operator==(const Bindings&) const = default;
};
Bindings Bound() {
  Bindings bound;
  const auto drop = [](auto& all) {
    for (auto* one : all) {
      if (one != nullptr) static_cast<IUnknown*>(one)->Release();
    }
  };
  ComPtr<ID3D11DeviceContext1> context1;
  REQUIRE(SUCCEEDED(context.As(&context1)));
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  std::array<ID3D11UnorderedAccessView*, 8> views = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargetsAndUnorderedAccessViews(8, targets.data(), &depth, 0, 8, views.data());
  ID3D11BlendState* blend = nullptr;
  context->OMGetBlendState(&blend, bound.factor.data(), &bound.mask);
  ID3D11DepthStencilState* depth_state = nullptr;
  context->OMGetDepthStencilState(&depth_state, &bound.stencil);
  ID3D11RasterizerState* rasterizer = nullptr;
  context->RSGetState(&rasterizer);
  ID3D11VertexShader* vertex = nullptr;
  ID3D11PixelShader* pixel = nullptr;
  ID3D11GeometryShader* geometry = nullptr;
  context->VSGetShader(&vertex, nullptr, nullptr);
  context->PSGetShader(&pixel, nullptr, nullptr);
  context->GSGetShader(&geometry, nullptr, nullptr);
  std::array<ID3D11SamplerState*, 16> samplers = {};
  context->PSGetSamplers(0, 16, samplers.data());
  std::array<ID3D11ShaderResourceView*, 16> pixel_views = {};
  context->PSGetShaderResources(0, 16, pixel_views.data());
  std::array<ID3D11Buffer*, 28> buffers = {};
  std::array<UINT, 28> first = {};
  std::array<UINT, 28> count = {};
  context1->PSGetConstantBuffers1(0, 14, buffers.data(), first.data(), count.data());
  context1->VSGetConstantBuffers1(0, 14, buffers.data() + 14, first.data() + 14, count.data() + 14);
  std::ranges::copy(targets, bound.targets.begin());
  std::ranges::copy(views, bound.views.begin());
  bound.objects = {depth, blend, depth_state, rasterizer, vertex, pixel, geometry};
  ID3D11ComputeShader* compute = nullptr;
  std::array<ID3D11ShaderResourceView*, 2> compute_views = {};
  std::array<ID3D11UnorderedAccessView*, 3> compute_targets = {};
  context->CSGetShader(&compute, nullptr, nullptr);
  context->CSGetShaderResources(0, 2, compute_views.data());
  context->CSGetUnorderedAccessViews(0, 3, compute_targets.data());
  bound.compute = {compute, compute_views[0], compute_views[1], compute_targets[0], compute_targets[1], compute_targets[2]};
  drop(bound.compute);
  std::ranges::copy(samplers, bound.samplers.begin());
  std::ranges::copy(pixel_views, bound.pixel_views.begin());
  for (size_t slot = 0; slot < buffers.size(); ++slot) {
    bound.buffers[slot] = {buffers[slot], reinterpret_cast<void*>(size_t{first[slot]}), reinterpret_cast<void*>(size_t{count[slot]})};
  }
  drop(targets);
  drop(views);
  drop(samplers);
  drop(pixel_views);
  drop(buffers);
  for (IUnknown* one : std::initializer_list<IUnknown*>{depth, blend, depth_state, rasterizer, vertex, pixel, geometry}) {
    if (one != nullptr) one->Release();
  }
  return bound;
}

struct Game {
  Inputs inputs = MakeInputs();
  std::vector<uint8_t> moving_code = Code(PLANTS, "moving", "vs_5_0");
  std::vector<uint8_t> past_code = Code("[numthreads(1, 1, 1)] void main() {}", "main", "cs_5_0");
  std::vector<uint8_t> wind_code = Code("float4 main() : SV_Target { return 0.f; }", "main", "ps_5_0");
  std::array<om::MotionShader, 1> rows;
  ComPtr<ID3D11VertexShader> leaf = VertexShader(PLANTS, "game");
  ComPtr<ID3D11VertexShader> full = VertexShader(PLANTS, "full");
  ComPtr<ID3D11PixelShader> attila;
  ComPtr<ID3D11PixelShader> dawnless;
  ComPtr<ID3D11PixelShader> lay;
  ComPtr<ID3D11Buffer> camera;
  std::array<ComPtr<ID3D11Buffer>, 3> draws;
  ComPtr<ID3D11Buffer> wall;
  ComPtr<ID3D11Buffer> ring;  // the game's constants in parts of one buffer: 5 m in c4.x of the part from c32 on, 0 elsewhere
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11DepthStencilState> scene_state;  // written, stencil 1
  ComPtr<ID3D11DepthStencilState> leaf_state;
  ComPtr<ID3D11BlendState> leaf_blend;
  ComPtr<ID3D11BlendState> lay_blend;
  ComPtr<ID3D11Buffer> heads;
  ComPtr<ID3D11Buffer> pieces;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> lists;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> list_views;
};

void MakeDepth(Game* game, UINT width, UINT height) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_DEPTH_STENCIL_VIEW_DESC view = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, game->depth.ReleaseAndGetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(game->depth.Get(), &view, game->depth_view.ReleaseAndGetAddressOf())));
  main_depth = game->depth.Get();
  view_width = width;
  view_height = height;
}

Game MakeGame(const std::filesystem::path& shaders, const std::filesystem::path& tdd) {
  Game game;
  game.rows = {om::MotionShader{.hash = 0xCABCB9D1, .draw_shader = game.moving_code}};
  game.attila = PixelShader(shaders / "0x6613EF33.ps_5_0.cso");
  game.dawnless = PixelShader(tdd / "0x1A58532C.ps_5_0.cso");
  game.lay = PixelShader(shaders / "0x077B8740.ps_5_0.cso");
  for (size_t layer = 0; layer < LAYERS.size(); ++layer) {
    const std::array<Colour, 1> constants = {Colour{LAYERS[layer].depth, LAYERS[layer].seed, LAYERS[layer].shift[0], LAYERS[layer].shift[1]}};
    game.draws[layer] = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, constants);
  }
  std::array<Colour, 256> ring = {};
  ring[36][0] = 5.f;
  game.ring = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, ring);
  game.camera = Camera(4.f, WIDTH, HEIGHT);
  game.wall = Buffer<Colour>(D3D11_BIND_CONSTANT_BUFFER, std::array<Colour, 1>{});
  MakeDepth(&game, WIDTH, HEIGHT);
  D3D11_DEPTH_STENCIL_DESC state = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS, .StencilEnable = TRUE,
                                    .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF,
                                    .FrontFace = {D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS}};
  state.BackFace = state.FrontFace;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&state, &game.scene_state)));
  state.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
  state.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
  state.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_EQUAL};
  state.BackFace = state.FrontFace;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&state, &game.leaf_state)));
  D3D11_BLEND_DESC blend = {.RenderTarget = {{.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD,
                                              .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = 15}}};
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend, &game.lay_blend)));
  blend.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend, &game.leaf_blend)));
  const D3D11_BUFFER_DESC heads = {.ByteWidth = WIDTH * HEIGHT * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
                                   .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_BUFFER_DESC pieces = {.ByteWidth = PIECES * 12, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
                                    .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 12};
  REQUIRE(SUCCEEDED(device->CreateBuffer(&heads, nullptr, &game.heads)) && SUCCEEDED(device->CreateBuffer(&pieces, nullptr, &game.pieces)));
  const D3D11_UNORDERED_ACCESS_VIEW_DESC head_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                      .Buffer = {.NumElements = WIDTH * HEIGHT, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC piece_view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                       .Buffer = {.NumElements = PIECES, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(game.heads.Get(), &head_view, &game.lists[0])));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(game.pieces.Get(), &piece_view, &game.lists[1])));
  const D3D11_SHADER_RESOURCE_VIEW_DESC head_read = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.NumElements = WIDTH * HEIGHT}};
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(game.heads.Get(), &head_read, &game.list_views[0])));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(game.pieces.Get(), nullptr, &game.list_views[1])));

  om::internal::state.shaders = {.shaders = game.rows, .wind_pixel_shader = game.wind_code, .past_compute_shader = game.past_code};
  om::internal::by_past.store(true);
  om::internal::make_view.store(&MakeView);
  om::internal::pixel_shaders.draw_signatures.assign(1, {});
  om::internal::active.store(true);
  st::internal::host = {.traced = [] { return true; }, .in_rays = [] { captured_first = captured_first && capture_ran; return in_rays; }};
  return game;
}

void Viewport(float left, float right, float bottom) {
  const D3D11_VIEWPORT viewport = {.TopLeftX = left, .Width = right - left, .Height = bottom, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
}

// The frame's solid scene: depth .9, a wall at .45 from the picture's middle on (to `wall_end`), the stencil 1 but for the last tenth of the leaves.
void DrawScene(const Game& game, float wall_end) {
  const auto width = static_cast<float>(view_width);
  const auto height = static_cast<float>(view_height);
  context->ClearDepthStencilView(game.depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  context->VSSetShader(game.full.Get(), nullptr, 0);
  context->PSSetShader(nullptr, nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->OMSetRenderTargets(0, nullptr, game.depth_view.Get());
  context->OMSetDepthStencilState(game.scene_state.Get(), 1);
  context->RSSetState(game.inputs.both_sides.Get());
  context->VSSetConstantBuffers(1, 1, game.wall.GetAddressOf());
  for (const auto& [depth, left, right] : {std::array{.9f, 0.f, .6f}, std::array{.45f, .5f, wall_end}}) {
    const Colour constants = {depth, 0.f, 0.f, 0.f};
    context->UpdateSubresource(game.wall.Get(), 0, nullptr, constants.data(), 0, 0);
    Viewport(left * width, right * width, height);
    context->Draw(3, 0);
  }
  context->ClearState();
}

// The game's bindings for the draw of `layer`; `first`: its lists' first.
void BindLeaf(const Game& game, size_t layer, bool first, bool dawnless) {
  const auto& row = st::ROWS[row_now];
  BindGame(game.inputs, row, false);
  ComPtr<ID3D11DeviceContext1> context1;
  REQUIRE(SUCCEEDED(context.As(&context1)));
  context->VSSetShader(game.leaf.Get(), nullptr, 0);
  context->PSSetShader((dawnless ? game.dawnless : game.attila).Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, game.camera.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, game.camera.GetAddressOf());
  context->VSSetConstantBuffers(1, 1, game.draws[layer].GetAddressOf());
  // The game's own where ours stand for a moment; the near distance and slot 13 in parts of the ring.
  context->VSSetConstantBuffers(11, 1, game.inputs.zeros.GetAddressOf());
  context->VSSetConstantBuffers(12, 1, game.inputs.zeros.GetAddressOf());
  constexpr UINT RANGE = 32;
  constexpr UINT OTHER = 64;
  constexpr UINT PART = 16;
  context1->PSSetConstantBuffers1(13, 1, game.ring.GetAddressOf(), &OTHER, &PART);
  if (row.range_buffer != 0) context1->PSSetConstantBuffers1(row.range_buffer, 1, game.ring.GetAddressOf(), &RANGE, &PART);
  constexpr Colour FACTOR = {.25f, .5f, .75f, 1.f};
  context->OMSetBlendState(game.leaf_blend.Get(), FACTOR.data(), 0x7FFFFFFF);
  context->OMSetDepthStencilState(game.leaf_state.Get(), 1);
  Viewport(0.f, static_cast<float>(view_width), static_cast<float>(view_height));
  const std::array<UINT, 2> counts = {UINT_MAX, first ? 0u : UINT_MAX};
  context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, game.depth_view.Get(), 0, 2, game.lists[0].GetAddressOf(), counts.data());
}

uint32_t bindings_wrong = 0;

struct Lists {
  std::vector<uint32_t> heads;
  std::vector<std::array<uint32_t, 3>> pieces;
  uint32_t count = 0;

  // The pieces of a pixel in an order of their own: the card's order between two draws is not fixed.
  [[nodiscard]] std::vector<std::array<uint32_t, 2>> At(size_t pixel) const {
    std::vector<std::array<uint32_t, 2>> all;
    for (uint32_t next = heads[pixel]; next < PIECES && all.size() < 8; next = pieces[next][2]) all.push_back({pieces[next][0], pieces[next][1]});
    std::ranges::sort(all);
    return all;
  }
};

// The draws of `order` in a frame of their own, with or without ours behind each.
Lists DrawLeaves(const Game& game, const std::vector<size_t>& order, bool ours, float wall_end = .55f, size_t left_out = SIZE_MAX, bool dawnless = false) {
  constexpr std::array<UINT, 4> NO_LIST = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
  context->ClearUnorderedAccessViewUint(game.lists[0].Get(), NO_LIST.data());
  if (ours) {
    st::OnPresent();
    ++frame_number;
    past_eye_x = eye_x;
    eye_x += 0.5f;
  }
  std::array<Colour, 40> camera = {};
  camera[0] = {eye_x, 4.f, 0.f, 0.f};
  camera[26][0] = 3.f;
  camera[27] = {static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.f, 0.f};
  context->UpdateSubresource(game.camera.Get(), 0, nullptr, camera.data(), 0, 0);
  DrawScene(game, wall_end);
  row_now = static_cast<uint32_t>(std::ranges::find(st::ROWS, dawnless ? 0x1A58532Cu : 0x6613EF33u, &st::Row::hash) - st::ROWS.begin());
  for (size_t at = 0; at < order.size(); ++at) {
    BindLeaf(game, order[at], at == 0, dawnless);
    if (!ours) {
      context->Draw(MESH_CORNERS, 0);
      continue;
    }
    in_rays = order[at] != left_out;
    capture_ran = false;
    const Bindings before = Bound();
    action::CommandContext<action::DrawArguments> command = {
        .cmd_list = &command_list, .arguments = {.vertex_count = MESH_CORNERS, .instance_count = 1, .first_vertex = 0, .first_instance = 0}, .callback_data = game.rows.data()};
    const auto callbacks = om::internal::OnMovingDraw.operator()<void>(command);
    context->Draw(MESH_CORNERS, 0);
    if (callbacks.post_callback != nullptr) callbacks.post_callback(command, callbacks.post_data);
    capture_ran = true;  // rt_core.hpp OnSceneDraw's, a post callback registered behind the motion's
    if (callbacks.finalize_callback != nullptr) callbacks.finalize_callback(command, callbacks.post_data);
    bindings_wrong += (Bound() == before ? 0u : 1u);
  }
  // Read before the lay: the counter needs a buffer of its own.
  const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> count;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &count)));
  context->CopyStructureCount(count.Get(), 0, game.lists[1].Get());
  context->ClearState();
  return {.heads = Read<uint32_t>(game.heads.Get()), .pieces = Read<std::array<uint32_t, 3>>(game.pieces.Get()), .count = Read<uint32_t>(count.Get())[0]};
}

struct Single {
  std::vector<int16_t> alpha;  // -1: not drawn
};
std::array<Single, 3> DrawSingles(const Game& game, float wall_end = .55f, bool dawnless = false) {
  std::array<Single, 3> singles;
  for (size_t layer = 0; layer < singles.size(); ++layer) {
    const Lists lists = DrawLeaves(game, {layer}, false, wall_end, SIZE_MAX, dawnless);
    singles[layer].alpha.resize(lists.heads.size(), -1);
    for (size_t pixel = 0; pixel < lists.heads.size(); ++pixel) {
      if (lists.heads[pixel] < PIECES) singles[layer].alpha[pixel] = static_cast<int16_t>(lists.pieces[lists.heads[pixel]][1] & 255u);
    }
  }
  return singles;
}

// The module's textures against the draws alone: the nearest one's alpha and motion, `left_out`'s mark.
void JudgeLayer(const std::string& name, const std::array<Single, 3>& singles, const std::vector<size_t>& drawn, float eye_moved, size_t left_out = SIZE_MAX) {
  const auto& objects = st::internal::objects;
  REQUIRE(objects.made);
  const auto motion = Read<std::array<float, 2>>(objects.motion.texture.Get());
  const auto alpha = Read<std::array<uint8_t, 2>>(objects.alpha.texture.Get());
  std::array<uint32_t, 3> seen = {};
  uint32_t marked = 0;
  uint32_t wrong_alpha = 0;
  uint32_t wrong_motion = 0;
  uint32_t wrong_mark = 0;
  for (size_t pixel = 0; pixel < alpha.size(); ++pixel) {
    size_t nearest = SIZE_MAX;
    for (const size_t layer : drawn) {
      if (layer != left_out && singles[layer].alpha[pixel] >= 0 && (nearest == SIZE_MAX || LAYERS[layer].depth < LAYERS[nearest].depth)) nearest = layer;
    }
    const bool mark = left_out != SIZE_MAX && singles[left_out].alpha[pixel] >= 0;
    marked += (mark ? 1u : 0u);
    wrong_mark += ((alpha[pixel][1] != 0) != mark ? 1u : 0u);
    const int expected = (nearest == SIZE_MAX ? 0 : singles[nearest].alpha[pixel]);
    wrong_alpha += (std::abs(int{alpha[pixel][0]} - expected) > (nearest == SIZE_MAX ? 0 : 1) ? 1u : 0u);
    std::array<float, 2> moved = {};
    if (nearest != SIZE_MAX) {
      ++seen[nearest];
      moved = {LAYERS[nearest].shift[0] - eye_moved, LAYERS[nearest].shift[1] + LAST_TIME};
    }
    wrong_motion += (std::abs(motion[pixel][0] - moved[0]) > 1e-3f || std::abs(motion[pixel][1] - moved[1]) > 1e-3f ? 1u : 0u);
  }
  std::printf("  %s: nearest at %u / %u / %u pixels, marked %u; wrong: alpha %u, motion %u, mark %u\n", name.c_str(), seen[0], seen[1], seen[2], marked, wrong_alpha, wrong_motion, wrong_mark);
  const bool shown = std::ranges::all_of(drawn, [&](size_t layer) { return layer == left_out || seen[layer] > 1000; }) && (left_out == SIZE_MAX || marked > 1000);
  Bar(name + ": the nearest layer's alpha and motion, the marks", shown && wrong_alpha == 0 && wrong_motion == 0 && wrong_mark == 0);
}

void JudgeLists(const std::string& name, const Lists& without, const Lists& with) {
  uint32_t listed = 0;
  uint32_t differ = 0;
  for (size_t pixel = 0; pixel < without.heads.size(); ++pixel) {
    const auto game = without.At(pixel);
    listed += (game.empty() ? 0u : 1u);
    differ += (game != with.At(pixel) ? 1u : 0u);
  }
  std::printf("  %s: %u pixels with a list, %u differ, the counter %u and %u\n", name.c_str(), listed, differ, without.count, with.count);
  Bar(name + ": the game's lists and their counter", listed > 100000 && differ == 0 && without.count == with.count);
}

void Draws(const Game& game) {
  const auto singles = DrawSingles(game);
  DrawLeaves(game, {0}, true, .7f);  // the frame before, with another wall
  for (const auto& order : {std::vector<size_t>{0, 1, 2}, std::vector<size_t>{2, 1, 0}}) {
    const std::string name = (order[0] == 0 ? "near ones first" : "near ones last");
    const Lists without = DrawLeaves(game, order, false);
    const Lists with = DrawLeaves(game, order, true);
    JudgeLists(name, without, with);
    JudgeLayer(name, singles, order, 0.5f);
    st::OnPresent();
  }
}

void LeftOut(const Game& game) {
  const auto singles = DrawSingles(game);
  const std::vector<size_t> order = {0, 1, 2};
  DrawLeaves(game, order, true, .55f, 1);
  DrawLeaves(game, order, true, .55f, 1);
  JudgeLayer("the middle one not in the rays", singles, order, 0.5f, 1);
  st::OnPresent();
}

void Range(const Game& game) {
  DrawLeaves(game, {0, 1}, true, .55f, SIZE_MAX, true);
  // The camera the module's frame has: the distance is from it.
  const float now = eye_x + 0.5f;
  eye_x = now;
  const auto singles = DrawSingles(game, .55f, true);
  eye_x = now - 0.5f;
  DrawLeaves(game, {0, 1}, true, .55f, SIZE_MAX, true);
  JudgeLayer("The Dawnless Days' near distance", singles, {0, 1}, 0.5f);
  st::OnPresent();
}

// The game's laying pass over a scene of one colour, `ours`: through the module's callback.
std::vector<std::array<uint16_t, 4>> LayLists(const Game& game, bool ours, DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT, bool* replaced = nullptr) {
  constexpr Colour SCENE = {.5f, .25f, .125f, 1.f};
  const auto target = MakeTarget(WIDTH, HEIGHT, format);
  context->ClearRenderTargetView(target.view.Get(), SCENE.data());
  BindGame(game.inputs, st::ROWS[row_now], false);
  context->VSSetShader(game.full.Get(), nullptr, 0);
  context->VSSetConstantBuffers(1, 1, game.draws[0].GetAddressOf());
  context->PSSetShader(game.lay.Get(), nullptr, 0);
  context->PSSetConstantBuffers(0, 1, game.camera.GetAddressOf());
  context->PSSetShaderResources(0, 2, game.list_views[0].GetAddressOf());
  context->OMSetBlendState(game.lay_blend.Get(), nullptr, UINT_MAX);
  context->OMSetRenderTargets(1, target.view.GetAddressOf(), nullptr);
  Viewport(0.f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT));
  action::CommandContext<action::DrawArguments> command = {.cmd_list = &command_list, .arguments = {.vertex_count = 3, .instance_count = 1, .first_vertex = 0, .first_instance = 0}};
  command.matched_shader_hash = 0x077B8740;
  const Bindings before = Bound();
  const auto callbacks = (ours ? st::OnLay(command) : decltype(st::OnLay(command)){});
  if (replaced != nullptr) *replaced = Bound() != before;
  context->Draw(3, 0);
  if (callbacks.post_callback != nullptr) callbacks.post_callback(command, callbacks.post_data);
  bindings_wrong += (Bound() == before ? 0u : 1u);
  context->ClearState();
  if (format != DXGI_FORMAT_R16G16B16A16_FLOAT) return {};
  return Read<std::array<uint16_t, 4>>(target.texture.Get());
}

void Laying(const Game& game) {
  const auto answer_of = [&](const Colour& value) {
    const std::vector<Colour> texels(size_t{WIDTH} * HEIGHT, value);
    return Texture<Colour>(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, texels);
  };
  st::internal::host.answer = [](ID3D11DeviceContext*) { return answer; };
  const std::vector<size_t> order = {0, 1, 2};
  const Lists lists = DrawLeaves(game, order, true, .55f, 1);
  const auto reference = LayLists(game, false);
  bool replaced = true;
  answer = nullptr;
  Bar("no answer: the game's bytes, its shader left bound", LayLists(game, true, DXGI_FORMAT_R16G16B16A16_FLOAT, &replaced) == reference && !replaced);

  const auto silent = answer_of({0.f, 0.f, 0.f, -1.f});
  answer = silent.Get();
  DrawLeaves(game, order, true, .55f, 1);
  Bar("an answer of -1 everywhere: the game's bytes, with our shader", LayLists(game, true, DXGI_FORMAT_R16G16B16A16_FLOAT, &replaced) == reference && replaced);

  const auto red = answer_of({1.f, 0.f, 0.f, 0.5f});
  answer = red.Get();
  DrawLeaves(game, order, true, .55f, 1);
  const auto alpha = Read<std::array<uint8_t, 2>>(st::internal::objects.alpha.texture.Get());
  const auto laid = LayLists(game, true);
  uint32_t reds = 0;
  uint32_t left_out = 0;
  uint32_t wrong = 0;
  // 1 + .5 x .5, .5 x .25, .5 x .125 in half floats.
  constexpr std::array<uint16_t, 4> RED = {0x3D00, 0x3000, 0x2C00, 0x3C00};
  for (size_t pixel = 0; pixel < laid.size(); ++pixel) {
    const bool lays = lists.heads[pixel] != UINT32_MAX && alpha[pixel][0] > 0 && alpha[pixel][1] == 0;
    reds += (lays ? 1u : 0u);
    left_out += (alpha[pixel][1] != 0 ? 1u : 0u);
    wrong += (laid[pixel] != (lays ? RED : reference[pixel]) ? 1u : 0u);
  }
  std::printf("  red at %u pixels, %u left to the game's lists, %u wrong\n", reds, left_out, wrong);
  Bar("a red answer: at the pixels of the nearest layer alone, the game's bytes elsewhere", reds > 50000 && left_out > 1000 && wrong == 0);
  Bar("one group, one lay: the next pass of the frame is the game's", LayLists(game, true) == reference);

  DrawLeaves(game, order, true, .55f, 1);
  LayLists(game, true, DXGI_FORMAT_R8G8B8A8_UNORM, &replaced);
  Bar("a target without light above 1: the game's shader stays", !replaced);
  st::internal::host.answer = nullptr;
  answer = nullptr;
}

// What the helper is asked with, in a process of its own (RENODX_TW_SEE_THROUGH=3): the shared textures at the moment of the request, its answer laid.
struct Shared {
  std::array<ComPtr<ID3D11UnorderedAccessView>, 3> targets;  // the answer's, the alpha's, the depth's
  std::array<ComPtr<ID3D11Texture2D>, 3> textures;
  std::vector<Colour> asked_answer;
  std::vector<std::array<uint8_t, 2>> asked_alpha;
  std::vector<float> asked_depth;
  uint32_t waits = 0;
  uint32_t traces = 0;
  bool waited_first = false;
  bool answers = true;
};
Shared shared;

void Ask(const Game& game) {
  constexpr std::array FORMATS = {DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R32_FLOAT};
  ComPtr<ID3D11ShaderResourceView> answer_view;
  for (size_t index = 0; index < FORMATS.size(); ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = FORMATS[index], .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &shared.textures[index])));
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(shared.textures[index].Get(), nullptr, &shared.targets[index])));
  }
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(shared.textures[0].Get(), nullptr, &answer_view)));
  static ID3D11ShaderResourceView* const view = answer_view.Get();
  auto& host = st::internal::host;
  host.textures = [] { return st::Textures{.answer = view, .answer_target = shared.targets[0].Get(), .alpha_target = shared.targets[1].Get(), .depth_target = shared.targets[2].Get()}; };
  host.before_shared_writes = [](ID3D11DeviceContext*) {
    ++shared.waits;
    constexpr std::array<float, 4> STALE = {9.f, 9.f, 9.f, 9.f};
    for (const auto& target : shared.targets) context->ClearUnorderedAccessViewFloat(target.Get(), STALE.data());
  };
  host.trace = [](ID3D11DeviceContext*) {
    shared.waited_first = shared.waits == ++shared.traces;
    shared.asked_answer = Read<Colour>(shared.textures[0].Get());
    shared.asked_alpha = Read<std::array<uint8_t, 2>>(shared.textures[1].Get());
    shared.asked_depth = Read<float>(shared.textures[2].Get());
    constexpr std::array<float, 4> RED = {1.f, 0.f, 0.f, 0.5f};
    context->ClearUnorderedAccessViewFloat(shared.targets[0].Get(), RED.data());
    return shared.answers;
  };
  const auto held = [&] {
    game.depth->AddRef();
    return game.depth->Release();
  };
  const ULONG held_before = held();
  const std::vector<size_t> order = {0, 1, 2};
  const Lists lists = DrawLeaves(game, order, true, .55f, 1);
  const auto reference = LayLists(game, false);
  // The game's own work that the request comes between.
  const auto game_view = Texture<float>(8, 8, DXGI_FORMAT_R32_FLOAT, std::vector<float>(64, 1.f));
  ComPtr<ID3D11ComputeShader> game_shader;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(game.past_code.data(), game.past_code.size(), nullptr, &game_shader)));
  context->CSSetShader(game_shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, game_view.GetAddressOf());
  bool replaced = false;
  const auto laid = LayLists(game, true, DXGI_FORMAT_R16G16B16A16_FLOAT, &replaced);
  const auto alpha = Read<std::array<uint8_t, 2>>(st::internal::objects.alpha.texture.Get());
  const auto depth = Read<uint32_t>(game.depth.Get());
  uint32_t answers_wrong = 0;
  uint32_t alphas_wrong = 0;
  uint32_t depths_wrong = 0;
  uint32_t layers = 0;
  uint32_t walls = 0;
  for (size_t pixel = 0; pixel < alpha.size(); ++pixel) {
    answers_wrong += (shared.asked_answer[pixel][3] == -1.f ? 0u : 1u);
    alphas_wrong += (shared.asked_alpha[pixel] == alpha[pixel] ? 0u : 1u);
    layers += (alpha[pixel][0] != 0 ? 1u : 0u);
    const float drawn = static_cast<float>(static_cast<double>(depth[pixel] & 0xFFFFFFu) / 0xFFFFFF);
    walls += (drawn < 1.f ? 1u : 0u);
    depths_wrong += (std::abs(shared.asked_depth[pixel] - drawn) < 1e-6f ? 0u : 1u);
  }
  std::printf("  %u layer pixels, %u with something behind them, wrong: %u answers, %u alphas, %u depths\n", layers, walls, answers_wrong, alphas_wrong, depths_wrong);
  Bar("asked once, behind the wait for the last use of the textures", shared.traces == 1 && shared.waited_first);
  Bar("asked with no answer everywhere", answers_wrong == 0);
  Bar("asked with the nearest layer's alpha and the mark", alphas_wrong == 0 && layers > 50000);
  Bar("asked with the game's depth, not the layers'", depths_wrong == 0 && walls > 10000);
  uint32_t reds = 0;
  uint32_t wrong = 0;
  constexpr std::array<uint16_t, 4> RED = {0x3D00, 0x3000, 0x2C00, 0x3C00};
  for (size_t pixel = 0; pixel < laid.size(); ++pixel) {
    const bool lays = lists.heads[pixel] != UINT32_MAX && alpha[pixel][0] > 0 && alpha[pixel][1] == 0;
    reds += (lays ? 1u : 0u);
    wrong += (laid[pixel] != (lays ? RED : reference[pixel]) ? 1u : 0u);
  }
  Bar(std::format("the answer laid at {} pixels, {} wrong", reds, wrong), replaced && reds > 50000 && wrong == 0);
  Bar("the game's depth is not held behind it", held() == held_before);
  shared.answers = false;
  DrawLeaves(game, order, true, .55f, 1);
  Bar("no answer: the game's bytes, its shader left bound", LayLists(game, true, DXGI_FORMAT_R16G16B16A16_FLOAT, &replaced) == reference && !replaced);
  shared.answers = true;
  DrawLeaves(game, order, true, .55f, 1);
  LayLists(game, true, DXGI_FORMAT_R8G8B8A8_UNORM, &replaced);
  Bar("a target without light above 1: nothing asked", !replaced && shared.traces == 2);
  DrawLeaves(game, order, true);
  st::OnPresent();
  Bar("a frame without its laying pass: the depth is let go at the present", held() == held_before);
  host.textures = nullptr;
}

void Life(Game* game) {
  const auto references = [&] {
    game->depth->AddRef();
    return game->depth->Release();
  };
  const ULONG held = references();
  DrawLeaves(*game, {0, 1}, true);
  context->Flush();
  Bar("the game's depth is not held", references() == held);
  MakeDepth(game, WIDTH / 2, HEIGHT / 2);
  DrawLeaves(*game, {0, 1}, true);
  const auto& objects = st::internal::objects;
  D3D11_TEXTURE2D_DESC size = {};
  REQUIRE(objects.made);
  objects.alpha.texture->GetDesc(&size);
  const auto alpha = Read<std::array<uint8_t, 2>>(objects.alpha.texture.Get());
  const auto drawn = std::ranges::count_if(alpha, [](const auto& texel) { return texel[0] != 0; });
  std::printf("  at half the size: %u x %u, %lld pixels drawn\n", size.Width, size.Height, static_cast<long long>(drawn));
  Bar("another size: textures of that size, drawn into", size.Width == WIDTH / 2 && size.Height == HEIGHT / 2 && drawn > 10000);
  for (uint64_t frame = 0; frame < 600; ++frame) st::OnPresent();
  const bool kept = static_cast<bool>(objects.device);
  st::OnPresent();
  Bar("600 frames without a draw: kept till then, then nothing", kept && !objects.device && !objects.alpha.texture);
  DrawLeaves(*game, {0, 1}, true);
  REQUIRE(objects.made);
  st::OnDestroyDevice(&mock_device);
  Bar("the device's end: nothing of ours", !objects.device && !objects.depth && objects.depth_tests.empty());
  MakeDepth(game, WIDTH, HEIGHT);
}

}  // namespace

int main(int argc, char** arguments) {
  REQUIRE(argc > 3);
  const std::string_view cell = arguments[1];
  if (cell == "ask") SetEnvironmentVariableA("RENODX_TW_SEE_THROUGH", "3");
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  const auto make_device = [&](UINT flags) {
    return SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context));
  };
  const bool layered = make_device(D3D11_CREATE_DEVICE_DEBUG);
  REQUIRE(layered || make_device(0));
  mock_device.native = device;
  command_list.owner = &mock_device;
  command_list.native = context;
  ComPtr<ID3D11InfoQueue> messages;
  if (layered) {
    REQUIRE(SUCCEEDED(device.As(&messages)));
    messages->SetMessageCountLimit(1024);
  }
  om::SetLayerPass(&PASS);
  {
    Game game = MakeGame(arguments[2], arguments[3]);
    const bool all = cell == "all";
    if (all || cell == "draws") Draws(game);
    if (all || cell == "left") LeftOut(game);
    if (all || cell == "range") Range(game);
    if (all || cell == "lay") Laying(game);
    if (all || cell == "life") Life(&game);
    if (cell == "ask") Ask(game);
  }
  Bar(std::format("the game's bindings back behind every draw ({} wrong)", bindings_wrong), bindings_wrong == 0);
  Bar("the layer is drawn behind the rays' capture of the same draw", captured_first);
  if (messages) {
    uint32_t bad = 0;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> storage(bytes);
      auto* const message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      messages->GetMessage(index, message, &bytes);
      if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      if (++bad <= 6) std::printf("  %s\n", message->pDescription);
    }
    Bar(std::format("the debug layer is silent ({} errors and warnings)", bad), bad == 0);
  } else {
    std::printf("  no debug layer on this PC\n");
  }
  std::printf("SEE-THROUGH PASS %s\n", failures == 0 ? "PASS" : "FAIL");
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);
}
