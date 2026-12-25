/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Faster Torch Light (src\games\twattila\torch_body.hpp, torch_body.vs_4_0.hlsl): the flat bodies light what the game's balls light.
//   torch_body.exe --shader <torch_body.vs_4_0.hlsl> --small             balls of our own round a small depth, against a light worked out at
//                                                                       every pixel; what the draw refuses; what it puts back
//   torch_body.exe --shader <torch_body.vs_4_0.hlsl> --frame <folder>    a recorded "draws" frame (pass_dump.hpp) up to its last torch draw: each
//                                                                       torch draw as the game made it, then with the add-on's hook
// Exit 0: every bar holds; 1: one fails; 2: arguments, files, the device.
// The bars, written before the first run:
//   T1  the light target after our draw is the game's, bit for bit. Where it is not: the game's own draw is made once more with each triangle's
//       corners begun one further on (the same ball, the card's rounding alone differs), and ours may be no further off than that one:
//       no more texels, no more steps in any channel. (Small: every bit, no way out.)
//   T1c (12-25, after T1 failed in the first two frames, before its own first run) both draws once more, the pixel shader's colour, place and
//       reach taken without interpolation: bit for bit in every frame, no way out. They are equal at a body's corners, yet the game's shader
//       takes them from the triangle's plane, and another triangle rounds them otherwise. No light lost or added = nothing else is left apart.
//   T2  our draws shade at most 80 % (90 before the first night frame) of the pixels the game's do, over the draws in which the game shades a million or more.
//   T3  everything bound for the draw is the game's again after it, and the draw's own arguments are 18 indices, all instances.
//   T4  the depth state drawn with: the test on (nearer or equal), no writes, the game's stencil.
//   T5  a draw that is not the game's light draw as we know it stays as it is, with its reason.
//   Planted, each must change a hundred texels or more (the frames': of T1c's picture, where the right body changes none): a body at the centre's depth, a body of nine tenths of the reach, corners the other
//   way round, no near plane (small alone: the camera stands in no ball of the frames for sure), the depth test the other way round, the
//   stencil's reference one further (frames alone), and in the wiring the instance's colour and place exchanged.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#define RT_LIGHT_LIST 1
#define RENODX_TW_TRACED_GI_FORM

#define main replay_main
#include "test/tw_d3d11_replay/replay.cpp"
#undef main

#include <optional>
#include <utility>

#include "src/games/twattila/torch_body.hpp"

#include "test/tw_draw_arms.hpp"

#include "test/no_dialogs.hpp"

extern "C" {
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace torch_test {

namespace body = twattila::torch_body;
namespace scene = twattila::rt_scene;
using body::Refusal;
using draw_arms::Apart;
using draw_arms::Bound;
using draw_arms::Check;
using draw_arms::Now;
using draw_arms::Picture;
using Arguments = renodx::utils::command_action::DrawIndexedArguments;
using Command = renodx::utils::command_action::CommandContext<Arguments>;
using Layout = scene::internal::PointLightLayout;

constexpr size_t LEAST_TEXELS = 100;  // a planted fault's

static float row_on = 1.f;

// A planted fault: another shader, another depth state or stencil reference after the bind, or another layout before it.
struct Fault {
  std::string name;
  ComPtr<ID3D11VertexShader> shader = nullptr;
  bool other_way = false;       // the depth test
  bool other_reference = false;
  bool exchanged = false;       // colour and place
  bool frames = true;
};

static std::vector<Fault> MakeFaults(const std::string& source) {
  const auto shader = [&](const std::string& line, const std::string& fault) {
    const auto code = Compile(draw_arms::Planted(source, line, fault), "vs_4_0");
    ComPtr<ID3D11VertexShader> made;
    if (code.empty() || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, made.GetAddressOf()))) throw std::runtime_error("a planted shader could not be made");
    return made;
  };
  return {
      {.name = "a body at the centre's depth", .shader = shader("max(centre.z - radius, near_plane)", "max(centre.z, near_plane)")},
      {.name = "a body of nine tenths of the reach", .shader = shader("BALL_REACHES = 1.01f", "BALL_REACHES = .9f")},
      {.name = "corners the other way round", .shader = shader("SIDE_ANGLE = 6.28318531f / 8.f", "SIDE_ANGLE = -6.28318531f / 8.f")},
      {.name = "no near plane", .shader = shader("max(centre.z - radius, near_plane)", "(centre.z - radius)"), .frames = false},
      {.name = "the depth test the other way round", .other_way = true},
      {.name = "the stencil's reference one further", .other_reference = true},
      {.name = "the instance's colour and place exchanged", .exchanged = true},
  };
}

static void DrawNow(const Arguments& arguments) {
  context->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
}

