/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The objects' motion at the rays' trace in Tales of Arise and Expeditions: Rome (talesofarise_dlss/trace_motion.hpp, R-2721),
 * on the graphics card with each game's own prepare shader and View rows: a moving square of the velocity target over a
 * scene under a zooming, panning, jittered camera, the render pixels at the top-left of larger textures.
 *  V1   the first trace: no frame before it, the helper keeps the camera's motion, nothing written.
 *  V2   the next: the square's motion is minus its velocity in pixels, every other render pixel's the camera's (made here in
 *       clip space, not with the shader's pixel jitter), nothing outside the render pixels; the game's compute state kept.
 *  V3   the frame's second request: true, not written again.
 *  V4   velocity not cleared since the last present: false, nothing written.
 *  V5   a camera cut, also asked twice in its frame: false; the frame after it: true.
 *  V6   cleared textures of another size or format beside it: still true.
 *  V7   two textures that could be it: false.
 *  V8   a frame without a trace: that frame and the next false, the one after true.
 *  V9   a still camera without jitter, its own previous one: true.
 *  V10  a paused world: its first frame has the last running frame's motion, true; then its previous camera is not the last
 *       trace's: false.
 *  V11  the game's own frame trace says that the motion was written.
 *  V12  the games' callers: their rows, the note before the trace, the hooks (by their source lines; a line left out fails).
 * Run by run.ps1, which also plants faults in a copy of the header; its argument is the repository's root.
 */

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <trace_motion.hpp>

extern "C" __declspec(dllexport) const char* const NAME = "UE velocity test";

namespace {

using Microsoft::WRL::ComPtr;
namespace trace_motion = talesofarise::dlss::trace_motion;

constexpr UINT WIDTH = 128;
constexpr UINT HEIGHT = 72;
constexpr std::array<UINT, 2> RENDER = {100, 60};
constexpr float UNTOUCHED = 777.f;
constexpr std::array<UINT, 4> SQUARE = {20, 12, 44, 36};  // left, top, right, bottom
constexpr std::array<float, 2> SQUARE_VELOCITY = {0.11f, -0.07f};  // this frame's NDC minus last frame's
constexpr std::array<float, 2> JITTER = {0.0084f, -0.0131f};  // NDC: 0.42 and 0.39 pixels
constexpr std::array<std::array<float, 4>, 4> CLIP_TO_PREVIOUS = {{
    {1.25f, 0.f, 0.f, 0.f},
    {0.f, 0.8f, 0.f, 0.f},
    {0.3f, -0.2f, 0.f, 0.f},
    {0.02f, 0.05f, 0.f, 1.f},
}};

struct Game {
  std::string name;
  std::string shader;
  trace_motion::ViewRows rows;
  std::string prefix;  // of its calls
};

void Check(HRESULT result) {
  if (FAILED(result)) throw std::runtime_error("D3D11 call failed: " + std::to_string(static_cast<uint32_t>(result)));
}

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("not found: " + path.string());
  std::string text((std::istreambuf_iterator<char>(file)), {});
  std::erase(text, '\r');
  return text;
}

int failures = 0;
void Expect(bool passed, const std::string& bar, const std::string& what) {
  std::cout << (passed ? "ok   " : "FAIL ") << bar << " " << what << "\n";
  failures += passed ? 0 : 1;
}

float SceneDepth(UINT x, UINT y) {
  return 0.1f + (0.5f * static_cast<float>(x) / WIDTH) + (0.3f * static_cast<float>(y) / HEIGHT);
}

bool InSquare(UINT x, UINT y) {
  return x >= SQUARE[0] && x < SQUARE[2] && y >= SQUARE[1] && y < SQUARE[3];
}

struct Card {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;

  ComPtr<ID3D11Texture2D> Texture(DXGI_FORMAT format, UINT width, UINT height, UINT bind, const void* texels, UINT texel_bytes) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * texel_bytes};
    ComPtr<ID3D11Texture2D> texture;
    Check(device->CreateTexture2D(&desc, (texels == nullptr ? nullptr : &data), texture.GetAddressOf()));
    return texture;
  }

  // As ReShade tells the add-on of the game's clear (the test's pictures stay: nothing is cleared).
  void Clear(ID3D11Texture2D* texture) const {
    ComPtr<ID3D11RenderTargetView> target;
    Check(device->CreateRenderTargetView(texture, nullptr, target.GetAddressOf()));
    trace_motion::internal::OnClearRenderTargetView(nullptr, {reinterpret_cast<uint64_t>(target.Get())}, nullptr, 0, nullptr);
  }

  std::vector<std::array<float, 2>> Read(ID3D11Texture2D* texture) const {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
    context->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
    std::vector<std::array<float, 2>> texels(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(&texels[size_t{y} * WIDTH], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH * sizeof(texels[0]));
    }
    context->Unmap(staging.Get(), 0);
    return texels;
  }
};

