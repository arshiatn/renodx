/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The sun's lens flares below 100 % render scale (twattila/lensflare_vertex.hlsli), on the graphics card, vertex by vertex.
 * tests <repo root> <folder of dump_shader_<game>_pack\cso> <add-on folders, separated by commas>
 * The game's number (sun_occlusion) = the sun's visible pixels over a whole sun's at the display's size, cut at 1. Below 100 % the sun
 * is drawn at the render size, so the count is share x share of it.
 * 1. Share not given (100 %, no upscaler): the outputs are the shipped shader's within 1 step of a float's last place.
 * 2. Ours with min(1, seen x share x share) = the shipped one with `seen` at 100 %, within 4 steps, at the render sizes 3801x2138,
 *    2560x1440, 2227x1252, 1920x1080, 1280x720 of 3840x2160; seen 0, 0.3, 1 and 1.21 (a disc larger than the game's whole sun).
 * 3. The add-on's lists: every flare in RENDER_SCALE_VERTEX_SHADERS and that list given to anti_aliasing::Install (cb12), or in the
 *    add-on's own way (Warhammer III, Shogun 2: sun_seen_share).
 * Suns at 1, 20, 35, 60 and 120 degrees from the view. A position's steps are those of its largest number.
 * Planted faults, each to be caught by the part it names in every shader whose code it changes.
 */
#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../no_dialogs.hpp"
#include "../part_names.hpp"
#include "../tw_device.hpp"
#include "../tw_fxc_cache.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr int STREAKS = 4;

struct Game {
  const char* folder;
  const char* dump;
  int view_row;     // the camera's first view row; the projection's is 4 rows on
  int share_slot;   // 12: render_scale (cb12); else the add-on's own constants
  std::vector<std::pair<const char*, int>> flares;  // hash, LENS_FLARE or STREAKS
};

const std::vector<Game> GAMES = {
    {"twrome2", "twrome2", 1, 12, {{"AD0B47F4", 0}, {"923ECFD6", 1}, {"3C4092B7", 3}}},
    {"twwarhammer3", "twwarhammer3", 2, 10, {{"624BD9C9", 0}, {"7C26FD55", 1}, {"FAB11FA4", 3}}},
    {"twpharaohdynasties", "twpharaohdynasties", 1, 12, {{"4C4DD0C9", 0}, {"02B40369", 1}, {"807D051A", 3}, {"CA6F6919", STREAKS}}},
    {"twtroy", "twtroy", 1, 12, {{"A2F42BEE", 0}, {"259E417F", 1}, {"0499A6E7", 3}, {"53DC7932", STREAKS}}},
    {"twshogun2completeedition", "shogun2", 2, 13, {{"4CC60103", 0}, {"CF890C08", 1}, {"6BB52578", 3}}},
    {"twwarhammer2", "twwarhammer2", 1, 12, {{"E9843C69", 0}, {"A9CDE452", 1}, {"1579878D", 3}}},
    {"twwarhammer", "twwarhammer", 1, 12, {{"EDAF89F5", 0}, {"D1ED4959", 1}, {"A57C4EE7", 3}}},
};

struct Fault {
  const char* name;
  int part;
  const char* text;  // in the shader's files, or (part 3) in addon.cpp; there exactly once
  const char* planted;
};

constexpr std::array FAULTS = {
    Fault{"no division", 2, "min(1.f, sun_occlusion / LENS_FLARE_SHARE)", "min(1.f, sun_occlusion)"},
    Fault{"not cut at 1", 2, "min(1.f, sun_occlusion / LENS_FLARE_SHARE)", "(sun_occlusion / LENS_FLARE_SHARE)"},
    Fault{"one side of the picture", 2, "#define LENS_FLARE_SHARE (FrameRenderShare().x * FrameRenderShare().y)", "#define LENS_FLARE_SHARE FrameRenderShare().x"},
    Fault{"the streaks: no division", 2, "sun_occlusion / (FrameRenderShare().x * FrameRenderShare().y)", "sun_occlusion"},
    Fault{"flare 3 with flare 1's angle", 1, "FLARE_ANGLE = float2(0.699999988f, 0.300000012f)", "FLARE_ANGLE = float2(0.600000024f, 0.400000006f)"},
    Fault{"the other games' camera rows", 1, "#define LENS_FLARE_VIEW       2\n#define LENS_FLARE_PROJECTION 6", "#define LENS_FLARE_VIEW       1\n#define LENS_FLARE_PROJECTION 5"},
    Fault{"a share of 0 not read as 1", 1, "(SI.sun_seen_share > 0.f ? SI.sun_seen_share : 1.f)", "SI.sun_seen_share"},
    Fault{"the list not given to Install", 3, "RENDER_SCALE_READS, RENDER_SCALE_VERTEX_SHADERS,", "RENDER_SCALE_READS, {},"},
};

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

// A source file with plain line ends.
std::string ReadSource(const std::filesystem::path& path) {
  std::string text = ReadText(path);
  std::erase(text, '\r');
  return text;
}

// `fault`'s text planted in `text`; how often it was there.
int Plant(const Fault* fault, std::string* text) {
  if (fault == nullptr) return 0;
  int count = 0;
  const std::string old = fault->text;
  for (size_t at = text->find(old); at != std::string::npos; at = text->find(old, at + 1)) ++count;
  if (count == 1) text->replace(text->find(old), old.size(), fault->planted);
  return count;
}

// The working tree's files, each include relative to the file that names it, `fault` planted.
class Includes : public ID3DInclude {
 public:
  explicit Includes(const Fault* fault) : fault_(fault) {}

  const std::string& Read(const std::filesystem::path& path) {
    auto& kept = files_.emplace_back(std::make_unique<std::pair<std::string, std::filesystem::path>>(ReadSource(path), path.parent_path()));
    planted += Plant(fault_, &kept->first);
    return kept->first;
  }

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    std::filesystem::path folder = files_.front()->second;
    for (const auto& file : files_) {
      if (file->first.data() == parent) folder = file->second;
    }
    const auto path = (folder / name).lexically_normal();
    if (!std::filesystem::exists(path)) return E_FAIL;
    const std::string& text = Read(path);
    *data = text.data();
    *bytes = static_cast<UINT>(text.size());
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }

  int planted = 0;

 private:
  const Fault* fault_;
  std::vector<std::unique_ptr<std::pair<std::string, std::filesystem::path>>> files_;
};