// The light draw bound now with a planted fault, put back after.
static void DrawFault(const Fault& fault, Layout layout, Arguments arguments) {
  if (fault.exchanged) std::swap(layout.colour, layout.position);
  const std::unique_lock lock(body::internal::state.mutex);
  if (body::internal::Bind(context.Get(), layout, &arguments) != Refusal::NONE) throw std::runtime_error("a planted draw was refused");
  if (fault.shader) context->VSSetShader(fault.shader.Get(), nullptr, 0);
  if (fault.other_way || fault.other_reference) {
    ComPtr<ID3D11DepthStencilState> bound;
    UINT reference = 0;
    context->OMGetDepthStencilState(bound.GetAddressOf(), &reference);
    D3D11_DEPTH_STENCIL_DESC desc = {};
    bound->GetDesc(&desc);
    desc.DepthFunc = (fault.other_way ? D3D11_COMPARISON_GREATER : desc.DepthFunc);
    ComPtr<ID3D11DepthStencilState> planted;
    device->CreateDepthStencilState(&desc, planted.GetAddressOf());
    context->OMSetDepthStencilState(planted.Get(), reference + (fault.other_reference ? 1 : 0));
  }
  DrawNow(arguments);
  body::internal::PutBack(context.Get());
}

// The light draw bound now through the add-on's own hook, as command_action runs it: the hook, the draw with its arguments, its end.
struct OursDrawn {
  bool changed = false;
  bool restored = false;
  bool state_right = false;
  Arguments arguments;
  D3D11_QUERY_DATA_PIPELINE_STATISTICS counts = {};
};
static OursDrawn DrawOurs(draw_arms::GameList* list, uint32_t pixel_shader, const Arguments& game) {
  OursDrawn drawn;
  list->Bind(body::BALL_VERTEX_SHADER, pixel_shader);
  Command command = {.cmd_list = list, .arguments = game, .matched_shader_hash = pixel_shader};
  const Bound before = Now();
  const auto result = body::OnLightDraw(command);
  drawn.changed = result.finalize_callback != nullptr;
  drawn.arguments = command.arguments;
  const Bound during = Now();
  if (before.depth_state && during.depth_state) {
    D3D11_DEPTH_STENCIL_DESC theirs = {};
    D3D11_DEPTH_STENCIL_DESC ours = {};
    before.depth_state->GetDesc(&theirs);
    during.depth_state->GetDesc(&ours);
    theirs.DepthEnable = TRUE;
    theirs.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    theirs.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    drawn.state_right = std::memcmp(&theirs, &ours, sizeof(ours)) == 0 && during.stencil_reference == before.stencil_reference;
  }
  drawn.counts = draw_arms::Counted([&] { DrawNow(command.arguments); });
  if (drawn.changed) result.finalize_callback(command, result.post_data);
  drawn.restored = Now() == before;
  return drawn;
}

static void CheckOurs(const std::string& what, const OursDrawn& drawn, const Arguments& game) {
  Check(drawn.changed && drawn.arguments.index_count == body::internal::CORNERS.size() && drawn.arguments.first_index == 0 && drawn.arguments.vertex_offset == 0
            && drawn.arguments.instance_count == game.instance_count && drawn.arguments.first_instance == game.first_instance && drawn.restored,
        "T3 " + what + ": 18 indices, all instances, and the game's state back");
  Check(drawn.state_right, "T4 " + what + ": the depth test on, no writes, the game's stencil");
}

// ------------------------------------------------------------------------------------------------------------------- small

constexpr UINT WIDTH = 1024;
constexpr UINT HEIGHT = 576;
constexpr uint32_t BALLS = 48;    // a draw's
constexpr uint32_t ROUNDS = 40;

struct Light {
  std::array<float, 4> colour = {};
  std::array<float, 4> place = {};  // and its reach
};
static_assert(sizeof(Light) == 32);

// The shaders' camera_VS_PS as far as they read it: c1 to c4 the view's rows, c5 to c8 the projection's.
using Camera = std::array<std::array<float, 4>, 13>;

constexpr const char* CAMERA_HLSL = "cbuffer Camera : register(b0) { float4 view_rows[4] : packoffset(c1); float4 projection_rows[4] : packoffset(c5); };";

// Rejects what is past the reach by its light alone, exactly 0 there, as the game's.
constexpr const char* LIGHT_PIXELS =
    "Texture2D<float> depth : register(t3);"
    "float4 main(float4 at : SV_Position, nointerpolation float4 place : TEXCOORD0, nointerpolation float4 colour : POSITION1, nointerpolation float4 light : POSITION2)"
    " : SV_Target {"
    " const float z = projection_rows[2].w / (depth.Load(int3(at.xy, 0)) - projection_rows[2].z);"
    " const float2 screen = float2((at.x / 1024.f * 2.f) - 1.f, 1.f - (at.y / 576.f * 2.f));"
    " const float3 lit = float3((screen.x - projection_rows[0].z) / projection_rows[0].x, (screen.y - projection_rows[1].z) / projection_rows[1].y, 1.f) * z;"
    " const float3 centre = float3(dot(view_rows[0], place), dot(view_rows[1], place), dot(view_rows[2], place));"
    " return float4(colour.xyz * saturate(1.f - (length(lit - centre) / light.w)), 0.f); }";
// Each light over the whole screen: the truth no body can cut.
constexpr const char* WHOLE_SCREEN =
    "void main(uint vertex : SV_VertexID, float4 colour : POSITION1, float4 light : POSITION2, out float4 position : SV_Position, out float4 place : TEXCOORD0,"
    " out float4 colour_out : POSITION1, out float4 light_out : POSITION2) {"
    " position = float4(vertex == 1 ? 3.f : -1.f, vertex == 2 ? -3.f : 1.f, 0.f, 1.f); place = float4(light.xyz, 1.f); colour_out = colour; light_out = light; }";