// V12: a game's caller by its source lines, `text`.
bool CallerRight(const std::string& text, const Game& game) {
  const auto once = [&text](const std::string& line) {
    const size_t at = text.find(line);
    return at != std::string::npos && text.find(line, at + 1) == std::string::npos;
  };
  const std::string note = game.prefix + "trace_motion::Note(";
  const bool hooked = once("  " + game.prefix + "trace_motion::Install(__" + game.shader + ");\n")
                      && once("  " + game.prefix + "trace_motion::Uninstall();\n") && once("  " + game.prefix + "trace_motion::NextFrame();\n")
                      && once("  " + game.prefix + "trace_motion::Release(device);\n");
  const bool rows = once(".translated_world_to_clip = " + std::to_string(game.rows.translated_world_to_clip) + ",\n")
                    && (once(".pre_view_translation = " + std::to_string(game.rows.pre_view_translation) + ",\n")
                        || (once(".pre_view_translation = VIEW_PRE_VIEW_TRANSLATION,\n")
                            && once("constexpr uint32_t VIEW_PRE_VIEW_TRANSLATION = " + std::to_string(game.rows.pre_view_translation) + ";\n")))
                    && once(".previous_translated_world_to_clip = " + std::to_string(game.rows.previous_translated_world_to_clip) + ",\n")
                    && once(".previous_pre_view_translation = " + std::to_string(game.rows.previous_pre_view_translation) + ",\n")
                    && once(".clip_to_previous_clip = " + std::to_string(game.rows.clip_to_previous_clip) + ",\n")
                    && once(".temporal_aa_jitter = " + std::to_string(game.rows.temporal_aa_jitter) + ",\n");
  return hooked && rows && once(note) && once("if (!twattila::rt_scene::Trace(context, ")
         && text.find(note) < text.find("if (!twattila::rt_scene::Trace(context, ");
}

