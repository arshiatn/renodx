// The smoke map's particles as the game's own cards (twattila/rt_core.hpp CaptureParticles, smoke_map.hpp, smoke_card.hlsli) on
// the graphics card, with the game's own shaders; ReShade mocked (as tw_draw_dispatch), its debug layer's errors counted.
// stream: both particle vertex shaders, two draws in a frame, once with one stream buffer and once with two: the first buffer's
//   bytes the same, the second's the shader's own TEXCOORD2, 4, 6 and 1 as streamed one by one, the second draw behind the first.
// inputs: each lit pixel shader's pictures and constants at the slots its reflection names; no picture bound, buffers too small (the
//   vertex shader's behaviours too), another picture array: round puffs, no particle lost.
// geometry: 4096 particles through the game's geometry shader 0x6B5F2587 (the sun as its camera) and through smoke_cards_list:
//   the same cards across the sun, the same places in the picture, the same ones left out. Its planted fault: a mirrored card.
//   Below 100 % (R-3191; written before its data) the map's shade is written in the view's own 8 x 8 groups and nowhere else. CONTROL: at
//   100 % it is written everywhere.
// faults (a program with a changed copy of rt_core.hpp, run.ps1): the second buffer always from its start, a picture's slot read
//   wrong, the cards on without their behaviours, a draw with another picture array left out, two buffers refused, and that without
//   the outputs' second making: each caught by the check it is meant for.
// tests.exe <folder of the game's .cso> <src\games\twattila> <stream | inputs | geometry | faults> ..
#include <windows.h>
#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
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
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "test/tw_device.hpp"
#ifdef PLANTED
static std::vector<int> planted;
static bool Planted(int fault) { return std::ranges::find(planted, fault) != planted.end(); }
#endif
#include "src/games/twattila/smoke_cards_splat_gs.h"
#include "src/games/twattila/smoke_map.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
using api_event = reshade::addon_event;
namespace scene = twattila::rt_scene;
namespace smoke = twattila::smoke_map;

static std::array<std::vector<void*>, 512> event_lists;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "Smoke cards test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
}

namespace {

template <api_event ev, typename... Args>
void Invoke(Args... args) {
  const auto list = event_lists[static_cast<size_t>(ev)];
  for (void* callback : list) reinterpret_cast<typename reshade::addon_event_traits<ev>::decl>(callback)(args...);
}

struct PrivateData {
  std::unordered_map<std::string, uint64_t> values;
  void Get(const uint8_t guid[16], uint64_t* data) const {
    const auto found = values.find(std::string(reinterpret_cast<const char*>(guid), 16));
    *data = (found != values.end()) ? found->second : 0u;
  }
  void Set(const uint8_t guid[16], uint64_t data) { values[std::string(reinterpret_cast<const char*>(guid), 16)] = data; }
};

struct TestDevice : mock::Device {
  PrivateData private_data;
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { private_data.Get(guid, data); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { private_data.Set(guid, data); }
};

struct TestList : mock::CommandList {
  PrivateData private_data;
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { private_data.Get(guid, data); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { private_data.Set(guid, data); }
};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
TestDevice game_device;
TestList game_list;
std::filesystem::path dumps;
std::filesystem::path sources;
std::mt19937 rng(12241);
int failures = 0;
bool expected = false;  // a planted fault's run: its failures are what it is for
std::vector<std::string> failed;

// The table an add-on installs; `cards` is switched by the stream's test.
std::array<scene::SmokeVertexShader, 2> vertex_shaders = scene::PARTICLE_VERTEX_SHADERS;

void Check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "PASS" : (expected ? "fault:" : "FAIL"), what.c_str());
  if (ok) return;
  if (!expected) ++failures;
  failed.push_back(what);
}

void Must(HRESULT result, const std::string& what) {
  if (SUCCEEDED(result)) return;
  std::printf("SETUP FAILED %s 0x%08X\n", what.c_str(), static_cast<unsigned>(result));
  std::exit(3);
}

float Range(float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng); }
uint32_t Whole(uint32_t limit) { return std::uniform_int_distribution<uint32_t>(0, limit - 1)(rng); }

std::vector<uint8_t> LoadShader(uint32_t hash) {
  for (const auto& entry : std::filesystem::directory_iterator(dumps)) {
    if (!entry.path().filename().string().starts_with(std::format("0x{:08X}.", hash))) continue;
    std::ifstream file(entry.path(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  }
  Must(E_FAIL, std::format("no 0x{:08X} in {}", hash, dumps.string()));
  return {};
}

template <typename T>
ComPtr<ID3D11Buffer> MakeBuffer(const std::vector<T>& values, UINT bind, UINT structure = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * sizeof(T)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                  .MiscFlags = (structure != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u), .StructureByteStride = structure};
  const D3D11_SUBRESOURCE_DATA start = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &start, buffer.GetAddressOf()), "buffer");
  return buffer;
}

ComPtr<ID3D11ShaderResourceView> Texels(const std::vector<float>& floats) {
  const auto buffer = MakeBuffer(floats, D3D11_BIND_SHADER_RESOURCE);
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                                .Buffer = {.NumElements = static_cast<UINT>(floats.size() / 4)}};
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(buffer.Get(), &desc, view.GetAddressOf()), "texel view");
  return view;
}

ComPtr<ID3D11ShaderResourceView> TextureArray(UINT width, UINT slices, const std::vector<float>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = width, .MipLevels = 1, .ArraySize = slices, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::vector<D3D11_SUBRESOURCE_DATA> start(slices);
  for (UINT slice = 0; slice < slices; ++slice) start[slice] = {.pSysMem = &texels[size_t{slice} * width * width * 4], .SysMemPitch = width * 16};
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&desc, start.data(), texture.GetAddressOf()), "texture array");
  // A shader that declares an array takes no plain texture's view.
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                                     .Texture2DArray = {.MipLevels = 1, .ArraySize = slices}};
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()), "texture array view");
  return view;
}

template <typename T>
std::vector<T> ReadBuffer(ID3D11Buffer* buffer, size_t count) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> copy;
  Must(device->CreateBuffer(&desc, nullptr, copy.GetAddressOf()), "read back");
  context->CopyResource(copy.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  std::vector<T> values(std::min(count, desc.ByteWidth / sizeof(T)));
  std::memcpy(values.data(), mapped.pData, values.size() * sizeof(T));
  context->Unmap(copy.Get(), 0);
  return values;
}

template <typename T>
std::vector<T> ReadView(ID3D11View* view, size_t count) {
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Buffer> buffer;
  view->GetResource(resource.GetAddressOf());
  Must(resource.As(&buffer), "a buffer's view");
  return ReadBuffer<T>(buffer.Get(), count);
}