// The scene: blocks of 1, 3 or 9 pixels at 1.2 to 400 m.
constexpr const char* SCENE_DEPTH =
    "float main(float4 at : SV_Position) : SV_Depth {"
    " const uint2 pixel = uint2(at.xy); const uint size = (pixel.y / 64) % 3 == 0 ? 1 : ((pixel.y / 64) % 3 == 1 ? 3 : 9);"
    " uint2 block = pixel / size; uint hash = (block.x * 1664525u) ^ (block.y * 22695477u) ^ (size * 7919u); hash = (hash ^ (hash >> 15)) * 2246822519u; hash ^= hash >> 13;"
    " const float z = 1.2f * exp((hash & 0xFFFFu) / 65535.f * log(400.f / 1.2f));"
    " return projection_rows[2].z + (projection_rows[2].w / z); }";

struct Small {
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> lights;
  ComPtr<ID3D11Buffer> indices;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_write;
  ComPtr<ID3D11DepthStencilView> depth_read;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11VertexShader> whole_screen;
  ComPtr<ID3D11PixelShader> light_pixels;
  ComPtr<ID3D11PixelShader> scene_depth;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11RasterizerState> cull_front;
  ComPtr<ID3D11RasterizerState> cull_none;
  ComPtr<ID3D11DepthStencilState> game_state;
  ComPtr<ID3D11DepthStencilState> fill_state;
  ComPtr<ID3D11BlendState> add;
};

static Small MakeSmall() {
  Small stage;
  const std::string camera = CAMERA_HLSL;
  const auto whole = Compile(WHOLE_SCREEN, "vs_4_0");
  const auto pixels = Compile(camera + LIGHT_PIXELS, "ps_4_0");
  const auto depth = Compile(camera + SCENE_DEPTH, "ps_4_0");
  const std::array<D3D11_INPUT_ELEMENT_DESC, 2> elements = {{
      {.SemanticName = "POSITION", .SemanticIndex = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 1, .AlignedByteOffset = 0,
       .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
      {.SemanticName = "POSITION", .SemanticIndex = 2, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 1, .AlignedByteOffset = 16,
       .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
  }};
  D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                               .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  D3D11_DEPTH_STENCIL_VIEW_DESC depth_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC read_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                     .Texture2D = {.MipLevels = 1}};
  bool made = !whole.empty() && !pixels.empty() && !depth.empty()
              && SUCCEEDED(device->CreateVertexShader(whole.data(), whole.size(), nullptr, stage.whole_screen.GetAddressOf()))
              && SUCCEEDED(device->CreatePixelShader(pixels.data(), pixels.size(), nullptr, stage.light_pixels.GetAddressOf()))
              && SUCCEEDED(device->CreatePixelShader(depth.data(), depth.size(), nullptr, stage.scene_depth.GetAddressOf()))
              && SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), whole.data(), whole.size(), stage.layout.GetAddressOf()))
              && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, stage.depth.GetAddressOf()))
              && SUCCEEDED(device->CreateDepthStencilView(stage.depth.Get(), &depth_desc, stage.depth_write.GetAddressOf()))
              && SUCCEEDED(device->CreateShaderResourceView(stage.depth.Get(), &read_desc, stage.depth_view.GetAddressOf()));
  depth_desc.Flags = D3D11_DSV_READ_ONLY_DEPTH;
  desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
  desc.BindFlags = D3D11_BIND_RENDER_TARGET;
  made = made && SUCCEEDED(device->CreateDepthStencilView(stage.depth.Get(), &depth_desc, stage.depth_read.GetAddressOf()))
         && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, stage.target.GetAddressOf()))
         && SUCCEEDED(device->CreateRenderTargetView(stage.target.Get(), nullptr, stage.target_view.GetAddressOf()));
  // The game's own states at its light draws (recorded).
  D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_FRONT, .DepthClipEnable = TRUE};
  made = made && SUCCEEDED(device->CreateRasterizerState(&raster, stage.cull_front.GetAddressOf()));
  raster.CullMode = D3D11_CULL_NONE;
  D3D11_DEPTH_STENCIL_DESC state = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS, .StencilEnable = TRUE,
                                    .StencilReadMask = 3, .StencilWriteMask = 1};
  state.FrontFace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = D3D11_STENCIL_OP_KEEP,
                     .StencilFunc = D3D11_COMPARISON_EQUAL};
  state.BackFace = state.FrontFace;
  made = made && SUCCEEDED(device->CreateRasterizerState(&raster, stage.cull_none.GetAddressOf()))
         && SUCCEEDED(device->CreateDepthStencilState(&state, stage.game_state.GetAddressOf()));
  state.DepthEnable = TRUE;
  state.DepthFunc = D3D11_COMPARISON_ALWAYS;
  state.StencilEnable = FALSE;
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                           .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = 7};
  made = made && SUCCEEDED(device->CreateDepthStencilState(&state, stage.fill_state.GetAddressOf())) && SUCCEEDED(device->CreateBlendState(&blend, stage.add.GetAddressOf()));
  if (!made) throw std::runtime_error("the small scene could not be made");
  stage.camera = draw_arms::MakeBuffer(Camera().data(), sizeof(Camera), D3D11_BIND_CONSTANT_BUFFER);
  stage.lights = draw_arms::MakeBuffer(std::array<Light, BALLS>().data(), sizeof(Light) * BALLS, D3D11_BIND_VERTEX_BUFFER);
  constexpr std::array<uint16_t, 3> INDICES = {0, 1, 2};  // the game's ball in name: our draw reads none of it
  stage.indices = draw_arms::MakeBuffer(INDICES.data(), sizeof(INDICES), D3D11_BIND_INDEX_BUFFER);
  scene::internal::point_light_layouts[reinterpret_cast<uintptr_t>(stage.layout.Get())] = {{.semantic_index = 1, .slot = 1, .offset = 0},
                                                                                            {.semantic_index = 2, .slot = 1, .offset = 16}};
  return stage;
}