void TestGame(const Card& card, const Game& game, const std::filesystem::path& root) {
  const std::filesystem::path folder = root / "src" / "games" / game.name;
  const std::filesystem::path shader_path = folder / (game.shader + ".cs_5_0.hlsl");
  const std::string shader_text = ReadText(shader_path);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> messages;
  if (FAILED(D3DCompile(shader_text.data(), shader_text.size(), shader_path.string().c_str(), nullptr, nullptr, "main", "cs_5_0",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), messages.GetAddressOf()))) {
    throw std::runtime_error(messages ? static_cast<const char*>(messages->GetBufferPointer()) : "shader compile failed");
  }
  auto& state = trace_motion::internal::state;
  state.prepare_code = {static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()};
  state.device.Reset();
  state.noted_frame = UINT64_MAX;

  std::vector<float> depths(size_t{WIDTH} * HEIGHT);
  std::vector<std::array<uint16_t, 2>> velocities(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      depths[(size_t{y} * WIDTH) + x] = SceneDepth(x, y);
      if (!InSquare(x, y)) continue;
      // Unreal's EncodeVelocityToTexture: the velocity x 0.499 x 0.5 + 32767 / 65535 (0: not drawn).
      for (size_t axis = 0; axis < 2; ++axis) {
        velocities[(size_t{y} * WIDTH) + x][axis] = static_cast<uint16_t>(std::lround((SQUARE_VELOCITY[axis] * 0.499f * 0.5f * 65535.f) + 32767.f));
      }
    }
  }
  constexpr UINT DRAWN = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
  const auto depth = card.Texture(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, depths.data(), 4);
  const auto velocity = card.Texture(DXGI_FORMAT_R16G16_UNORM, WIDTH, HEIGHT, DRAWN, velocities.data(), 4);
  const auto second_velocity = card.Texture(DXGI_FORMAT_R16G16_UNORM, WIDTH, HEIGHT, DRAWN, nullptr, 0);
  const auto other_size = card.Texture(DXGI_FORMAT_R16G16_UNORM, WIDTH / 2, HEIGHT / 2, DRAWN, nullptr, 0);
  const auto other_format = card.Texture(DXGI_FORMAT_R16G16_FLOAT, WIDTH, HEIGHT, DRAWN, nullptr, 0);
  ComPtr<ID3D11ShaderResourceView> depth_view;
  Check(card.device->CreateShaderResourceView(depth.Get(), nullptr, depth_view.GetAddressOf()));

  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.motion.texture = card.Texture(DXGI_FORMAT_R32G32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, nullptr, 0);
  Check(card.device->CreateUnorderedAccessView(bridge.motion.texture.Get(), nullptr, bridge.motion.uav.ReleaseAndGetAddressOf()));

  // The View of a frame: its camera `current`, last frame's `previous` (any number a camera).
  const auto note = [&](float current, float previous) {
    std::vector<std::array<float, 4>> view(130, {-9.f, -9.f, -9.f, -9.f});
    for (uint32_t row = 0; row < 4; ++row) {
      view[game.rows.translated_world_to_clip + row] = {current, static_cast<float>(row), 1.f, 2.f};
      view[game.rows.previous_translated_world_to_clip + row] = {previous, static_cast<float>(row), 1.f, 2.f};
      view[game.rows.clip_to_previous_clip + row] = CLIP_TO_PREVIOUS[row];
    }
    // The fourth numbers are padding: not the camera's.
    view[game.rows.pre_view_translation] = {current, 5.f, 6.f, 7.f};
    view[game.rows.previous_pre_view_translation] = {previous, 5.f, 6.f, 8.f};
    view[game.rows.temporal_aa_jitter] = {JITTER[0], JITTER[1], 0.f, 0.f};
    trace_motion::Note(depth_view.Get(), view, game.rows, RENDER);
  };
  const auto reset_motion = [&] {
    const std::array<float, 4> untouched = {UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED};
    card.context->ClearUnorderedAccessViewFloat(bridge.motion.uav.Get(), untouched.data());
  };
  const auto untouched = [&] {
    return std::ranges::all_of(card.Read(bridge.motion.texture.Get()), [](const auto& texel) { return texel[0] == UNTOUCHED && texel[1] == UNTOUCHED; });
  };
  const auto write = [&] { return trace_motion::internal::Write(card.context.Get()); };
  const auto written = [&] {
    const auto motion = card.Read(bridge.motion.texture.Get());
    std::array<float, 3> worst = {};  // the square, the scene, outside the render pixels
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        std::array<float, 2> expected = {UNTOUCHED, UNTOUCHED};
        const bool rendered = x < RENDER[0] && y < RENDER[1];
        const std::array<float, 2> pixels = {static_cast<float>(RENDER[0]) / 2.f, -static_cast<float>(RENDER[1]) / 2.f};
        if (rendered && InSquare(x, y)) {
          expected = {-SQUARE_VELOCITY[0] * pixels[0], -SQUARE_VELOCITY[1] * pixels[1]};
        } else if (rendered) {
          // The pixel's place in clip space without the projection's jitter, last frame's from it.
          const std::array<float, 2> ndc = {(2.f * (static_cast<float>(x) + 0.5f) / static_cast<float>(RENDER[0])) - 1.f - JITTER[0],
                                            1.f - (2.f * (static_cast<float>(y) + 0.5f) / static_cast<float>(RENDER[1])) - JITTER[1]};
          for (size_t axis = 0; axis < 2; ++axis) {
            const float last = (ndc[axis] * CLIP_TO_PREVIOUS[axis][axis]) + (SceneDepth(x, y) * CLIP_TO_PREVIOUS[2][axis]) + CLIP_TO_PREVIOUS[3][axis];
            expected[axis] = (last - ndc[axis]) * pixels[axis];
          }
        }
        const auto& texel = motion[(size_t{y} * WIDTH) + x];
        const float error = std::max(std::abs(texel[0] - expected[0]), std::abs(texel[1] - expected[1]));
        float& bar = worst[rendered ? (InSquare(x, y) ? 0 : 1) : 2];
        bar = std::max(bar, (std::isfinite(error) ? error : 1e9f));
      }
    }
    std::cout << "     largest error in pixels: the square " << worst[0] << ", the scene " << worst[1] << ", outside " << worst[2] << "\n";
    // The square's: half a step of R16_UNORM is 0.0015 pixels here.
    return worst[0] < 0.003f && worst[1] < 0.001f && worst[2] == 0.f;
  };
  const auto refused = [&](const std::string& bar, const std::string& what) {
    reset_motion();
    const bool said = write();
    Expect(!said && untouched(), bar, game.name + ": " + what);
  };
  const auto taken = [&](const std::string& bar, const std::string& what) {
    reset_motion();
    const bool said = write();
    Expect(said && written(), bar, game.name + ": " + what);
  };

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(1.f, 0.f);
  refused("V1", "the first trace has no frame before it");

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(2.f, 1.f);
  // The game's own bindings of the compute stage.
  ComPtr<ID3D11ComputeShader> game_shader;
  Check(card.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, game_shader.GetAddressOf()));
  ComPtr<ID3D11UnorderedAccessView> game_output;
  const auto game_target = card.Texture(DXGI_FORMAT_R32G32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_UNORDERED_ACCESS, nullptr, 0);
  Check(card.device->CreateUnorderedAccessView(game_target.Get(), nullptr, game_output.GetAddressOf()));
  card.context->CSSetShader(game_shader.Get(), nullptr, 0);
  card.context->CSSetShaderResources(1, 1, depth_view.GetAddressOf());
  card.context->CSSetUnorderedAccessViews(1, 1, game_output.GetAddressOf(), nullptr);
  auto& game_trace = talesofarise::frame_trace::internal::state;
  game_trace.text.clear();
  game_trace.tracing.store(true);
  taken("V2", "the square's own motion, the camera's elsewhere");
  game_trace.tracing.store(false);
  Expect(game_trace.text.find("bridge motion written before the trace") != std::string::npos, "V11", game.name + ": the game's own trace says it");
  ComPtr<ID3D11ComputeShader> bound_shader;
  ComPtr<ID3D11ShaderResourceView> bound_input;
  ComPtr<ID3D11UnorderedAccessView> bound_output;
  card.context->CSGetShader(bound_shader.GetAddressOf(), nullptr, nullptr);
  card.context->CSGetShaderResources(1, 1, bound_input.GetAddressOf());
  card.context->CSGetUnorderedAccessViews(1, 1, bound_output.GetAddressOf());
  Expect(bound_shader == game_shader && bound_input == depth_view && bound_output == game_output, "V2", game.name + ": the game's compute state kept");
  card.context->ClearState();

  reset_motion();
  const bool again = write();
  Expect(again && untouched(), "V3", game.name + ": the frame's second request writes nothing again");

  trace_motion::NextFrame();
  note(3.f, 2.f);
  refused("V4", "velocity not cleared since the last present");

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(4.f, 4.f);
  refused("V5", "a camera cut");
  note(4.f, 4.f);
  refused("V5", "the cut's frame asked again");
  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(5.f, 4.f);
  taken("V5", "the frame after the cut");

  trace_motion::NextFrame();
  card.Clear(other_size.Get());
  card.Clear(velocity.Get());
  card.Clear(velocity.Get());
  card.Clear(other_format.Get());
  note(6.f, 5.f);
  taken("V6", "other targets cleared beside it, it twice");

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  card.Clear(second_velocity.Get());
  note(7.f, 6.f);
  refused("V7", "two targets that could be it");

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  refused("V8", "a frame without a trace");
  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(7.f, 7.f);
  refused("V8", "the frame after it");
  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(8.f, 7.f);
  taken("V8", "the one after that");

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(8.f, 8.f);
  taken("V9", "a still camera without jitter, its own previous one");

  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(9.f, 8.f);
  taken("V10", "the last running frame's motion, the pause's first frame");
  trace_motion::NextFrame();
  card.Clear(velocity.Get());
  note(9.5f, 8.f);
  refused("V10", "a paused world: its previous camera is not the last trace's");

  const std::string caller = ReadText(folder / "ray_tracing.hpp");
  Expect(CallerRight(caller, game), "V12", game.name + ": the caller's rows, order and hooks");
  bool controls = true;
  for (const std::string line : {"trace_motion::Note(", "trace_motion::Install(", "trace_motion::Uninstall(", "trace_motion::NextFrame(", "trace_motion::Release("}) {
    std::string without = caller;
    without.erase(without.find(line), line.size());
    controls = controls && !CallerRight(without, game);
  }
  Expect(controls, "V12", game.name + ": CONTROL, a line left out fails");

  trace_motion::NextFrame();
  bridge.motion = {};
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: ue_velocity <repository root>");
    Card card;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, card.device.GetAddressOf(), nullptr,
                            card.context.GetAddressOf()));
    TestGame(card, {.name = "talesofarise", .shader = "0x7A1E0D01", .rows = {0, 62, 83, 105, 114, 118}, .prefix = ""}, argv[1]);
    TestGame(card, {.name = "expeditionsrome", .shader = "0xB69D8215", .rows = {0, 66, 87, 109, 118, 122}, .prefix = "talesofarise::dlss::"}, argv[1]);
  } catch (const std::exception& error) {
    std::cout << "FAIL error " << error.what() << "\n";
    ++failures;
  }
  std::cout << (failures == 0 ? "UE VELOCITY PASS\n" : "UE VELOCITY FAIL\n");
  return failures == 0 ? 0 : 1;
}