// ---- The game's side: its shaders' pipelines and a draw, as ReShade tells the add-on.
void MakePipeline(uint32_t hash, reshade::api::pipeline_subobject_type type) {
  const auto code = LoadShader(hash);
  reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
  const reshade::api::pipeline_subobject subobject = {type, 1u, &desc};
  Invoke<api_event::create_pipeline>(static_cast<reshade::api::device*>(&game_device), reshade::api::pipeline_layout{0u}, 1u, &subobject);
  Invoke<api_event::init_pipeline>(static_cast<reshade::api::device*>(&game_device), reshade::api::pipeline_layout{0u}, 1u, &subobject,
                                   reshade::api::pipeline{hash});
}

void BindPipeline(uint32_t hash, reshade::api::pipeline_stage stage) {
  Invoke<api_event::bind_pipeline>(static_cast<reshade::api::command_list*>(&game_list), stage, reshade::api::pipeline{hash});
}

void GameDraw(UINT count, UINT first) {
  Invoke<api_event::draw>(static_cast<reshade::api::command_list*>(&game_list), count, 1u, first, 0u);
}

void NextFrame() { ++scene::internal::runtime.frame; }

// The game's particle vertex shader `hash` with made-up emitters and particles in every input it reads (tw_attila_builds S).
constexpr UINT ALIVE = 200;
void BindParticles(uint32_t hash) {
  constexpr UINT EMITTER_WIDTH = 8;
  constexpr UINT PARTICLE_WIDTH = 16;
  constexpr UINT SLICES = 8;
  constexpr UINT PARTICLES = PARTICLE_WIDTH * PARTICLE_WIDTH;
  const auto code = LoadShader(hash);
  ComPtr<ID3D11VertexShader> shader;
  Must(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "the game's vertex shader");
  const auto random = [](UINT width) {
    std::vector<float> texels(size_t{width} * width * SLICES * 4);
    for (float& texel : texels) texel = Range(0.f, 1.f);
    return texels;
  };
  // Slice 2 w an emitter's visibility, slice 3 x its constants' index, y its scale.
  auto emitters = random(EMITTER_WIDTH);
  constexpr size_t EMITTERS = size_t{EMITTER_WIDTH} * EMITTER_WIDTH;
  for (size_t texel = 0; texel < EMITTERS; ++texel) {
    emitters[(((2 * EMITTERS) + texel) * 4) + 3] = Range(0.1f, 1.f);
    emitters[((3 * EMITTERS) + texel) * 4] = static_cast<float>(Whole(64));
    emitters[(((3 * EMITTERS) + texel) * 4) + 1] = Range(0.5f, 2.f);
  }
  // Slice 0 x a particle's emitter, slice 1 its position.
  auto particles = random(PARTICLE_WIDTH);
  std::vector<float> sorted(size_t{PARTICLES} * 2);
  std::vector<float> sorted_texels(size_t{PARTICLES} * 4);
  for (size_t texel = 0; texel < PARTICLES; ++texel) {
    particles[texel * 4] = static_cast<float>(Whole(EMITTERS));
    for (size_t axis = 0; axis < 3; ++axis) particles[((PARTICLES + texel) * 4) + axis] = Range(-50.f, 50.f);
    sorted[texel * 2] = sorted_texels[texel * 4] = Range(0.f, 100.f);
    sorted[(texel * 2) + 1] = sorted_texels[(texel * 4) + 1] = static_cast<float>(Whole(PARTICLES));
  }
  const auto emitter_view = TextureArray(EMITTER_WIDTH, SLICES, emitters);
  const auto particle_view = TextureArray(PARTICLE_WIDTH, SLICES, particles);
  const auto constants_view = TextureArray(16, SLICES, random(16));
  // The sorted list: Shader Model 5's structured buffer, 4's texture.
  ComPtr<ID3D11ShaderResourceView> sorted_view;
  if (hash == scene::PARTICLE_VERTEX_SHADER_HASHES[0]) {
    Must(device->CreateShaderResourceView(MakeBuffer(sorted, D3D11_BIND_SHADER_RESOURCE, 8).Get(), nullptr, sorted_view.GetAddressOf()), "the sorted list");
  } else {
    const D3D11_TEXTURE2D_DESC desc = {.Width = PARTICLE_WIDTH, .Height = PARTICLE_WIDTH, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA start = {.pSysMem = sorted_texels.data(), .SysMemPitch = PARTICLE_WIDTH * 16};
    ComPtr<ID3D11Texture2D> texture;
    Must(device->CreateTexture2D(&desc, &start, texture.GetAddressOf()), "the sorted list");
    Must(device->CreateShaderResourceView(texture.Get(), nullptr, sorted_view.GetAddressOf()), "the sorted list's view");
  }
  std::vector<float> camera(size_t{36} * 4);
  camera[1] = 2.f;
  const std::vector<float> shared = {float{EMITTER_WIDTH}, float{PARTICLE_WIDTH}, float{PARTICLE_WIDTH}, float{ALIVE}};
  const std::vector<float> axes = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  std::vector<uint32_t> behaviours(2048);
  std::vector<uint32_t> table(size_t{3584} * 4);
  const auto put = [&](size_t row, std::array<float, 4> values) { std::memcpy(&table[row * 4], values.data(), 16); };
  for (size_t emitter = 0; emitter < 512; ++emitter) {
    behaviours[emitter * 4] = Whole(32);
    behaviours[(emitter * 4) + 1] = Whole(4);
    behaviours[(emitter * 4) + 2] = Whole(4);
    put(emitter, {Range(0.f, 2.f), Range(2.f, 5.f), Range(200.f, 300.f), Range(300.f, 400.f)});
    for (const size_t block : {512, 1024, 3072}) put(block + emitter, {Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f)});
    put(1536 + emitter, {Range(0.25f, 1.f), Range(0.25f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f)});
    const std::array<uint32_t, 4> cells = {1 + Whole(4), 1 + Whole(4), 1 + Whole(16), Whole(2)};
    std::memcpy(&table[(2048 + emitter) * 4], cells.data(), 16);
    for (size_t flag = 0; flag < 4; ++flag) table[((2560 + emitter) * 4) + flag] = Whole(2);
  }
  const std::array<ComPtr<ID3D11Buffer>, 5> constants = {MakeBuffer(camera, D3D11_BIND_CONSTANT_BUFFER), MakeBuffer(shared, D3D11_BIND_CONSTANT_BUFFER),
                                                         MakeBuffer(axes, D3D11_BIND_CONSTANT_BUFFER), MakeBuffer(behaviours, D3D11_BIND_CONSTANT_BUFFER),
                                                         MakeBuffer(table, D3D11_BIND_CONSTANT_BUFFER)};
  for (UINT slot = 0; slot < constants.size(); ++slot) context->VSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 4> views = {emitter_view.Get(), particle_view.Get(), sorted_view.Get(), constants_view.Get()};
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Must(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "sampler");
  const std::vector<ID3D11SamplerState*> samplers(16, sampler.Get());
  context->VSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->VSSetSamplers(0, 16, samplers.data());
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
}