static float Between(std::mt19937* random, float low, float high) {
  return low + ((high - low) * (static_cast<float>((*random)() & 0xFFFFFFu) / 16777215.f));
}

struct Round {
  Camera camera = {};
  std::array<Light, BALLS> lights;
};
static Round MakeRound(uint32_t seed) {
  Round round;
  std::mt19937 random(seed);
  // A camera anywhere, its picture moved by up to half a pixel, near plane 1 m.
  const float turn = Between(&random, 0.f, 6.28f);
  const float tilt = Between(&random, -1.2f, 1.2f);
  const std::array<float, 3> eye = {Between(&random, -900.f, 900.f), Between(&random, 0.f, 200.f), Between(&random, -900.f, 900.f)};
  const std::array<std::array<float, 3>, 3> axes = {{{std::cos(turn), 0.f, -std::sin(turn)},
                                                     {std::sin(turn) * std::sin(tilt), std::cos(tilt), std::cos(turn) * std::sin(tilt)},
                                                     {std::sin(turn) * std::cos(tilt), -std::sin(tilt), std::cos(turn) * std::cos(tilt)}}};
  for (size_t row = 0; row < 3; ++row) {
    const auto& axis = axes[row];
    round.camera[1 + row] = {axis[0], axis[1], axis[2], -((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2]))};
  }
  round.camera[4] = {0.f, 0.f, 0.f, 1.f};
  constexpr float NEAR_PLANE = 1.f;
  constexpr float FAR_PLANE = 3000.f;
  constexpr float DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  round.camera[5] = {1.2f, 0.f, Between(&random, -1.f, 1.f) / WIDTH, 0.f};
  round.camera[6] = {0.f, 1.2f * WIDTH / HEIGHT, Between(&random, -1.f, 1.f) / HEIGHT, 0.f};
  round.camera[7] = {0.f, 0.f, DEPTH_SCALE, -NEAR_PLANE * DEPTH_SCALE};
  round.camera[8] = {0.f, 0.f, 1.f, 0.f};
  for (size_t index = 0; index < round.lights.size(); ++index) {
    std::array<float, 3> centre = {};
    float reach = 0.f;
    switch (index % 6) {
      case 0:  // over the near plane
        centre = {Between(&random, -4.f, 4.f), Between(&random, -3.f, 3.f), Between(&random, -4.f, 4.f)};
        reach = Between(&random, 1.f, 9.f);
        break;
      case 1:  // round the eye
        reach = Between(&random, 2.f, 25.f);
        centre = {Between(&random, -.5f, .5f) * reach, Between(&random, -.5f, .5f) * reach, Between(&random, -.5f, .5f) * reach};
        break;
      case 2:  // behind
        reach = Between(&random, 1.f, 18.f);
        centre = {Between(&random, -9.f, 9.f), Between(&random, -9.f, 9.f), -20.f};
        break;
      case 3:  // small
        centre[2] = Between(&random, 5.f, 80.f);
        centre[0] = Between(&random, -.8f, .8f) * centre[2];
        centre[1] = Between(&random, -.5f, .5f) * centre[2];
        reach = Between(&random, .02f, .5f);
        break;
      default:
        centre[2] = Between(&random, 2.f, 300.f);
        centre[0] = Between(&random, -1.f, 1.f) * centre[2];
        centre[1] = Between(&random, -.7f, .7f) * centre[2];
        reach = Between(&random, .1f, .6f) * centre[2];
        break;
    }
    auto& light = round.lights[index];
    for (size_t axis = 0; axis < 3; ++axis) {
      light.place[axis] = eye[axis] + (axes[0][axis] * centre[0]) + (axes[1][axis] * centre[1]) + (axes[2][axis] * centre[2]);
      light.colour[axis] = Between(&random, .05f, 4.f);
    }
    light.place[3] = reach;
  }
  return round;
}