struct Shader {
  std::string code;
  uint32_t share_offset = 0;  // sun_seen_share in the add-on's constants
  uint32_t share_bytes = 16;  // their size
  int planted = 0;
};

std::optional<std::filesystem::path> FindShader(const std::filesystem::path& folder, const std::string& hash) {
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const std::string name = entry.path().filename().string();
    if (name.find("_0x" + hash + ".vs_") != std::string::npos && name.ends_with(".hlsl")) return entry.path();
  }
  return std::nullopt;
}

std::optional<Shader> Compile(const std::filesystem::path& path, const Fault* fault) {
  Includes includes(fault);
  const std::string source = includes.Read(path);
  const std::string name = path.filename().string();
  const std::string target = name.substr(name.find(".vs_") + 1, 6);
  const std::string major = target.substr(3, 1);
  const std::array<D3D_SHADER_MACRO, 4> macros = {{{"__SHADER_TARGET_MAJOR", major.c_str()}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(tw_test::CompileKept(source.data(), source.size(), path.string().c_str(), macros.data(), &includes, "main", target.c_str(),
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    std::printf("  %s: %s\n", name.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    return std::nullopt;
  }
  Shader shader = {.code = std::string(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()), .planted = includes.planted};
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&reflection)))) return std::nullopt;
  auto* constants = reflection->GetConstantBufferByName("shader_injection");
  D3D11_SHADER_BUFFER_DESC buffer = {};
  if (SUCCEEDED(constants->GetDesc(&buffer))) {
    D3D11_SHADER_TYPE_DESC member = {};
    if (FAILED(constants->GetVariableByName("shader_injection")->GetType()->GetMemberTypeByName("sun_seen_share")->GetDesc(&member))) return std::nullopt;
    shader.share_offset = member.Offset;
    shader.share_bytes = buffer.Size;
  }
  return shader;
}