// Smoke's blend, and pictures and constants to capture (the inputs' test binds its own).
void BindSmoke() {
  D3D11_BLEND_DESC desc = {};
  desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD,
                          .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  ComPtr<ID3D11BlendState> blend;
  Must(device->CreateBlendState(&desc, blend.GetAddressOf()), "blend");
  context->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFF);
}

// What the bound vertex shader (its bytes `code`) writes at one output, streamed alone.
std::vector<uint32_t> StreamAlone(const std::vector<uint8_t>& code, const char* semantic, UINT index, UINT components, const std::array<UINT, 4>& draws) {
  const D3D11_SO_DECLARATION_ENTRY entry = {.SemanticName = semantic, .SemanticIndex = index, .ComponentCount = static_cast<BYTE>(components)};
  const UINT stride = components * 4;
  const UINT records = draws[0] + draws[2];
  ComPtr<ID3D11GeometryShader> output;
  Must(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &entry, 1, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, output.GetAddressOf()), semantic);
  const auto buffer = MakeBuffer(std::vector<uint32_t>(size_t{records} * components), D3D11_BIND_STREAM_OUTPUT);
  constexpr UINT START = 0;
  context->GSSetShader(output.Get(), nullptr, 0);
  context->SOSetTargets(1, buffer.GetAddressOf(), &START);
  context->Draw(draws[0], draws[1]);
  context->Draw(draws[2], draws[3]);
  ID3D11Buffer* none = nullptr;
  context->SOSetTargets(1, &none, &START);
  context->GSSetShader(nullptr, nullptr, 0);
  return ReadBuffer<uint32_t>(buffer.Get(), size_t{records} * components);
}

void Stream() {
  auto& runtime = scene::internal::runtime;
  constexpr std::array<UINT, 4> DRAWS = {120, 0, 80, 90};  // two draws: how many, from which particle on
  constexpr size_t WORDS = size_t{DRAWS[0] + DRAWS[2]} * 12;
  BindPipeline(scene::LIT_PARTICLE_PIXEL_SHADERS[0].hash, reshade::api::pipeline_stage::pixel_shader);
  for (const uint32_t hash : scene::PARTICLE_VERTEX_SHADER_HASHES) {
    BindPipeline(hash, reshade::api::pipeline_stage::vertex_shader);
    BindParticles(hash);
    std::array<std::vector<uint32_t>, 2> first;
    std::vector<uint32_t> second;
    for (const bool cards : {false, true}) {
      for (auto& shader : vertex_shaders) shader.cards = cards;
      runtime.particle_stream = {};
      NextFrame();
      GameDraw(DRAWS[0], DRAWS[1]);
      GameDraw(DRAWS[2], DRAWS[3]);
      Check(runtime.particles == DRAWS[0] + DRAWS[2] && runtime.particle_stream.particles, std::format("{:08X}, {} buffer(s): {} particles captured", hash, cards ? 2 : 1, runtime.particles));
      first[cards ? 1 : 0] = ReadBuffer<uint32_t>(runtime.particle_stream.particles.Get(), WORDS);
      Check((runtime.particle_stream.cards.particles != nullptr) == cards, "the second buffer only where it is asked for");
      if (runtime.particle_stream.cards.particles) second = ReadBuffer<uint32_t>(runtime.particle_stream.cards.particles.Get(), WORDS);
    }
    Check(first[0] == first[1], std::format("{:08X}: the first buffer's bytes with one and with two", hash));
    // Both buffers against the shader's outputs one by one.
    struct Part {
      const char* semantic;
      UINT index;
      UINT components;
    };
    constexpr std::array<std::array<Part, 4>, 2> PARTS = {{{{{"SV_POSITION", 0, 4}, {"COLOR", 0, 4}, {"TEXCOORD", 3, 3}, {"TEXCOORD", 0, 1}}},
                                                           {{{"TEXCOORD", 2, 4}, {"TEXCOORD", 4, 2}, {"TEXCOORD", 6, 3}, {"TEXCOORD", 1, 3}}}}};
    const auto code = LoadShader(hash);
    for (size_t buffer = 0; buffer < 2; ++buffer) {
      std::vector<uint32_t> want(WORDS);
      size_t place = 0;
      size_t varied = 0;
      for (const Part& part : PARTS[buffer]) {
        const auto alone = StreamAlone(code, part.semantic, part.index, part.components, DRAWS);
        for (size_t word = 0; word < alone.size(); ++word) want[((word / part.components) * 12) + place + (word % part.components)] = alone[word];
        varied += std::ranges::any_of(alone, [&](uint32_t value) { return value != alone[0]; }) ? 1 : 0;
        place += part.components;
      }
      const auto& have = (buffer == 0 ? first[1] : second);
      size_t wrong = (have.size() == want.size()) ? 0 : want.size();
      for (size_t word = 0; word < have.size() && wrong != want.size(); ++word) wrong += (have[word] != want[word]) ? 1 : 0;
      Check(wrong == 0 && varied >= 3, std::format("{:08X}: buffer {} is the shader's own outputs in both draws ({} of {} words wrong, {} of 4 outputs vary)", hash, buffer, wrong, want.size(), varied));
    }
  }
  for (auto& shader : vertex_shaders) shader.cards = true;
}