// The game's light draw of the small scene, bound.
static void BindLights(const Small& stage) {
  constexpr UINT STRIDE = sizeof(Light);
  constexpr UINT OFFSET = 0;
  const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
  context->ClearState();
  context->RSSetViewports(1, &viewport);
  context->IASetInputLayout(stage.layout.Get());
  context->IASetVertexBuffers(1, 1, stage.lights.GetAddressOf(), &STRIDE, &OFFSET);
  context->IASetIndexBuffer(stage.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(stage.whole_screen.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, stage.camera.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, stage.camera.GetAddressOf());
  context->PSSetShader(stage.light_pixels.Get(), nullptr, 0);
  context->RSSetState(stage.cull_front.Get());
  context->OMSetBlendState(stage.add.Get(), nullptr, UINT_MAX);
  context->OMSetDepthStencilState(stage.game_state.Get(), 1);
  context->OMSetRenderTargets(1, stage.target_view.GetAddressOf(), stage.depth_read.Get());
  context->PSSetShaderResources(3, 1, stage.depth_view.GetAddressOf());
}

static void FillDepth(const Small& stage) {
  const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
  context->ClearState();
  context->ClearDepthStencilView(stage.depth_write.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 1);
  context->RSSetViewports(1, &viewport);
  context->RSSetState(stage.cull_none.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(stage.whole_screen.Get(), nullptr, 0);
  context->PSSetShader(stage.scene_depth.Get(), nullptr, 0);
  context->PSSetConstantBuffers(0, 1, stage.camera.GetAddressOf());
  context->OMSetDepthStencilState(stage.fill_state.Get(), 0);
  context->OMSetRenderTargets(0, nullptr, stage.depth_write.Get());
  context->IASetInputLayout(stage.layout.Get());
  constexpr UINT STRIDE = sizeof(Light);
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(1, 1, stage.lights.GetAddressOf(), &STRIDE, &OFFSET);
  context->Draw(3, 0);
}

static int SmallScene(const std::string& source) {
  const auto stage = MakeSmall();
  const auto faults = MakeFaults(source);
  draw_arms::GameList list;
  constexpr std::array<float, 4> BLACK = {};
  constexpr Arguments GAME = {.index_count = 3, .instance_count = BALLS};
  size_t apart = 0;
  size_t lit = 0;
  size_t rounds_right = 0;
  uint64_t whole_pixels = 0;
  uint64_t our_pixels = 0;
  bool put_back = true;
  std::vector<size_t> planted(faults.size());
  for (uint32_t seed = 0; seed < ROUNDS; ++seed) {
    const Round round = MakeRound(seed + 1);
    context->UpdateSubresource(stage.camera.Get(), 0, nullptr, round.camera.data(), 0, 0);
    context->UpdateSubresource(stage.lights.Get(), 0, nullptr, round.lights.data(), 0, 0);
    FillDepth(stage);
    const Picture depth = draw_arms::ReadPicture(stage.depth.Get());
    BindLights(stage);
    context->ClearRenderTargetView(stage.target_view.Get(), BLACK.data());
    context->RSSetState(stage.cull_none.Get());
    whole_pixels += draw_arms::Counted([] { context->DrawInstanced(3, BALLS, 0, 0); }).PSInvocations;
    const Picture truth = draw_arms::ReadPicture(stage.target.Get());
    context->RSSetState(stage.cull_front.Get());
    context->ClearRenderTargetView(stage.target_view.Get(), BLACK.data());
    const OursDrawn ours = DrawOurs(&list, scene::POINT_LIGHT_SHADERS[0], GAME);
    const Picture ours_picture = draw_arms::ReadPicture(stage.target.Get());
    our_pixels += ours.counts.PSInvocations;
    put_back = put_back && ours.changed && ours.restored && ours.state_right;
    const Apart difference = draw_arms::Compare(truth, ours_picture);
    if (difference.texels != 0) std::printf("  round %u: %zu texels apart, %u steps at most\n", seed + 1, difference.texels, difference.steps);
    apart += difference.texels;
    rounds_right += (difference.texels == 0 ? 1 : 0);
    lit += draw_arms::Compare(truth, {.format = truth.format, .width = truth.width, .bytes = std::vector<uint8_t>(truth.bytes.size())}).texels;
    Check(draw_arms::Compare(depth, draw_arms::ReadPicture(stage.depth.Get())).texels == 0, std::format("round {}: the depth and the stencil are as they were", seed + 1));
    for (size_t index = 0; index < faults.size(); ++index) {
      if (faults[index].other_reference) continue;  // the whole screen has one stencil here
      context->ClearRenderTargetView(stage.target_view.Get(), BLACK.data());
      DrawFault(faults[index], {.slot = 1, .colour = 0, .position = 16}, GAME);
      planted[index] += draw_arms::Compare(truth, draw_arms::ReadPicture(stage.target.Get())).texels;
    }
    if (seed == 0) CheckOurs("small", ours, GAME);
  }
  constexpr size_t TEXELS = size_t{WIDTH} * HEIGHT * ROUNDS;
  Check(lit * 10 >= TEXELS, "the small scenes are lit", std::format("{} of {} texels", lit, TEXELS));
  Check(apart == 0, "T1 small: every light at every pixel, bit for bit", std::format("{} of {} rounds, {} texels apart", rounds_right, ROUNDS, apart));
  Check(put_back, "T3 T4 small: the state right and back in every round");
  std::printf("  %llu pixels shaded, the whole screens %llu\n", our_pixels, whole_pixels);
  for (size_t index = 0; index < faults.size(); ++index) {
    if (faults[index].other_reference) continue;
    Check(planted[index] >= LEAST_TEXELS, "PLANTED " + faults[index].name + " must be found", std::format("{} texels apart", planted[index]));
  }

  // T5: what is not the game's light draw.
  const auto refused = [&](const char* what, Refusal expected, const std::function<void()>& change) {
    BindLights(stage);
    change();
    const Bound before = Now();
    Arguments arguments = GAME;
    Refusal got = Refusal::LAYOUT;
    if (const auto layout = scene::internal::BoundLightLayout(context.Get(), scene::POINT_LIGHTS); layout.has_value()) {
      const std::unique_lock lock(body::internal::state.mutex);
      got = body::internal::Bind(context.Get(), *layout, &arguments);
    }
    Check(got == expected && Now() == before && arguments.index_count == GAME.index_count, std::string("T5 ") + what,
          std::string(body::internal::REFUSALS[static_cast<size_t>(got)]));
  };
  D3D11_DEPTH_STENCIL_DESC desc = {};
  stage.game_state->GetDesc(&desc);
  const auto state_with = [&](const std::function<void(D3D11_DEPTH_STENCIL_DESC* desc)>& change) {
    D3D11_DEPTH_STENCIL_DESC changed = desc;
    change(&changed);
    ComPtr<ID3D11DepthStencilState> made;
    device->CreateDepthStencilState(&changed, made.GetAddressOf());
    return made;
  };
  const auto tested = state_with([](auto* changed) { changed->DepthEnable = TRUE; });
  const auto stencil_written = state_with([](auto* changed) { changed->BackFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE; });
  const auto other = draw_arms::Kept(stage.depth.Get());
  ComPtr<ID3D11DepthStencilView> other_view;
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC OTHER = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  device->CreateDepthStencilView(other.Get(), &OTHER, other_view.GetAddressOf());
  refused("another input layout", Refusal::LAYOUT, [] { context->IASetInputLayout(nullptr); });
  refused("a strip", Refusal::TOPOLOGY, [] { context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); });
  refused("both faces drawn", Refusal::RASTERIZER, [&] { context->RSSetState(stage.cull_none.Get()); });
  refused("the default rasterizer state", Refusal::RASTERIZER, [] { context->RSSetState(nullptr); });
  refused("a depth test of the game's own", Refusal::DEPTH_STATE, [&] { context->OMSetDepthStencilState(tested.Get(), 1); });
  refused("a stencil that is written", Refusal::DEPTH_STATE, [&] { context->OMSetDepthStencilState(stencil_written.Get(), 1); });
  refused("no depth-stencil state", Refusal::DEPTH_STATE, [] { context->OMSetDepthStencilState(nullptr, 0); });
  refused("another depth", Refusal::OTHER_DEPTH, [&] { context->OMSetRenderTargets(1, stage.target_view.GetAddressOf(), other_view.Get()); });
  refused("no depth", Refusal::OTHER_DEPTH, [&] { context->OMSetRenderTargets(1, stage.target_view.GetAddressOf(), nullptr); });
  refused("a shader of ours that could not be made", Refusal::OBJECTS, [] {
    const std::unique_lock lock(body::internal::state.mutex);
    body::internal::state.objects.vertex_shader.Reset();
  });
  {
    const std::unique_lock lock(body::internal::state.mutex);
    body::internal::state.objects = {};
  }
  // Another vertex shader, and the row off: the hook leaves the draw alone.
  BindLights(stage);
  const Bound before = Now();
  for (const bool off : {false, true}) {
    list.Bind(off ? body::BALL_VERTEX_SHADER : 0x12345678u, scene::POINT_LIGHT_SHADERS[0]);
    row_on = (off ? 0.f : 1.f);
    Command command = {.cmd_list = &list, .arguments = GAME, .matched_shader_hash = scene::POINT_LIGHT_SHADERS[0]};
    const auto result = body::OnLightDraw(command);
    Check(result.finalize_callback == nullptr && command.arguments.index_count == GAME.index_count && Now() == before,
          (off ? "T5 the row off" : "T5 another vertex shader"));
  }
  row_on = 1.f;
  Check(DrawOurs(&list, scene::POINT_LIGHT_SHADERS[0], GAME).changed, "and the game's draw after them is ours again");
  return failures;
}

// ----------------------------------------------------------------------------------------------------------------- frames

// The pixel shader of a recorded draw with its interpolated inputs declared constant (dcl_input_ps, D3D10_SB_INTERPOLATION_MODE), its position as it is.
static ComPtr<ID3D11PixelShader> WithoutInterpolation(std::span<const uint8_t> code) {
  constexpr uint32_t MODE = 0xFu << 11;
  constexpr uint32_t CONSTANT = 1u << 11;
  constexpr uint32_t LINEAR = 2u << 11;
  namespace dxbc = twattila::dxbc;
  dxbc::Program program = dxbc::Read(code);
  size_t changed = 0;
  for (size_t at = 2, length = 0; at < program.tokens.size() && (length = dxbc::Length(program.tokens, at)) != 0; at += length) {
    uint32_t& token = program.tokens[at];
    if ((token & 0x7FF) != dxbc::OP_DCL_INPUT_PS || (token & MODE) != LINEAR) continue;
    token = (token & ~MODE) | CONSTANT;
    ++changed;
  }
  ComPtr<ID3D11PixelShader> made;
  if (changed == 0) throw std::runtime_error("a light shader without an interpolated input");
  const auto patched = dxbc::Write(code, program);
  if (FAILED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, made.GetAddressOf()))) throw std::runtime_error("a light shader without interpolation could not be made");
  return made;
}