struct Case {
  float angle;  // the sun from the view, degrees
  float seen;
  std::array<float, 2> share;  // 0: not given
  float sun_flare;
};

constexpr std::array ANGLES = {1.f, 20.f, 35.f, 60.f, 120.f};
constexpr std::array<std::array<float, 2>, 5> RENDER_SIZES = {{{3801.f, 2138.f}, {2560.f, 1440.f}, {2227.f, 1252.f}, {1920.f, 1080.f}, {1280.f, 720.f}}};
constexpr uint32_t VERTICES = 4;

class Card {
 public:
  bool Open() {
    const auto adapter = tw_test::Adapter();
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    return adapter != nullptr
           && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device_, nullptr, &context_));
  }

  // The vertices `code` makes: 10 floats each (position, colour, uv), the streaks 8 (position, uv, colour 0, colour 1). Empty: refused.
  std::vector<float> Run(const Game& game, int flare, const Shader& shader, const std::vector<Case>& cases) {
    const bool streaks = (flare == STREAKS);
    const uint32_t floats = (streaks ? 8u : 10u);
    const uint32_t bytes = floats * sizeof(float) * VERTICES * static_cast<uint32_t>(cases.size());
    static constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 3> FLARE_OUT = {{{0, "SV_Position", 0, 0, 4, 0}, {0, "COLOR", 0, 0, 4, 0}, {0, "TEXCOORD", 0, 0, 2, 0}}};
    static constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 4> STREAK_OUT = {{{0, "SV_Position", 0, 0, 4, 0}, {0, "TEXCOORD", 0, 0, 2, 0}, {0, "COLOR", 0, 0, 1, 0}, {0, "COLOR", 1, 0, 1, 0}}};
    static constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 3> FLARE_IN = {{{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                          {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                          {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
    static constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 4> STREAK_IN = {{{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                           {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                           {"POSITION", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                           {"COLOR", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
    const uint32_t stride = floats * sizeof(float);
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11GeometryShader> stream;
    ComPtr<ID3D11InputLayout> layout;
    const void* code = shader.code.data();
    const size_t size = shader.code.size();
    if (FAILED(device_->CreateVertexShader(code, size, nullptr, &vertex))
        || FAILED(device_->CreateGeometryShaderWithStreamOutput(code, size, streaks ? STREAK_OUT.data() : FLARE_OUT.data(), streaks ? 4u : 3u, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &stream))
        || FAILED(device_->CreateInputLayout(streaks ? STREAK_IN.data() : FLARE_IN.data(), streaks ? 4u : 3u, code, size, &layout))) {
      return {};
    }
    std::array<float, 40> corners = {};
    for (uint32_t index = 0; index < VERTICES; ++index) {
      const float x = ((index & 1u) != 0u ? 1.f : -1.f);
      const float y = ((index & 2u) != 0u ? 1.f : -1.f);
      const std::array<float, 10> flare_vertex = {x, y, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, x * 0.5f + 0.5f, 0.5f - y * 0.5f};
      const std::array<float, 8> streak_vertex = {x * 0.3f, y * 0.02f, x * 0.5f + 0.5f, 0.5f - y * 0.5f, 0.21f, -0.13f, 0.4f, 1.7f};
      std::copy_n(streaks ? streak_vertex.data() : flare_vertex.data(), floats, corners.data() + index * floats);
    }
    const auto vertices = Buffer(sizeof(corners), D3D11_BIND_VERTEX_BUFFER);
    const auto camera = Buffer(640, D3D11_BIND_CONSTANT_BUFFER);  // camera_VS_PS (36 to 37 rows)
    const auto sun = Buffer(64, D3D11_BIND_CONSTANT_BUFFER);
    const auto share = Buffer(shader.share_bytes, D3D11_BIND_CONSTANT_BUFFER);
    const auto out = Buffer(bytes, D3D11_BIND_STREAM_OUTPUT);
    const D3D11_BUFFER_DESC read_desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> read;
    if (!vertices || !camera || !sun || !share || !out || FAILED(device_->CreateBuffer(&read_desc, nullptr, &read))) return {};
    context_->UpdateSubresource(vertices.Get(), 0, nullptr, corners.data(), 0, 0);
    context_->ClearState();
    const uint32_t offset = 0;
    context_->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
    context_->IASetInputLayout(layout.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    context_->VSSetShader(vertex.Get(), nullptr, 0);
    context_->GSSetShader(stream.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, streaks ? sun.GetAddressOf() : camera.GetAddressOf());
    if (!streaks) context_->VSSetConstantBuffers(1, 1, sun.GetAddressOf());
    context_->SOSetTargets(1, out.GetAddressOf(), &offset);
    for (const Case& at : cases) {
      std::array<std::array<float, 4>, 40> rows = {};
      // A camera that looks along `forward`, the matrices as the game's constants hold them (a row = a column of the product).
      const std::array<float, 3> forward = {0.48f, -0.36f, 0.8f};
      const std::array<float, 3> right = {0.8574929f, 0.f, -0.5144958f};
      const std::array<float, 3> up = {forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2], forward[0] * right[1] - forward[1] * right[0]};
      const size_t view = static_cast<size_t>(game.view_row);
      rows[view] = {right[0], right[1], right[2], 12.5f};
      rows[view + 1] = {up[0], up[1], up[2], -31.f};
      rows[view + 2] = {forward[0], forward[1], forward[2], 4.75f};
      rows[view + 3] = {0.f, 0.f, 0.f, 1.f};
      rows[view + 4] = {1.0263f, 0.f, 0.f, 0.f};
      rows[view + 5] = {0.f, 1.8246f, 0.f, 0.f};
      rows[view + 6] = {0.f, 0.f, 1.00002f, -0.500012f};
      rows[view + 7] = {0.f, 0.f, 1.f, 0.f};
      context_->UpdateSubresource(camera.Get(), 0, nullptr, rows.data(), 0, 0);
      const float radians = at.angle * 0.0174532925f;
      std::array<float, 16> flare_constants = {at.seen};
      for (size_t axis = 0; axis < 3; ++axis) {
        flare_constants[1 + axis] = 7600.f * (std::cos(radians) * forward[axis] + std::sin(radians) * (0.8f * right[axis] + 0.6f * up[axis]));
      }
      flare_constants[4] = at.sun_flare;
      context_->UpdateSubresource(sun.Get(), 0, nullptr, flare_constants.data(), 0, 0);
      std::vector<std::byte> share_constants(shader.share_bytes);
      const std::array<float, 4> render_scale = {1.f, 1.f, at.share[0], at.share[1]};
      const float area = at.share[0] * at.share[1];
      if (game.share_slot != 12) {
        std::memcpy(share_constants.data() + shader.share_offset, &area, sizeof(area));
      } else if (area > 0.f) {
        std::memcpy(share_constants.data(), render_scale.data(), sizeof(render_scale));
      }
      context_->UpdateSubresource(share.Get(), 0, nullptr, share_constants.data(), 0, 0);
      // Nothing bound at cb12 is what the add-on leaves at 100 %.
      ID3D11Buffer* bound = ((game.share_slot != 12 || area > 0.f) ? share.Get() : nullptr);
      context_->VSSetConstantBuffers(static_cast<UINT>(game.share_slot), 1, &bound);
      context_->Draw(VERTICES, 0);
    }
    context_->ClearState();
    context_->CopyResource(read.Get(), out.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    const auto* first = static_cast<const float*>(mapped.pData);
    std::vector<float> values(first, first + bytes / sizeof(float));
    context_->Unmap(read.Get(), 0);
    return values;
  }

 private:
  ComPtr<ID3D11Buffer> Buffer(uint32_t bytes, uint32_t bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    ComPtr<ID3D11Buffer> buffer;
    device_->CreateBuffer(&desc, nullptr, &buffer);
    return buffer;
  }

  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
};

// The largest difference in steps of a float's last place (the position's: its largest number's); 1e9: not a number, or no vertices.
double Steps(const std::vector<float>& ours, const std::vector<float>& shipped, uint32_t floats) {
  if (ours.empty() || ours.size() != shipped.size()) return 1e9;
  double most = 0.0;
  for (size_t index = 0; index < ours.size(); ++index) {
    if (!std::isfinite(ours[index]) || !std::isfinite(shipped[index])) return 1e9;
    float size = std::abs(shipped[index]);
    if (index % floats < 4) {
      const auto position = shipped.begin() + static_cast<ptrdiff_t>(index - index % floats);
      for (size_t axis = 0; axis < 4; ++axis) size = std::max(size, std::abs(position[axis]));
    }
    const double step = std::nextafter(size, INFINITY) - size;
    most = std::max(most, std::abs(static_cast<double>(ours[index]) - shipped[index]) / step);
  }
  return most;
}

// Part 3 for one game: what is missing in its addon.cpp (empty: nothing).
std::string Missing(const Game& game, const std::string& addon) {
  std::string place = addon;
  if (game.share_slot == 12) {
    const std::string name = "RENDER_SCALE_VERTEX_SHADERS = {";
    const size_t start = addon.find(name);
    if (start == std::string::npos) return "no RENDER_SCALE_VERTEX_SHADERS";
    if (addon.find("RENDER_SCALE_READS, RENDER_SCALE_VERTEX_SHADERS,") == std::string::npos) return "the list is not given to Install";
    place = addon.substr(start, addon.find("};", start) - start);
  } else if (addon.find("shader_injection.sun_seen_share = ") == std::string::npos) {
    return "sun_seen_share is never set";
  }
  for (const auto& [hash, flare] : game.flares) {
    if (place.find(std::format("0x{}", hash)) == std::string::npos) return std::string("0x") + hash + " is not in the list";
  }
  return {};
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) return 2;
  const std::filesystem::path root = argv[1];
  const std::filesystem::path dumps = argv[2];
  std::vector<std::string> known;
  for (const auto& game : GAMES) known.emplace_back(game.folder);
  const auto wanted = renodx_test::PartNames(argv[3], known);
  Card card;
  if (!card.Open()) return 1;

  // Part 1's and part 2's cases: ours, and what the shipped shader is given for the same picture at 100 %.
  std::array<std::vector<Case>, 2> ours;
  std::array<std::vector<Case>, 2> shipped;
  for (const float angle : ANGLES) {
    for (const float sun_flare : {1.f, 0.7f}) {
      for (const float seen : {0.f, 0.3f, 1.f}) {
        ours[0].push_back({angle, seen, {}, sun_flare});
        shipped[0].push_back(ours[0].back());
      }
      for (const auto& size : RENDER_SIZES) {
        const std::array<float, 2> share = {size[0] / 3840.f, size[1] / 2160.f};
        for (const float seen : {0.f, 0.3f, 1.f, 1.21f}) {
          ours[1].push_back({angle, std::min(1.f, seen * share[0] * share[1]), share, sun_flare});
          shipped[1].push_back({angle, std::min(1.f, seen), {}, sun_flare});
        }
      }
    }
  }
  constexpr std::array BARS = {1.0, 4.0};

  int failed = 0;
  int shaders = 0;
  std::array<int, FAULTS.size()> caught = {};
  std::array<int, FAULTS.size()> places = {};
  for (const auto& game : GAMES) {
    if (std::ranges::find(wanted, game.folder) == wanted.end()) continue;
    const auto folder = root / "src/games" / game.folder;
    for (const auto& [hash, flare] : game.flares) {
      const uint32_t floats = (flare == STREAKS ? 8u : 10u);
      const auto path = FindShader(folder / "shaders", hash);
      if (!path) {
        std::printf("FAIL %s %s: no file of ours\n", game.folder, hash);
        ++failed;
        continue;
      }
      const Shader game_shader = {.code = ReadText(dumps / std::format("dump_shader_{}_pack", game.dump) / "cso" / (path->filename().string().substr(path->filename().string().find("_0x") + 1, 17) + ".cso"))};
      const std::array<std::vector<float>, 2> right = {card.Run(game, flare, game_shader, shipped[0]), card.Run(game, flare, game_shader, shipped[1])};
      const auto judge = [&](const Shader& shader) {
        return std::array{Steps(card.Run(game, flare, shader, ours[0]), right[0], floats), Steps(card.Run(game, flare, shader, ours[1]), right[1], floats)};
      };
      const auto shader = Compile(*path, nullptr);
      const std::array<double, 2> steps = (shader ? judge(*shader) : std::array{1e9, 1e9});
      const bool good = steps[0] <= BARS[0] && steps[1] <= BARS[1];
      std::printf("%s %s %s: %zu cases at 100 %%, %.2f steps off (at most 1); %zu below, %.2f (at most 4)\n", good ? "ok  " : "FAIL", game.folder, hash,
                  ours[0].size(), steps[0], ours[1].size(), steps[1]);
      ++shaders;
      failed += (good ? 0 : 1);
      // A report: what the shipped shader makes of the same sun at 1920x1080 (its light, and its quad's width, over 100 %'s).
      const std::vector<float> today = card.Run(game, flare, game_shader, {{1.f, 1.f, {}, 1.f}, {1.f, 0.25f, {}, 1.f}});
      if (const size_t next = static_cast<size_t>(VERTICES) * floats; today.size() == next * 2) {
        const size_t light = (flare == STREAKS ? 6 : 4);
        std::printf("       the game's own at 50 %%: light x %.3f, width x %.3f\n", today[next + light] / today[light],
                    (today[next + floats] - today[next]) / (today[floats] - today[0]));
      }
      for (size_t index = 0; index < FAULTS.size(); ++index) {
        const auto& fault = FAULTS[index];
        if (fault.part == 3) continue;
        const auto planted = Compile(*path, &fault);
        // Its text isn't in this shader's files, or not in the code they make here (another flare's numbers).
        if (planted && (planted->planted == 0 || (planted->planted == 1 && shader && planted->code == shader->code))) continue;
        ++places[index];
        const auto part = static_cast<size_t>(fault.part - 1);
        if (planted && planted->planted == 1 && judge(*planted)[part] > BARS[part]) {
          ++caught[index];
        } else {
          std::printf("FAIL planted '%s' in %s %s: not caught by part %d\n", fault.name, game.folder, hash, fault.part);
        }
      }
    }
    const std::string addon = ReadSource(folder / "addon.cpp");
    const std::string missing = Missing(game, addon);
    std::printf("%s %s: %s\n", missing.empty() ? "ok  " : "FAIL", game.folder, missing.empty() ? "every flare in the add-on's list" : missing.c_str());
    failed += (missing.empty() ? 0 : 1);
    std::string without = addon;
    // Each hash of the list left out once (its first digits changed where it stands).
    for (const auto& [hash, flare] : game.flares) {
      without = addon;
      for (size_t at = without.find(hash); at != std::string::npos; at = without.find(hash, at)) without.replace(at, 1, "x");
      if (Missing(game, without).empty()) {
        std::printf("FAIL planted '%s left out' in %s: not caught by part 3\n", hash, game.folder);
        ++failed;
      }
    }
    for (size_t index = 0; index < FAULTS.size(); ++index) {
      if (FAULTS[index].part != 3 || game.share_slot != 12) continue;
      without = addon;
      ++places[index];
      if (Plant(&FAULTS[index], &without) == 1 && !Missing(game, without).empty()) ++caught[index];
    }
  }
  for (size_t index = 0; index < FAULTS.size(); ++index) {
    // Asked for a few games only: some faults have no place there.
    const bool good = (caught[index] == places[index] && (places[index] != 0 || wanted.size() < GAMES.size()));
    std::printf("%s planted '%s': caught in %d of %d places\n", good ? "ok  " : "FAIL", FAULTS[index].name, caught[index], places[index]);
    failed += (good ? 0 : 1);
  }
  std::printf("%s tw_lens_flares: %d shaders of %zu games, %d wrong\n", (failed == 0 && shaders != 0) ? "PASS" : "FAIL", shaders, wanted.size(), failed);
  return (failed == 0 && shaders != 0) ? 0 : 1;
}