void Inputs() {
  auto& runtime = scene::internal::runtime;
  auto& cards = runtime.particle_stream.cards;
  const uint32_t vertex_shader = scene::PARTICLE_VERTEX_SHADER_HASHES[0];
  BindPipeline(vertex_shader, reshade::api::pipeline_stage::vertex_shader);
  BindParticles(vertex_shader);
  // Each slot's own picture array and constants, every row another number.
  std::array<ComPtr<ID3D11ShaderResourceView>, 8> pictures;
  std::array<std::vector<uint32_t>, 8> tables;
  std::array<ComPtr<ID3D11Buffer>, 8> constants;
  for (uint32_t slot = 0; slot < 8; ++slot) {
    pictures[slot] = TextureArray(4, 2, std::vector<float>(size_t{4} * 4 * 2 * 4, static_cast<float>(slot)));
    tables[slot].resize(size_t{3072} * 4);
    for (uint32_t word = 0; word < tables[slot].size(); ++word) tables[slot][word] = (slot << 24) | word;
    constants[slot] = MakeBuffer(tables[slot], D3D11_BIND_CONSTANT_BUFFER);
    context->PSSetShaderResources(slot, 1, pictures[slot].GetAddressOf());
    context->PSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  }
  std::vector<uint32_t> translation(size_t{1024} * 4);
  for (uint32_t word = 0; word < translation.size(); ++word) translation[word] = 0x55000000u | word;
  const auto translation_buffer = MakeBuffer(translation, D3D11_BIND_CONSTANT_BUFFER);
  context->GSSetConstantBuffers(2, 1, translation_buffer.GetAddressOf());
  const auto slice = [](const std::vector<uint32_t>& table, size_t row) { return std::vector<uint32_t>(table.begin() + (row * 4), table.begin() + ((row + 512) * 4)); };
  for (const auto& listed : scene::LIT_PARTICLE_PIXEL_SHADERS) {
    const auto code = LoadShader(listed.hash);
    ComPtr<ID3D11ShaderReflection> reflection;
    Must(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())), "reflection");
    D3D11_SHADER_INPUT_BIND_DESC picture = {};
    D3D11_SHADER_INPUT_BIND_DESC emitters = {};
    Must(reflection->GetResourceBindingDescByName("g_tex_diffuse", &picture), std::format("{:08X}: g_tex_diffuse", listed.hash));
    Must(reflection->GetResourceBindingDescByName("cb_vfx_emitter_constants_ps", &emitters), std::format("{:08X}: its emitters' constants", listed.hash));
    BindPipeline(listed.hash, reshade::api::pipeline_stage::pixel_shader);
    NextFrame();
    GameDraw(ALIVE, 0);
    const bool taken = cards.ready && cards.pictures == pictures[picture.BindPoint];
    const bool copied = taken && ReadBuffer<uint32_t>(cards.translation.Get(), 2048) == slice(translation, 0)
                        && ReadBuffer<uint32_t>(cards.legacy.Get(), 2048) == slice(tables[emitters.BindPoint], 1536)
                        && ReadBuffer<uint32_t>(cards.lighting.Get(), 2048) == slice(tables[emitters.BindPoint], 2048);
    Check(taken && copied, std::format("{:08X}: the pictures at t{}{}, the constants of b{}{}", listed.hash, picture.BindPoint, taken ? "" : " NOT TAKEN", emitters.BindPoint,
                                       copied ? "" : " NOT COPIED"));
  }
  // The last shader's slots from here on.
  const auto& last = scene::LIT_PARTICLE_PIXEL_SHADERS.back();
  ID3D11ShaderResourceView* const none = nullptr;
  const auto lines_with = [](const char* text) { return std::ranges::count_if(log_lines, [&](const std::string& line) { return line.contains(text); }); };
  // The same array through another view: cards; another array in the same frame: round puffs, one line.
  ComPtr<ID3D11Resource> array;
  ComPtr<ID3D11ShaderResourceView> second_view;
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
  pictures[last.diffuse]->GetResource(array.GetAddressOf());
  pictures[last.diffuse]->GetDesc(&view_desc);
  Must(device->CreateShaderResourceView(array.Get(), &view_desc, second_view.GetAddressOf()), "a second view");
  for (int turn = 0; turn < 2; ++turn) {
    context->PSSetShaderResources(last.diffuse, 1, pictures[last.diffuse].GetAddressOf());
    NextFrame();
    GameDraw(100, 0);
    context->PSSetShaderResources(last.diffuse, 1, second_view.GetAddressOf());
    GameDraw(25, 0);
    const bool before = cards.ready && runtime.particles == 125;
    context->PSSetShaderResources(last.diffuse, 1, pictures[0].GetAddressOf());
    GameDraw(25, 0);
    const uint32_t without = runtime.particles;
    context->PSSetShaderResources(last.diffuse, 1, second_view.GetAddressOf());
    GameDraw(25, 0);  // the first's again: this frame stays round
    Check(before && without == 150 && !cards.ready && !cards.pictures && runtime.particles == 175, std::format("another view of the first's pictures: ready; another picture array: round puffs, no particle lost ({}, {})", without, runtime.particles));
  }
  Check(lines_with("other pictures") == 1, "one log line for it");
  // No picture bound: this frame has round puffs and holds nothing of the last one's.
  context->PSSetShaderResources(last.diffuse, 1, &none);
  NextFrame();
  GameDraw(100, 0);
  Check(!cards.ready && !cards.pictures && runtime.particles == 100, "no picture bound: not ready, last frame's pictures gone, the particles captured");
  context->PSSetShaderResources(last.diffuse, 1, pictures[last.diffuse].GetAddressOf());
  const auto short_constants = MakeBuffer(std::vector<uint32_t>(size_t{2048} * 4), D3D11_BIND_CONSTANT_BUFFER);
  context->PSSetConstantBuffers(last.constants, 1, short_constants.GetAddressOf());
  for (int turn = 0; turn < 2; ++turn) {
    NextFrame();
    GameDraw(100, 0);
    Check(!cards.ready && runtime.particles == 100, "constants too small: not ready, the particles captured");
  }
  Check(lines_with("constants are") == 1, "one log line for it");
  context->PSSetConstantBuffers(last.constants, 1, constants[last.constants].GetAddressOf());
  // The behaviours a row short: with zeros in their place no card would be drawn at all.
  ComPtr<ID3D11Buffer> behaviours;
  context->VSGetConstantBuffers(3, 1, behaviours.GetAddressOf());
  const auto short_behaviours = MakeBuffer(std::vector<uint32_t>(size_t{511} * 4), D3D11_BIND_CONSTANT_BUFFER);
  context->VSSetConstantBuffers(3, 1, short_behaviours.GetAddressOf());
  NextFrame();
  GameDraw(100, 0);
  Check(!cards.ready && !cards.pictures && runtime.particles == 100, "behaviours too small: not ready, the particles captured");
  context->VSSetConstantBuffers(3, 1, behaviours.GetAddressOf());
  NextFrame();
  GameDraw(100, 0);
  Check(cards.ready, "all of it bound again: ready");
}