// How many channels of an R11G11B10 picture are darker and brighter than `theirs`.
static std::string Direction(const Picture& theirs, const Picture& ours) {
  if (theirs.format != DXGI_FORMAT_R11G11B10_FLOAT) return "another format";
  size_t darker = 0;
  size_t brighter = 0;
  for (size_t at = 0; at < theirs.bytes.size(); at += 4) {
    std::array<uint32_t, 2> words = {};
    std::memcpy(&words[0], &theirs.bytes[at], 4);
    std::memcpy(&words[1], &ours.bytes[at], 4);
    for (const auto& [shift, mask] : {std::pair{0u, 0x7FFu}, std::pair{11u, 0x7FFu}, std::pair{22u, 0x3FFu}}) {
      const uint32_t first = (words[0] >> shift) & mask;
      const uint32_t second = (words[1] >> shift) & mask;
      darker += (second < first ? 1 : 0);
      brighter += (second > first ? 1 : 0);
    }
  }
  return std::format("{} channels darker, {} brighter", darker, brighter);
}

static int JudgeFrame(const std::string& source, const fs::path& folder) {
  Frame frame;
  const auto torches = [](const json& event) { return draw_arms::EventShader(event, "vs") == body::BALL_VERTEX_SHADER; };
  if (!draw_arms::LoadUntil(folder, torches, &frame)) {
    std::printf("%s: no \"draws\" frame with a torch draw\n", folder.string().c_str());
    return 2;
  }
  const auto faults = MakeFaults(source);
  std::vector<size_t> planted(faults.size());
  draw_arms::GameList list;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11Texture2D> before;
  uint64_t game_pixels = 0;
  uint64_t our_pixels = 0;
  size_t draws_judged = 0;
  const draws::Outcome outcome = draws::Replay(
      &frame,
      {.before =
           [&](const json& event, draws::Outcome*) {
             if (!torches(event)) return;
             target = draw_arms::TextureOf(Now().target.Get());
             if (!target) throw std::runtime_error("a torch draw without a target");
             before = draw_arms::Kept(target.Get());
           },
       .after =
           [&](const json& event, draws::Outcome*) {
             if (!torches(event)) return;
             ++draws_judged;
             const auto theirs_kept = draw_arms::Kept(target.Get());
             const Picture theirs = draw_arms::ReadPicture(target.Get());
             const json& draw = event["host"]["draw"];
             const Arguments game = {.index_count = draw["index_count"], .instance_count = draw["instance_count"], .first_index = draw["first_index"],
                                     .vertex_offset = draw["vertex_offset"], .first_instance = draw["first_instance"]};
             const uint32_t pixel_shader = draw_arms::EventShader(event, "ps");
             const std::string what = std::format("event {} ({:08X}, {} lights)", event["index"].get<int>(), pixel_shader, game.instance_count);
             // The input layout as ReShade told the add-on of it.
             std::vector<scene::internal::InputPosition> positions;
             for (const auto& element : event["host"]["ia"]["layout"]) {
               if (element["semantic"] == "POSITION" && element["index"] != 0) {
                 positions.push_back({.semantic_index = element["index"], .slot = element["slot"], .offset = element["offset"]});
               }
             }
             const Bound bound = Now();
             scene::internal::point_light_layouts[reinterpret_cast<uintptr_t>(bound.layout.Get())] = positions;

             context->CopyResource(target.Get(), before.Get());
             const uint64_t shaded = draw_arms::Counted([&] { DrawNow(game); }).PSInvocations;
             Check(draw_arms::Compare(theirs, draw_arms::ReadPicture(target.Get())).texels == 0, what + ": the game's draw again is itself");
             context->CopyResource(target.Get(), before.Get());
             const Picture dark = draw_arms::ReadPicture(target.Get());
             const OursDrawn ours = DrawOurs(&list, pixel_shader, game);
             const Picture ours_picture = draw_arms::ReadPicture(target.Get());
             const Apart apart = draw_arms::Compare(theirs, ours_picture);
             CheckOurs(what, ours, game);
             std::printf("  %s: %zu texels lit; %llu pixels shaded, the game %llu; %llu triangles, the game %llu\n", what.c_str(), draw_arms::Compare(theirs, dark).texels,
                         ours.counts.PSInvocations, shaded, ours.counts.IAPrimitives, uint64_t{game.index_count / 3} * game.instance_count);
             if (apart.texels == 0) {
               Check(true, "T1 " + what + ": the light is the game's, bit for bit");
             } else {
               // The same ball, each triangle begun at its next corner.
               const bool wide = bound.index_format == DXGI_FORMAT_R32_UINT;
               const auto bytes = draw_arms::ReadBuffer(bound.indices.Get());
               std::vector<uint32_t> turned(game.index_count);
               for (size_t index = 0; index < turned.size(); ++index) {
                 const size_t from = game.first_index + (index - (index % 3)) + ((index + 1) % 3);
                 std::memcpy(&turned[index], &bytes.at(bound.index_offset + (from * (wide ? 4 : 2))), (wide ? 4 : 2));
               }
               const auto turned_buffer = draw_arms::MakeBuffer(turned.data(), turned.size() * sizeof(uint32_t), D3D11_BIND_INDEX_BUFFER);
               context->CopyResource(target.Get(), before.Get());
               context->IASetIndexBuffer(turned_buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
               context->DrawIndexedInstanced(game.index_count, game.instance_count, 0, game.vertex_offset, game.first_instance);
               context->IASetIndexBuffer(bound.indices.Get(), bound.index_format, bound.index_offset);
               const Apart own = draw_arms::Compare(theirs, draw_arms::ReadPicture(target.Get()));
               Check(apart.texels <= own.texels && apart.steps <= own.steps, "T1 " + what + ": no further off than the game's ball with its triangles begun elsewhere",
                     std::format("{} texels, {} steps at most, {}; that one {} texels, {} steps", apart.texels, apart.steps, Direction(theirs, ours_picture), own.texels, own.steps));
             }
             const auto constant = WithoutInterpolation(frame.copies[event["host"]["ps"]["shader"].get<size_t>()].subresources[0].data);
             context->PSSetShader(constant.Get(), nullptr, 0);
             context->CopyResource(target.Get(), before.Get());
             DrawNow(game);
             const Picture theirs_constant = draw_arms::ReadPicture(target.Get());
             context->CopyResource(target.Get(), before.Get());
             DrawOurs(&list, pixel_shader, game);
             const Picture ours_constant = draw_arms::ReadPicture(target.Get());
             const Apart constant_apart = draw_arms::Compare(theirs_constant, ours_constant);
             for (const auto& [name, picture] : {std::pair{"the game's own ball", &theirs}, std::pair{"our body", &ours_picture}}) {
               const Apart rounding = draw_arms::Compare(*picture, theirs_constant);
               std::printf("  %s: %s with and without interpolation: %zu texels apart, %u steps at most, %s\n", what.c_str(), name, rounding.texels, rounding.steps,
                           Direction(theirs_constant, *picture).c_str());
             }
             Check(constant_apart.texels == 0 && draw_arms::Compare(theirs_constant, dark).texels != 0, "T1c " + what + ": without interpolation the light is the game's, bit for bit",
                   std::format("{} texels, {} steps at most, {}", constant_apart.texels, constant_apart.steps, Direction(theirs_constant, ours_constant)));
             if (shaded >= 1'000'000) {
               game_pixels += shaded;
               our_pixels += ours.counts.PSInvocations;
               for (size_t index = 0; index < faults.size(); ++index) {
                 if (!faults[index].frames) continue;
                 context->CopyResource(target.Get(), before.Get());
                 const auto layout = scene::internal::BoundLightLayout(context.Get(), scene::POINT_LIGHTS);
                 DrawFault(faults[index], layout.value(), game);
                 planted[index] += draw_arms::Compare(theirs_constant, draw_arms::ReadPicture(target.Get())).texels;
               }
             }
             context->PSSetShader(bound.pixel_shader.Get(), nullptr, 0);
             context->CopyResource(target.Get(), theirs_kept.Get());
           }});
  for (const auto& note : outcome.notes) std::printf("  %s\n", note.c_str());
  Check(outcome.refused == 0 && draws_judged != 0, "the frame's draws were made again",
        std::format("{} draws, {} not bound, {} torch draws; {} of {} copies not as recorded", outcome.drawn, outcome.refused, draws_judged, outcome.different, outcome.compared));
  if (game_pixels == 0) {
    std::printf("NOT JUDGED T2 and the planted faults: no torch draw here shades a million pixels\n");
    return failures;
  }
  Check(our_pixels * 10 <= game_pixels * 8, "T2 at most 80 % of the game's pixels shaded", std::format("{:.1f} %", 100.0 * static_cast<double>(our_pixels) / static_cast<double>(game_pixels)));
  for (size_t index = 0; index < faults.size(); ++index) {
    if (faults[index].frames) {
      Check(planted[index] >= LEAST_TEXELS, "PLANTED " + faults[index].name + " must be found", std::format("{} texels apart", planted[index]));
    }
  }
  return failures;
}

}  // namespace torch_test

int main(int argc, char** argv) try {
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  const bool small_part = arguments.size() == 3 && arguments[2] == "--small";
  if (arguments.size() < 3 || arguments[0] != "--shader" || (!small_part && (arguments.size() != 4 || arguments[2] != "--frame"))) {
    std::printf("torch_body.exe --shader <torch_body.vs_4_0.hlsl> (--small | --frame <folder>)\n");
    return 2;
  }
  if (!draw_arms::OpenDevice()) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  twattila::torch_body::internal::row = &torch_test::row_on;
  const auto file = ReadFile(arguments[1]);
  const std::string source(file.begin(), file.end());
  const int code = (small_part ? torch_test::SmallScene(source) : torch_test::JudgeFrame(source, arguments[3]));
  if (code == 2 && failures == 0) return 2;
  std::printf("TW TORCH BODY %s: %s (%d failures, %.1f GB at most)\n", arguments[2].c_str(), (code == 0 ? "PASS" : "FAILED"), failures, tw_test::PrivateGb(true));
  return code == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAIL %s\n", error.what());
  return 1;
}