// The sources' include files with one place of one of them changed.
struct ChangedInclude : ID3DInclude {
  std::string file;
  std::string from;
  std::string to;
  int places = 0;
  std::vector<std::unique_ptr<std::string>> texts;
  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override {
    const auto path = sources / name;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return E_FAIL;
    auto& text = *texts.emplace_back(std::make_unique<std::string>(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()));
    if (path.filename() == file) {
      if (const size_t at = text.find(from); at != std::string::npos) {
        text.replace(at, from.size(), to);
        ++places;
      }
    }
    *data = text.data();
    *bytes = static_cast<UINT>(text.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(LPCVOID) override { return S_OK; }
};

using Vector = std::array<double, 3>;
double Dot(const Vector& a, const float* b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

void Geometry() {
  auto& runtime = scene::internal::runtime;
  constexpr uint32_t COUNT = 4096;
  constexpr uint32_t CELLS = 64;  // a side: each particle has a cell of its own, by which it is found again
  constexpr uint32_t EMITTERS = 512;
  constexpr uint32_t PICTURED = 0x20000u;
  constexpr uint32_t LIT = 0x200000u;
  constexpr float LEAST = scene::internal::SMOKE_LEAST;
  // An emitter's kind: 0 to 2 a billboard's modes, 3 to 8 the velocity's, 9 none of both.
  std::vector<uint32_t> behaviours(size_t{EMITTERS} * 4);
  std::vector<float> translation(size_t{1024} * 4);  // the second half (params1) 0: corners in the world
  std::vector<float> legacy(size_t{EMITTERS} * 4);
  const auto kind_of = [](uint32_t emitter) { return emitter % 10; };
  for (uint32_t emitter = 0; emitter < EMITTERS; ++emitter) {
    const uint32_t kind = kind_of(emitter);
    const uint32_t turn = emitter / 10;
    behaviours[size_t{emitter} * 4] = (kind < 3 ? 256u : (kind < 9 ? 512u : 0u)) | (turn % 8 == 1 ? 0u : PICTURED) | (turn % 8 >= 6 ? LIT : 0u);
    behaviours[(size_t{emitter} * 4) + 1] = 2 + (emitter % 3);
    const std::array<std::array<float, 2>, 3> pivots = {{{0.5f, 0.5f}, {0.5f, 0.f}, {0.f, 0.5f}}};
    translation[size_t{emitter} * 4] = pivots[turn % 3][0];
    translation[(size_t{emitter} * 4) + 1] = pivots[turn % 3][1];
    translation[(size_t{emitter} * 4) + 2] = static_cast<float>(kind < 3 ? kind : (kind < 9 ? kind - 3 : 0));
    translation[(size_t{emitter} * 4) + 3] = Range(0.f, 0.5f);
    // Added to the scene only when lit with both; a light's row without the lit bit says nothing.
    legacy[size_t{emitter} * 4] = (turn % 8 == 6) ? 0.f : 1.f;
    legacy[(size_t{emitter} * 4) + 1] = (turn % 8 >= 5) ? 1.f : 0.f;
  }
  std::vector<float> particles(size_t{COUNT} * 12);
  std::vector<float> card_floats(size_t{COUNT} * 12);
  for (uint32_t index = 0; index < COUNT; ++index) {
    float* particle = &particles[size_t{index} * 12];
    float* card = &card_floats[size_t{index} * 12];
    for (size_t axis = 0; axis < 3; ++axis) particle[axis] = Range(-5.f, 5.f);
    particle[3] = 0.5f;
    particle[4] = particle[5] = particle[6] = 1.f;
    particle[7] = (index % 16 == 0) ? 0.f : Range(0.f, 1.2f);
    particle[8] = Range(0.1f, 40.f);
    particle[9] = (index % 3 == 0) ? Range(0.1f, 40.f) : particle[8];
    particle[10] = (index % 3 == 0) ? Range(0.1f, 40.f) : particle[8];
    particle[11] = static_cast<float>(index % EMITTERS);
    const uint32_t next = Whole(COUNT);
    const float turn = (index % 2 == 0) ? Range(0.f, 6.2831f) : 0.f;
    const float speed = (index % 32 == 1) ? 0.f : Range(0.05f, 30.f);
    Vector way = {Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f)};
    const double length = std::max(std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2])), 1e-3);
    const std::array<float, 12> values = {float(index % CELLS) / CELLS, float(index / CELLS) / CELLS, 1.f / CELLS, 1.f / CELLS, std::cos(turn), std::sin(turn),
                                          float(next % CELLS) / CELLS, float(next / CELLS) / CELLS, Range(0.f, 1.f), float(way[0] / length) * speed,
                                          float(way[1] / length) * speed, float(way[2] / length) * speed};
    std::ranges::copy(values, card);
  }
  const auto particle_view = Texels(particles);
  const auto card_view = Texels(card_floats);
  const auto behaviours_buffer = MakeBuffer(behaviours, D3D11_BIND_CONSTANT_BUFFER);
  const auto translation_buffer = MakeBuffer(translation, D3D11_BIND_CONSTANT_BUFFER);

  // A frame of the add-on's: the particles in its stream, a sun draw. The camera at the origin: rows that give (x, y, 1).
  runtime.particle_stream = {};
  auto& stream = runtime.particle_stream;
  stream.srv = particle_view;
  stream.behaviours = behaviours_buffer;
  stream.cards.srv = card_view;
  stream.cards.translation = MakeBuffer(std::vector<float>(translation.begin(), translation.begin() + (EMITTERS * 4)), D3D11_BIND_CONSTANT_BUFFER);
  stream.cards.legacy = MakeBuffer(legacy, D3D11_BIND_CONSTANT_BUFFER);
  stream.cards.lighting = MakeBuffer(std::vector<float>(size_t{EMITTERS} * 4), D3D11_BIND_CONSTANT_BUFFER);
  stream.cards.pictures = TextureArray(4, 8, std::vector<float>(size_t{4} * 4 * 8 * 4, 0.5f));
  stream.cards.ready = true;
  std::vector<float> camera(size_t{36} * 4);
  camera[21 * 4] = camera[(22 * 4) + 1] = camera[(23 * 4) + 3] = camera[(24 * 4) + 3] = 1.f;
  const auto camera_buffer = MakeBuffer(camera, D3D11_BIND_CONSTANT_BUFFER);
  const std::vector<float> lighting = {-0.48f, -0.6f, -0.64f, 0.f, 0.f, 0.f, 0.f, 0.f};
  const auto lighting_buffer = MakeBuffer(lighting, D3D11_BIND_CONSTANT_BUFFER);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const std::vector<float> depth_values(size_t{64} * 64, 0.5f);
  const D3D11_SUBRESOURCE_DATA depth_start = {.pSysMem = depth_values.data(), .SysMemPitch = 64 * 4};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  Must(device->CreateTexture2D(&depth_desc, &depth_start, depth.GetAddressOf()), "depth");
  Must(device->CreateShaderResourceView(depth.Get(), nullptr, depth_view.GetAddressOf()), "depth view");
  struct Puff {  // smoke_cards.hlsli SmokeCardPuff
    std::array<float, 3> place;
    float opacity;
    std::array<float, 2> side;
    std::array<float, 2> height;
    std::array<float, 4> cell;
    std::array<float, 2> next_cell;
    float radius;
    float slice;
  };
  static_assert(sizeof(Puff) == 64);
  auto& objects = smoke::internal::runtime.objects;
  const auto list_puffs = [&] {
    runtime.frame = 100;
    runtime.particles_frame = 99;
    runtime.particles = COUNT;
    smoke::Update({.strength = 1.f, .quality = 2.f});
    context->PSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
    context->PSSetConstantBuffers(2, 1, lighting_buffer.GetAddressOf());
    Check(smoke::Occlusion(context.Get(), nullptr, {.camera_slot = 0, .lighting_slot = 2, .sun_direction = 0}, depth_view.Get()) != nullptr && objects.cards.list, "the map was drawn with cards");
    const auto arguments = ReadBuffer<uint32_t>(objects.arguments.Get(), 4);
    return ReadView<Puff>(objects.cards.srv.Get(), std::min(arguments[0], COUNT));
  };
  auto puffs = list_puffs();
  const auto view = ReadView<std::array<float, 16>>(objects.view_srv.Get(), 1)[0];
  // How many texels of the shade keep a mark, in the groups of a 20 x 12 view and past them.
  const auto marks_left = [&](UINT render_width, UINT render_height) {
    constexpr std::array<FLOAT, 4> MARK = {0.25f, 0.25f, 0.25f, 0.25f};
    context->ClearUnorderedAccessViewFloat(objects.dimmed_uav.Get(), MARK.data());
    twattila::frame_history::render_width = render_width;
    twattila::frame_history::render_height = render_height;
    list_puffs();
    twattila::frame_history::render_width = 0;
    twattila::frame_history::render_height = 0;
    ComPtr<ID3D11Resource> shade;
    objects.dimmed_srv->GetResource(shade.GetAddressOf());
    const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_UNORM, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> copy;
    Must(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()), "the shade's copy");
    context->CopyResource(copy.Get(), shade.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map the shade");
    std::array<int, 2> left = {};
    for (UINT y = 0; y < desc.Height; ++y) {
      const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (UINT x = 0; x < desc.Width; ++x) left[(x < 24 && y < 16) ? 0 : 1] += (row[x] == 16384) ? 1 : 0;
    }
    context->Unmap(copy.Get(), 0);
    return left;
  };
  constexpr int PAST = (64 * 64) - (24 * 16);
  const auto below = marks_left(20, 12);
  Check(below[0] == 0 && below[1] == PAST, std::format("a 20 x 12 view of 64 x 64: {} texels of its groups not written (bar 0), {} past them left alone (bar {})", below[0], below[1], PAST));
  const auto whole = marks_left(0, 0);
  Check(whole[0] == 0 && whole[1] == 0, std::format("CONTROL at 100 % {} texels are not written (bar 0)", whole[0] + whole[1]));
  const float* right = &view[0];
  const float* up = &view[4];
  const float* toward = &view[8];

  // The game's geometry shader: the sun its camera, turned toward it, its place in the camera's position alone.
  constexpr std::string_view FEED = R"(
Buffer<float4> particles : register(t0); Buffer<float4> cards : register(t1);
struct Out { float4 place : SV_POSITION; float4 colour : COLOR0; float4 emitter : TEXCOORD0; float4 velocity : TEXCOORD1; float4 cell : TEXCOORD2; float4 size : TEXCOORD3;
             float4 turn : TEXCOORD4; float3 random : TEXCOORD5; float3 next : TEXCOORD6; };
Out main(uint id : SV_VertexID) {
  Out o; const float4 size = particles[id * 3 + 2], turn = cards[id * 3 + 1], last = cards[id * 3 + 2];
  o.place = particles[id * 3]; o.colour = particles[id * 3 + 1]; o.emitter = float4(size.w, 0, 0, 0); o.velocity = float4(last.yzw, 0); o.cell = cards[id * 3];
  o.size = float4(size.xyz, 0); o.turn = float4(turn.x, turn.y, -turn.y, turn.x); o.random = 0; o.next = float3(turn.zw, last.x); return o; })";
  ComPtr<ID3DBlob> feed;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(FEED.data(), FEED.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, feed.GetAddressOf(), errors.GetAddressOf()))) {
    Must(E_FAIL, static_cast<const char*>(errors->GetBufferPointer()));
  }
  ComPtr<ID3D11VertexShader> feed_shader;
  Must(device->CreateVertexShader(feed->GetBufferPointer(), feed->GetBufferSize(), nullptr, feed_shader.GetAddressOf()), "feed");
  const auto geometry_code = LoadShader(0x6B5F2587);
  const std::array<D3D11_SO_DECLARATION_ENTRY, 3> entries = {{{.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 3},
                                                              {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 2},
                                                              {.SemanticName = "TEXCOORD", .SemanticIndex = 6, .ComponentCount = 2}}};
  constexpr UINT STRIDE = 28;
  ComPtr<ID3D11GeometryShader> geometry_shader;
  Must(device->CreateGeometryShaderWithStreamOutput(geometry_code.data(), geometry_code.size(), entries.data(), 3, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                    geometry_shader.GetAddressOf()), "the game's geometry shader");
  std::vector<float> game_camera(size_t{30} * 4);
  const auto put_row = [&](size_t row, std::array<float, 4> values) { std::ranges::copy(values, &game_camera[row * 4]); };
  put_row(0, {toward[0] * 1.0e8f, toward[1] * 1.0e8f, toward[2] * 1.0e8f, 1.f});
  for (const size_t block : {1, 9}) {  // the view, and with the projection (1) after it
    put_row(block, {-right[0], -right[1], -right[2], 0.f});
    put_row(block + 1, {up[0], up[1], up[2], 0.f});
    put_row(block + 2, {-toward[0], -toward[1], -toward[2], 0.f});
    put_row(block + 3, {0.f, 0.f, 0.f, 1.f});
  }
  for (size_t axis = 0; axis < 4; ++axis) game_camera[((5 + axis) * 4) + axis] = 1.f;
  for (size_t axis = 0; axis < 3; ++axis) put_row(13 + axis, {-right[axis], up[axis], -toward[axis], 0.f});
  put_row(16, {0.f, 0.f, 0.f, 1.f});
  const auto game_camera_buffer = MakeBuffer(game_camera, D3D11_BIND_CONSTANT_BUFFER);
  const auto corners_buffer = MakeBuffer(std::vector<float>(size_t{COUNT} * 6 * 7), D3D11_BIND_STREAM_OUTPUT);
  const std::array<ID3D11Buffer*, 3> geometry_constants = {game_camera_buffer.Get(), behaviours_buffer.Get(), translation_buffer.Get()};
  const std::array<ID3D11ShaderResourceView*, 2> feed_views = {particle_view.Get(), card_view.Get()};
  const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_SO_STATISTICS};
  ComPtr<ID3D11Query> query;
  Must(device->CreateQuery(&query_desc, query.GetAddressOf()), "query");
  constexpr UINT START = 0;
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->VSSetShader(feed_shader.Get(), nullptr, 0);
  context->VSSetShaderResources(0, 2, feed_views.data());
  context->GSSetShader(geometry_shader.Get(), nullptr, 0);
  context->GSSetConstantBuffers(0, 3, geometry_constants.data());
  context->SOSetTargets(1, corners_buffer.GetAddressOf(), &START);
  context->Begin(query.Get());
  context->Draw(COUNT, 0);
  context->End(query.Get());
  context->ClearState();
  D3D11_QUERY_DATA_SO_STATISTICS written = {};
  while (context->GetData(query.Get(), &written, sizeof(written), 0) == S_FALSE) Sleep(0);
  const auto corners = ReadBuffer<float>(corners_buffer.Get(), size_t{written.NumPrimitivesWritten} * 3 * 7);
  Check(written.NumPrimitivesWritten == written.PrimitivesStorageNeeded && written.NumPrimitivesWritten > COUNT, std::format("the game's shader wrote {} triangles", written.NumPrimitivesWritten));

  // A particle by its cell (a corner's place in the picture lies on its cell's rim, so by the order the corners come in: six each).
  size_t corner_count = 0;
  const auto judge = [&](const std::vector<Puff>& listed) {
    std::vector<const Puff*> puff_of(COUNT);
    for (const Puff& puff : listed) {
      const auto index = static_cast<size_t>((puff.cell[0] * CELLS) + 0.5f) + (static_cast<size_t>((puff.cell[1] * CELLS) + 0.5f) * CELLS);
      if (index < COUNT) puff_of[index] = &puff;
    }
    struct Tally {
      int cards = 0;
      int off = 0;
      int picture_off = 0;
      int deep_off = 0;
      double worst = 0.;
    };
    std::array<Tally, 9> kinds = {};
    int left_out_wrong = 0;
    int values_wrong = 0;
    size_t corner_at = 0;
    for (uint32_t index = 0; index < COUNT; ++index) {
      const float* particle = &particles[size_t{index} * 12];
      const float* card = &card_floats[size_t{index} * 12];
      const auto emitter = static_cast<uint32_t>(particle[11]);
      const uint32_t kind = kind_of(emitter);
      const uint32_t bits = behaviours[size_t{emitter} * 4];
      const float opacity = particle[7];
      const bool drawn = opacity > 0.01f;  // the game's own test
      const size_t first = corner_at;
      if (drawn) corner_at += 6;
      const float weight = std::min(opacity, 1.f) * particle[8] * particle[9];
      if (std::abs(weight - LEAST) < 1e-4f) continue;
      const bool added = (bits & LIT) != 0 && legacy[size_t{emitter} * 4] != 0.f && legacy[(size_t{emitter} * 4) + 1] != 0.f;
      const bool moves = card[9] != 0.f || card[10] != 0.f || card[11] != 0.f;
      const bool shown = drawn && !added && kind != 9 && (kind < 3 || moves) && weight > LEAST;
      const Puff* puff = puff_of[index];
      left_out_wrong += ((puff != nullptr) != shown) ? 1 : 0;
      if (puff == nullptr || !shown || first + 6 > corners.size() / 7) continue;
      const float slice = static_cast<float>(behaviours[(size_t{emitter} * 4) + 1]) + std::min(card[8], 0.999f);
      const bool values = std::abs(puff->slice - ((bits & PICTURED) != 0 ? slice : -1.f)) < 1e-5f
                          && std::abs(puff->opacity - (opacity * std::clamp((weight / LEAST) - 1.f, 0.f, 1.f))) < 1e-4f && puff->next_cell[0] == card[6] && puff->next_cell[1] == card[7];
      values_wrong += values ? 0 : 1;
      Tally& tally = kinds[kind];
      ++tally.cards;
      const double longer = 2. * std::max(std::hypot(puff->side[0], puff->side[1]), std::hypot(puff->height[0], puff->height[1]));
      double off = 0.;
      double depth_sum = 0.;
      bool picture = true;
      double size = longer;
      std::array<Vector, 6> places = {};
      for (size_t corner = 0; corner < 6; ++corner) {
        const float* game = &corners[(first + corner) * 7];
        places[corner] = {game[0], game[1], game[2]};
        const float u = (game[3] - card[0]) * CELLS;
        const float v = (game[4] - card[1]) * CELLS;
        // The card's place in its picture, as smoke_cards_splat_gs gives it: u along the side, v against the height.
        picture = picture && (u == 0.f || u == 1.f) && (v == 0.f || v == 1.f) && game[5] == card[6] + (u / CELLS) && game[6] == card[7] + (v / CELLS);
        const double along = (2. * u) - 1.;
        const double high = 1. - (2. * v);
        off = std::max({off, std::abs(Dot(places[corner], right) - (puff->place[0] + (puff->side[0] * along) + (puff->height[0] * high))),
                        std::abs(Dot(places[corner], up) - (puff->place[1] + (puff->side[1] * along) + (puff->height[1] * high)))});
      }
      // Four corners in six: the two shared ones lie across from each other, so the box's middle.
      double nearest = 1e30;
      double farthest = -1e30;
      for (const Vector& place : places) {
        const double deep = Dot(place, toward);
        nearest = std::min(nearest, deep);
        farthest = std::max(farthest, deep);
        for (const Vector& other : places) size = std::max(size, std::hypot(place[0] - other[0], place[1] - other[1], place[2] - other[2]) / std::sqrt(2.));
      }
      depth_sum = (nearest + farthest) * 0.5;
      const double bar = 0.002 + (size * 1e-4);
      tally.worst = std::max(tally.worst, off);
      tally.off += (off <= bar) ? 0 : 1;
      tally.picture_off += picture ? 0 : 1;
      tally.deep_off += (kind == 8 || std::abs(depth_sum - puff->place[2]) <= bar) ? 0 : 1;
    }
    corner_count = corner_at;
    std::array<int, 5> sums = {left_out_wrong, values_wrong};
    for (size_t kind = 0; kind < kinds.size(); ++kind) {
      const Tally& tally = kinds[kind];
      std::printf("  %s mode %zu: %d cards, %d off across the sun (worst %.5f m), %d off in the picture, %d off in depth\n", kind < 3 ? "billboard" : "velocity", kind < 3 ? kind : kind - 3,
                  tally.cards, tally.off, tally.worst, tally.picture_off, tally.deep_off);
      sums[2] += tally.off;
      sums[3] += tally.picture_off + tally.deep_off;
      sums[4] += (tally.cards >= 100) ? 1 : 0;
    }
    std::printf("  left out or kept wrongly %d, opacity, slice, mix or next cell wrong %d\n", left_out_wrong, values_wrong);
    return sums;
  };
  const auto sums = judge(puffs);
  Check(corner_count == corners.size() / 7, std::format("the game's shader wrote the {} corners its opacity test leaves", corner_count));
  Check(sums == std::array<int, 5>{0, 0, 0, 0, 9}, std::format("{} puffs: the game's own cards in all nine modes, at least 100 each", puffs.size()));

  // Planted: `up` negated, a mirrored card.
  ChangedInclude include;
  include.file = "smoke_card.hlsli";
  include.from = "const float3 height = (y * turn.x - x * turn.y) * size.y;";
  include.to = "const float3 height = -(y * turn.x - x * turn.y) * size.y;";
  std::ifstream stream_file(sources / "smoke_cards_list.cs_5_0.hlsl", std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(stream_file)), std::istreambuf_iterator<char>());
  ComPtr<ID3DBlob> code;
  errors.Reset();
  if (FAILED(D3DCompile(text.data(), text.size(), "smoke_cards_list", nullptr, &include, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    Must(E_FAIL, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "the planted shader");
  }
  Check(include.places == 1, "the planted fault's place is there once");
  Must(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, objects.cards.list.ReleaseAndGetAddressOf()), "the planted shader");
  puffs = list_puffs();
  const auto fault = judge(puffs);
  Check(fault[2] > static_cast<int>(puffs.size() / 2), std::format("CAUGHT a mirrored card: {} of {} off across the sun", fault[2], puffs.size()));
}

#ifdef PLANTED
// Both shaders' outputs asked for two buffers, the second shader's refused (fault 3): one buffer each, nothing lost.
void Refused() {
  auto& runtime = scene::internal::runtime;
  BindPipeline(scene::LIT_PARTICLE_PIXEL_SHADERS[0].hash, reshade::api::pipeline_stage::pixel_shader);
  runtime.particle_stream = {};
  for (const uint32_t hash : scene::PARTICLE_VERTEX_SHADER_HASHES) {
    BindPipeline(hash, reshade::api::pipeline_stage::vertex_shader);
    BindParticles(hash);
    NextFrame();
    GameDraw(ALIVE, 0);
    const auto words = ReadBuffer<uint32_t>(runtime.particle_stream.particles.Get(), size_t{ALIVE} * 12);
    size_t empty = 0;
    for (size_t particle = 0; particle < ALIVE; ++particle) empty += std::ranges::all_of(&words[particle * 12], &words[particle * 12] + 12, [](uint32_t word) { return word == 0; }) ? 1 : 0;
    Check(empty == 0 && !runtime.particle_stream.cards.srv && !runtime.particle_stream.cards.ready, std::format("{:08X}, two buffers refused: round puffs, {} of {} particles lost", hash, empty, ALIVE));
    // As a new frame's stream holds what the last wrote: emptied.
    context->UpdateSubresource(runtime.particle_stream.particles.Get(), 0, nullptr, std::vector<uint8_t>(size_t{scene::internal::MAX_PARTICLES} * 48).data(), 0, 0);
  }
}

void Faults() {
  const auto caught = [](std::vector<int> which, void (*part)(), const char* by, const std::string& what) {
    planted = std::move(which);
    failed.clear();
    expected = true;
    part();
    expected = false;
    planted.clear();
    Check(std::ranges::any_of(failed, [&](const std::string& line) { return line.contains(by); }), "CAUGHT " + what);
  };
  caught({1}, Stream, "buffer 1 is", "the second buffer always from its start");
  caught({2}, Inputs, "F9D9D3FB", "a picture's slot of another shader");
  caught({5}, Inputs, "behaviours too small", "the cards on without their behaviours");
  caught({6}, Inputs, "no particle lost", "a draw with another picture array left out");
  planted = {3};
  Refused();
  caught({3, 4}, Refused, "refused", "outputs of two buffers kept with one bound");
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  dumps = argv[1];
  sources = argv[2];
  const auto adapter = tw_test::Adapter();
  if (adapter == nullptr) return 3;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  Must(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()), "device");
  ComPtr<ID3D11InfoQueue> messages;
  Must(device.As(&messages), "the debug layer");
  messages->SetMessageCountLimit(UINT64_MAX);
  game_device.native = device;
  game_list.owner = &game_device;
  game_list.native = context;

  // As Attila's add-on attaches.
  for (auto& shader : vertex_shaders) shader.cards = true;
  scene::InstallSmokeShadows(vertex_shaders, scene::LIT_PARTICLE_PIXEL_SHADERS);
  smoke::SetCardShaders({.list = __smoke_cards_list, .vertex = __smoke_cards_splat_vs, .geometry = __smoke_cards_splat_gs, .pixel = __smoke_cards_splat});
  renodx::utils::command_action::Use(DLL_PROCESS_ATTACH);
  Invoke<api_event::init_device>(static_cast<reshade::api::device*>(&game_device));
  Invoke<api_event::init_command_list>(static_cast<reshade::api::command_list*>(&game_list));
  for (const uint32_t hash : scene::PARTICLE_VERTEX_SHADER_HASHES) MakePipeline(hash, reshade::api::pipeline_subobject_type::vertex_shader);
  for (const auto& shader : scene::LIT_PARTICLE_PIXEL_SHADERS) MakePipeline(shader.hash, reshade::api::pipeline_subobject_type::pixel_shader);
  scene::internal::runtime.settings.stream_particles = true;
  scene::internal::runtime.frame = 10;
  BindSmoke();

  for (int index = 3; index < argc; ++index) {
    const std::string part = argv[index];
    std::printf("== %s\n", part.c_str());
    const ULONGLONG started = GetTickCount64();
    if (part == "stream") {
      Stream();
    } else if (part == "inputs") {
      Inputs();
    } else if (part == "geometry") {
      Geometry();
#ifdef PLANTED
    } else if (part == "faults") {
      Faults();
#endif
    } else {
      return 2;
    }
    std::printf("== %s: %llu ms\n", part.c_str(), GetTickCount64() - started);
  }
  uint64_t bad = 0;
  for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
    SIZE_T bytes = 0;
    messages->GetMessage(index, nullptr, &bytes);
    std::vector<uint8_t> storage(bytes);
    auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
    if (FAILED(messages->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_ERROR) continue;
    if (++bad <= 5) std::printf("debug layer: %.300s\n", message->pDescription);
  }
  Check(bad == 0, std::format("the debug layer: {} errors", bad));
  for (const auto& line : log_lines) std::printf("log: %s\n", line.c_str());
  Check(device->GetDeviceRemovedReason() == S_OK, "the device is there");
  smoke::Uninstall();
  scene::internal::runtime.particle_stream = {};
  std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  // The mocked ReShade's lists and private data go with the process.
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), failures == 0 ? 0 : 1);
  return 0;
}
