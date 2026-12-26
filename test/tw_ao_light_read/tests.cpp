// B5 (d_ao_noise.md 5.1, section 3.7): the lights' read of our AO in place of the game's blurred half size, on a D3D11
// device at 3840 x 2160 with the game's own blurs and one sun light (Attila's ssao.hlsl blur_x B4026AF2, blur_y 6203C824,
// the sun 4816852C, their dumped bytes) and RenoDX's view clones as the game meets them: utils::resource and
// resource_upgrade.hpp attached (use_resource_cloning, the view filter on, as Attila's add-on), ReShade's events called
// from this test as ReShade calls them (each texture's and view's init and destroy, push_descriptors after the game's
// own PSSetShaderResources). A frame: the present (ao_pass::Update), the AO draw (ao_pass's hook; the target then holds a
// new noise pattern: the AO the frame made), blur_x and blur_y (ao_pass's OnOwnBlurDraw, the game's draw unless left out),
// a light binding blur_y's target's view at t5 (s_ssao): "ours" when the view bound after the event is `result`'s clone
// and `result` holds the AO target's view part bit for bit, "the game's" when the game's view stays bound.
// - First frame, GT-VBAO in the main view: the game's (the chain learned, both blurs drawn); then ours, at 100 % and with a
//   67 % view (2560 x 1440). The sun shader drawn with the clone path equals, bit for bit, the sun drawn with a copy of the
//   view part bound itself. CONTROL (clone off): the sun with the game's blurred half size of the same AO differs.
// - The game's AO, a multisampled AO target: the game's. The first frame after each of these reads the right one: GT-VBAO
//   off; GT-VBAO <-> Path-Traced Ambient (no GT-VBAO, no rays alone) while running; the game's SSAO off (no AO draw, no
//   blurs); the rays' AO alone with Ray Reconstruction (ours) and without a denoiser (the game's blur); a resize (new
//   targets; the old views' clones freed with them); the render scale changed; the device lost (every clone taken back);
//   uninstall (every clone taken back); a view of blur_y's target made later, between frames and after blur_y in a frame
//   (ours); a second AO draw and its blurs from another view (the game's there, ours again in the main view the frame after).
// - The game's bindings after every blur hook as before it. Every clone freed once its game view or `result` goes (the
//   device's destroy calls; `result`'s real end, seen by its private data, CONTROL a texture a view still holds), a clone
//   made at the address of a gone view whose entry stays too.
// - The log says that the lights keep the game's blurred AO once blur_y's target has had no view for GAME_BLUR_FRAMES frames in a row, once: a
//   start's first frames have none yet.
// - CONTROL (the read left on at the present): "SSAO off" reads an old frame (the clone).
// tests.exe <the game's dumped csos folder>
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <shared_mutex>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/ao_pass.hpp"
#include "src/games/twattila/shared.h"
#include "src/utils/resource_upgrade.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace action = renodx::utils::command_action;
namespace ao = twattila::ao_pass;
namespace resource = renodx::utils::resource;
namespace upgrade = renodx::utils::resource::upgrade;
using api_event = reshade::addon_event;

// ---- ReShade: the exports the utilities call and the event lists they register in.
static std::array<std::vector<void*>, 512> event_lists;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "AO lights' read test";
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

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr uint32_t BLUR_X = 0xB4026AF2;
constexpr uint32_t BLUR_Y = 0x6203C824;
constexpr UINT AO_SLOT = 5;  // the sun's s_ssao

int failures = 0;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  if (!passed) ++failures;
}

void Require(bool passed, const char* what) {
  if (passed) return;
  std::printf("FAIL setup: %s\n", what);
  std::exit(1);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// ReShade's events as ReShade calls them: every registered handler.
template <api_event EV, typename... Arguments>
void Fire(Arguments... arguments) {
  const std::vector<void*> handlers = event_lists[static_cast<size_t>(EV)];
  for (void* handler : handlers) reinterpret_cast<typename reshade::addon_event_traits<EV>::decl>(handler)(arguments...);
}

// The game's device as ReShade gives it: a view destroyed through it (resource_upgrade.hpp OnAfterDestroy frees a clone
// with its game view) is released, and noted.
struct GameDevice : mock::Device {
  std::vector<uint64_t> destroyed_views;
  std::vector<std::pair<std::array<uint8_t, 16>, uint64_t>> private_data;  // utils::data's per-device records
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    *data = 0u;
    for (const auto& [key, value] : private_data) {
      if (std::memcmp(key.data(), guid, 16) == 0) *data = value;
    }
  }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override {
    std::array<uint8_t, 16> key = {};
    std::memcpy(key.data(), guid, 16);
    std::erase_if(private_data, [&key](const auto& entry) { return entry.first == key; });
    if (data != 0u) private_data.emplace_back(key, data);
  }
  void destroy_resource_view(reshade::api::resource_view view) override {
    reinterpret_cast<IUnknown*>(view.handle)->Release();
    destroyed_views.push_back(view.handle);
  }
};

// An object's real end: D3D11 releases its private data with it, once the views that hold it (without a public
// reference) are gone too; `*ended` set then. Read after ClearState and Flush (the context lets go of what it bound).
class EndWatch final : public IUnknown {
 public:
  explicit EndWatch(bool* ended) : ended_(ended) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
    *out = (id == __uuidof(IUnknown)) ? this : nullptr;
    if (*out == nullptr) return E_NOINTERFACE;
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++count_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --count_;
    if (left == 0) {
      *ended_ = true;
      delete this;
    }
    return left;
  }

 private:
  ULONG count_ = 1;
  bool* ended_;
};

constexpr GUID END_WATCH = {0x6d1f3a52, 0x0b7e, 0x4c1a, {0x9a, 0x51, 0x3e, 0x7c, 0x20, 0x4b, 0x88, 0x19}};

void WatchEnd(ID3D11DeviceChild* object, bool* ended) {
  *ended = false;
  auto* watch = new EndWatch(ended);
  object->SetPrivateDataInterface(END_WATCH, watch);
  watch->Release();
}

// ReShade's D3D11 push_descriptors: PSSetShaderResources with the add-on's views (after the game's own call).
struct GameCommandList : mock::CommandList {
  void push_descriptors(reshade::api::shader_stage stages, reshade::api::pipeline_layout, uint32_t,
                        const reshade::api::descriptor_table_update& update) override {
    Require(update.type == reshade::api::descriptor_type::texture_shader_resource_view && (stages & reshade::api::shader_stage::pixel) != 0,
            "push_descriptors of pixel shader views only");
    std::vector<ID3D11ShaderResourceView*> views(update.count);
    const auto* handles = static_cast<const reshade::api::resource_view*>(update.descriptors);
    for (uint32_t index = 0; index < update.count; ++index) views[index] = reinterpret_cast<ID3D11ShaderResourceView*>(handles[index].handle);
    native->PSSetShaderResources(update.binding, update.count, views.data());
  }
};

GameDevice game_device;
GameCommandList cmd_list;

uint64_t Handle(IUnknown* object) { return reinterpret_cast<uint64_t>(object); }

// A game texture and its views, each reported by its init event as ReShade does (resource.hpp tracks them).
struct GameTexture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  UINT width = 0;
  UINT height = 0;
};

reshade::api::resource_view_desc ViewDesc(DXGI_FORMAT format, UINT samples) {
  return reshade::api::resource_view_desc((samples > 1) ? reshade::api::resource_view_type::texture_2d_multisample : reshade::api::resource_view_type::texture_2d,
                                          static_cast<reshade::api::format>(format), 0, 1, 0, 1);
}

ComPtr<ID3D11ShaderResourceView> MakeGameView(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  ComPtr<ID3D11ShaderResourceView> view;
  Require(SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &view)), "a game view");
  Fire<api_event::init_resource_view>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource{Handle(texture)},
                                      reshade::api::resource_usage::shader_resource, ViewDesc(desc.Format, desc.SampleDesc.Count),
                                      reshade::api::resource_view{Handle(view.Get())});
  return view;
}

GameTexture MakeGame(UINT width, UINT height, DXGI_FORMAT format, UINT samples = 1) {
  GameTexture made = {.width = width, .height = height};
  const UINT bind = D3D11_BIND_RENDER_TARGET | ((samples == 1) ? D3D11_BIND_SHADER_RESOURCE : 0u);
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = samples}, .BindFlags = bind};
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture)), "a game texture");
  const reshade::api::resource_desc reshade_desc(width, height, 1, 1, static_cast<reshade::api::format>(format), static_cast<uint16_t>(samples),
                                                 reshade::api::memory_heap::gpu_only,
                                                 reshade::api::resource_usage::render_target | ((samples == 1) ? reshade::api::resource_usage::shader_resource : reshade::api::resource_usage::undefined));
  Fire<api_event::init_resource>(static_cast<reshade::api::device*>(&game_device), reshade_desc, static_cast<const reshade::api::subresource_data*>(nullptr),
                                 reshade::api::resource_usage::general, reshade::api::resource{Handle(made.texture.Get())});
  if (samples == 1) made.srv = MakeGameView(made.texture.Get());
  Require(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv)), "a game target");
  Fire<api_event::init_resource_view>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource{Handle(made.texture.Get())},
                                      reshade::api::resource_usage::render_target, ViewDesc(format, samples), reshade::api::resource_view{Handle(made.rtv.Get())});
  return made;
}

// Called with std::addressof: ComPtr's operator& releases what it holds.
void DestroyGameView(ComPtr<ID3D11ShaderResourceView>* view) {
  Fire<api_event::destroy_resource_view>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource_view{Handle(view->Get())});
  view->Reset();
}

// Its destroy events (views first) and its objects released.
void DestroyGame(GameTexture* texture) {
  if (texture->srv) DestroyGameView(std::addressof(texture->srv));
  Fire<api_event::destroy_resource_view>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource_view{Handle(texture->rtv.Get())});
  texture->rtv.Reset();
  Fire<api_event::destroy_resource>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource{Handle(texture->texture.Get())});
  texture->texture.Reset();
}

template <typename T>
std::vector<T> ReadTexels(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
  std::vector<T> read(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(read.data() + size_t{row} * desc.Width, static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return read;
}

std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

ComPtr<ID3D11Buffer> Constants(std::span<const float> values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((values.size_bytes() + 15) / 16 * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<float> padded(desc.ByteWidth / 4, 0.f);
  std::ranges::copy(values, padded.begin());
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  Require(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)), "constants");
  return buffer;
}

// A game pixel shader from the dump, and its reflection.
struct GameShader {
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11ShaderReflection> reflection;
};

GameShader LoadShader(const std::string& folder, uint32_t hash) {
  char name[32];
  std::snprintf(name, sizeof(name), "\\0x%08X.ps_4_0.cso", hash);
  const std::vector<uint8_t> code = ReadFile(folder + name);
  GameShader loaded;
  Require(!code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &loaded.shader)), name);
  Require(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(loaded.reflection.GetAddressOf()))), name);
  return loaded;
}

// A constant buffer for `shader`'s slot `slot` (its reflected size), the pattern 0.25 + 0.5 frac(0.618 i), with `set`'s
// registers (index, four values) over it.
ComPtr<ID3D11Buffer> ShaderConstants(const GameShader& shader, UINT slot, std::span<const std::pair<UINT, std::array<float, 4>>> set) {
  D3D11_SHADER_DESC shader_desc = {};
  shader.reflection->GetDesc(&shader_desc);
  UINT bytes = 16;
  for (UINT index = 0; index < shader_desc.ConstantBuffers; ++index) {
    auto* buffer = shader.reflection->GetConstantBufferByIndex(index);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    shader.reflection->GetResourceBindingDescByName(buffer_desc.Name, &bind);
    if (bind.BindPoint == slot) bytes = buffer_desc.Size;
  }
  std::vector<float> values(bytes / 4);
  for (size_t index = 0; index < values.size(); ++index) values[index] = 0.25f + 0.5f * static_cast<float>(std::fmod(0.618 * static_cast<double>(index), 1.0));
  for (const auto& [register_index, four] : set) {
    if (register_index * 4 + 4 <= values.size()) std::ranges::copy(four, values.begin() + register_index * 4);
  }
  return Constants(values);
}

ComPtr<ID3D11VertexShader> triangle;
std::array<ComPtr<ID3D11SamplerState>, 2> samplers;  // point, linear (clamp)
ComPtr<ID3D11PixelShader> game_ao_shader;           // stands in for the game's AO pass (the hook swaps ours in)

void MakeCommon() {
  constexpr char TRIANGLE[] = "void main(uint i : SV_VertexID, out float4 p : SV_Position) { float2 a = float2((i << 1) & 2, i & 2); p = float4(a * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> code;
  Require(SUCCEEDED(D3DCompile(TRIANGLE, sizeof(TRIANGLE) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &code, nullptr)), "vertex shader");
  Require(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &triangle)), "vertex shader");
  constexpr char WHITE[] = "float4 main() : SV_Target { return 1; }";
  Require(SUCCEEDED(D3DCompile(WHITE, sizeof(WHITE) - 1, nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, &code, nullptr)), "pixel shader");
  Require(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &game_ao_shader)), "pixel shader");
  for (size_t index = 0; index < samplers.size(); ++index) {
    const D3D11_SAMPLER_DESC desc = {.Filter = (index == 0) ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                     .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    Require(SUCCEEDED(device->CreateSamplerState(&desc, &samplers[index])), "sampler");
  }
}

// The targets of one display size: the AO target (R16F), blur_x's and blur_y's (half, R16F), the depth (R32F, 10 m), a
// multisampled AO target; the blurs' constants (tw_ao_blurs' camera: a 60 degree perspective, sharpness 4).
struct Scene {
  UINT width = 0;
  UINT height = 0;
  GameTexture ao;
  GameTexture blur_x;
  GameTexture blur_y;
  GameTexture depth;
  GameTexture multisampled;
  ComPtr<ID3D11Buffer> blur_camera;
  ComPtr<ID3D11Buffer> blur_settings;
  ComPtr<ID3D11Buffer> ao_settings;  // b13 of the AO draw
};

GameShader blur_x_shader;
GameShader blur_y_shader;
GameShader sun_shader;
ShaderInjectData shader_settings = {};
const ao::AmbientOcclusionDraw AO_DRAW = {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask, .blurs = {BLUR_X, BLUR_Y},
                                          .frame_offset = offsetof(ShaderInjectData, ssao_frame)};

Scene MakeScene(UINT width, UINT height) {
  Scene scene = {.width = width, .height = height};
  scene.ao = MakeGame(width, height, DXGI_FORMAT_R16_FLOAT);
  scene.blur_x = MakeGame(width / 2, height / 2, DXGI_FORMAT_R16_FLOAT);
  scene.blur_y = MakeGame(width / 2, height / 2, DXGI_FORMAT_R16_FLOAT);
  scene.depth = MakeGame(width, height, DXGI_FORMAT_R32_FLOAT);
  scene.multisampled = MakeGame(width, height, DXGI_FORMAT_R16_FLOAT, 4);
  constexpr float DEPTH[4] = {0.5f, 0.f, 0.f, 0.f};
  context->ClearRenderTargetView(scene.depth.rtv.Get(), DEPTH);
  const double ys = 1.0 / std::tan(30.0 * 3.14159265358979323846 / 180.0);
  const double xs = ys * height / width;
  const double q = 1000.0 / (1000.0 - 0.5);
  const double inverse[4][4] = {{1 / xs, 0, 0, 0}, {0, 1 / ys, 0, 0}, {0, 0, 0, -1 / (0.5 * q)}, {0, 0, 1, 1 / 0.5}};
  const auto variable = [&](const char* buffer, const char* name) {
    D3D11_SHADER_VARIABLE_DESC desc = {};
    blur_x_shader.reflection->GetConstantBufferByName(buffer)->GetVariableByName(name)->GetDesc(&desc);
    return desc.StartOffset / 4;
  };
  std::vector<float> camera(4 * 64, 0.f);
  const UINT inv_projection = variable("camera_VS_PS", "inv_projection");
  for (UINT column = 0; column < 4; ++column) {
    for (UINT row = 0; row < 4; ++row) camera[inv_projection + column * 4 + row] = static_cast<float>(inverse[row][column]);
  }
  const UINT screen = variable("camera_VS_PS", "g_screen_size");
  camera[screen] = static_cast<float>(width);
  camera[screen + 1] = static_cast<float>(height);
  camera[screen + 2] = 1.f / static_cast<float>(width);
  camera[screen + 3] = 1.f / static_cast<float>(height);
  scene.blur_camera = Constants(camera);
  std::vector<float> blur(4 * 4, 0.f);
  blur[variable("ssao_blur_PS", "g_BlurSharpness")] = 4.f;
  const UINT resolution = variable("ssao_blur_PS", "g_BlurResolution");
  blur[resolution] = static_cast<float>(width / 2);
  blur[resolution + 1] = static_cast<float>(height / 2);
  scene.blur_settings = Constants(blur);
  scene.ao_settings = Constants(std::vector<float>(16, 0.f));
  return scene;
}

void DestroyScene(Scene* scene) {
  for (GameTexture* texture : {&scene->ao, &scene->blur_x, &scene->blur_y, &scene->depth, &scene->multisampled}) DestroyGame(texture);
}

// The frame's AO: a noise pattern in R16F, 0.1 to 0.9, new each frame.
void WriteAo(const Scene& scene, uint32_t frame) {
  std::vector<uint16_t> texels(size_t{scene.width} * scene.height);
  for (size_t index = 0; index < texels.size(); ++index) {
    uint32_t hash = static_cast<uint32_t>(index) * 0x9E3779B1u ^ frame * 0x85EBCA6Bu;
    hash ^= hash >> 15;
    hash *= 0x2C1B3C6Du;
    hash ^= hash >> 12;
    texels[index] = DirectX::PackedVector::XMConvertFloatToHalf(0.1f + 0.8f * static_cast<float>(hash >> 8) / 16777216.f);
  }
  context->UpdateSubresource(scene.ao.texture.Get(), 0, nullptr, texels.data(), scene.width * 2, 0);
}

// The game's bindings a blur hook may touch.
struct Bindings {
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11PixelShader> shader;
  D3D11_VIEWPORT viewport = {};
  bool operator==(const Bindings& other) const {
    return views == other.views && target == other.target && shader == other.shader && std::memcmp(&viewport, &other.viewport, sizeof(viewport)) == 0;
  }
};

Bindings Bound() {
  Bindings bound;
  std::array<ID3D11ShaderResourceView*, 2> views = {};
  context->PSGetShaderResources(0, 2, views.data());
  for (size_t slot = 0; slot < views.size(); ++slot) bound.views[slot].Attach(views[slot]);
  context->OMGetRenderTargets(1, &bound.target, nullptr);
  context->PSGetShader(&bound.shader, nullptr, nullptr);
  UINT count = 1;
  context->RSGetViewports(&count, &bound.viewport);
  return bound;
}

// One of the game's blurs: bound as the game binds it, ao_pass's hook, the game's draw unless left out. Left out: true.
bool Blur(const Scene& scene, const GameShader& shader, uint32_t hash, ID3D11ShaderResourceView* input, const GameTexture& target, bool hooked, bool* bindings) {
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(target.width), .Height = static_cast<float>(target.height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(triangle.Get(), nullptr, 0);
  context->PSSetShader(shader.shader.Get(), nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 2> views = {input, scene.depth.srv.Get()};
  context->PSSetShaderResources(0, 2, views.data());
  const std::array<ID3D11Buffer*, 2> buffers = {scene.blur_camera.Get(), scene.blur_settings.Get()};
  context->PSSetConstantBuffers(0, 2, buffers.data());
  const std::array<ID3D11SamplerState*, 2> states = {samplers[0].Get(), samplers[1].Get()};
  context->PSSetSamplers(0, 2, states.data());
  bool left_out = false;
  if (hooked) {
    const Bindings before = Bound();
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1},
                                                             .matched_shader_hash = hash, .callback_data = &AO_DRAW};
    left_out = ao::OnOwnBlurDraw.template operator()<ao::AmbientOcclusionDraw>(command).bypass;
    *bindings = *bindings && Bound() == before;
  }
  if (!left_out) context->Draw(3, 0);
  const std::array<ID3D11ShaderResourceView*, 2> none = {};
  context->PSSetShaderResources(0, 2, none.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return left_out;
}

// A light's read of s_ssao: `view` bound by the game, then ReShade's push_descriptors event; the view bound after it.
ComPtr<ID3D11ShaderResourceView> LightRead(ID3D11ShaderResourceView* view) {
  context->PSSetShaderResources(AO_SLOT, 1, &view);
  const reshade::api::resource_view views[] = {{Handle(view)}};
  const reshade::api::descriptor_table_update update = {.binding = AO_SLOT, .count = 1, .type = reshade::api::descriptor_type::texture_shader_resource_view, .descriptors = views};
  Fire<api_event::push_descriptors>(static_cast<reshade::api::command_list*>(&cmd_list), reshade::api::shader_stage::pixel, reshade::api::pipeline_layout{0u}, 0u, update);
  ComPtr<ID3D11ShaderResourceView> bound;
  context->PSGetShaderResources(AO_SLOT, 1, &bound);
  return bound;
}

struct Frame {
  bool bitmask = true;       // GT-VBAO
  bool rays_alone = false;   // the rays' AO alone in the game's target
  bool denoised = false;     // Ray Reconstruction on (the rays' AO denoised elsewhere)
  bool ssao = true;          // the game's SSAO draws (its AO draw and blurs)
  bool multisampled = false; // the AO draw's target
  std::array<UINT, 2> view = {};  // the 3D view below 100 % (0: the display)
  bool other_view = false;   // a second AO draw, its blurs and a light from another view after the main view's
  bool left_on = false;      // CONTROL: the read switched on again after the present
  bool view_mid_frame = false;  // the light reads a view of blur_y's target made after blur_y
};

struct Read {
  bool ours = false;      // the main light read result's clone, result the AO target's view part bit for bit
  bool clone = false;     // ... result's clone (whatever result holds)
  bool game = false;      // the main light read the game's view
  bool left_out = false;  // both blurs left out
  bool other_game = true; // the other view's light read the game's view
};

uint32_t frame_number = 0;
bool bindings_back = true;

Read RunFrame(const Scene& scene, const Frame& frame, ID3D11ShaderResourceView* light_view = nullptr) {
  ++frame_number;
  twattila::dlaa_bridge::bridge.reconstructing = frame.denoised;
  twattila::frame_history::render_width = frame.view[0];
  twattila::frame_history::render_height = frame.view[1];
  shader_settings.ssao_frame = ao::Update(frame.bitmask, false, 1.f, false, false, frame.rays_alone);
  if (frame.left_on) ao::internal::SetLightRead(true);
  const std::array<UINT, 2> view = (frame.view[0] != 0) ? frame.view : std::array<UINT, 2>{scene.width, scene.height};
  Read read;
  for (const bool other : {false, true}) {
    if (!frame.ssao || (other && !frame.other_view)) continue;
    twattila::frame_history::tonemapped = other;
    // The AO draw: its target, viewport (another view: a 640 x 360 portrait), shader and settings, ao_pass's hook; the
    // target then holds this frame's AO.
    const GameTexture& target = (frame.multisampled && !other) ? scene.multisampled : scene.ao;
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(other ? 640u : view[0]), .Height = static_cast<float>(other ? 360u : view[1]), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->PSSetShader(game_ao_shader.Get(), nullptr, 0);
    context->PSSetConstantBuffers(13, 1, scene.ao_settings.GetAddressOf());
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &AO_DRAW};
    const auto result = ao::OnAmbientOcclusionDraw.template operator()<ao::AmbientOcclusionDraw>(command);
    if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    WriteAo(scene, frame_number * 2 + (other ? 1 : 0));
    const bool x_out = Blur(scene, blur_x_shader, BLUR_X, scene.ao.srv.Get(), scene.blur_x, true, &bindings_back);
    const bool y_out = Blur(scene, blur_y_shader, BLUR_Y, scene.blur_x.srv.Get(), scene.blur_y, true, &bindings_back);
    ComPtr<ID3D11ShaderResourceView> made_later;
    if (frame.view_mid_frame && !other) made_later = MakeGameView(scene.blur_y.texture.Get());
    ID3D11ShaderResourceView* game_view = made_later ? made_later.Get() : ((light_view != nullptr) ? light_view : scene.blur_y.srv.Get());
    const ComPtr<ID3D11ShaderResourceView> bound = LightRead(game_view);
    if (other) {
      read.other_game = bound.Get() == game_view;
    } else {
      read.left_out = x_out && y_out;
      read.game = bound.Get() == game_view;
      ComPtr<ID3D11Resource> bound_resource;
      if (bound) bound->GetResource(&bound_resource);
      ComPtr<ID3D11Texture2D> result;
      {
        const std::shared_lock lock(ao::internal::light_read.mutex);
        result = ao::internal::light_read.result;
      }
      read.clone = !read.game && result && bound_resource == result;
      if (read.clone) {
        const std::vector<uint16_t> ours = ReadTexels<uint16_t>(result.Get());
        const std::vector<uint16_t> whole = ReadTexels<uint16_t>(scene.ao.texture.Get());
        D3D11_TEXTURE2D_DESC desc = {};
        result->GetDesc(&desc);
        size_t wrong = (desc.Width != view[0] || desc.Height != view[1]) ? 1u : 0u;
        for (UINT row = 0; row < std::min(desc.Height, view[1]) && wrong == 0; ++row) {
          wrong += std::memcmp(ours.data() + size_t{row} * desc.Width, whole.data() + size_t{row} * scene.width, std::min(desc.Width, view[0]) * 2) != 0;
        }
        read.ours = wrong == 0;
      }
    }
    ID3D11ShaderResourceView* none = nullptr;
    context->PSSetShaderResources(AO_SLOT, 1, &none);
    if (made_later) DestroyGameView(std::addressof(made_later));
  }
  if (!frame.ssao) {
    // No AO draw, no blurs: a light still reads blur_y's target.
    const ComPtr<ID3D11ShaderResourceView> bound = LightRead(scene.blur_y.srv.Get());
    read.game = bound == scene.blur_y.srv;
    read.clone = !read.game && bound;
    ID3D11ShaderResourceView* none = nullptr;
    context->PSSetShaderResources(AO_SLOT, 1, &none);
  }
  twattila::frame_history::tonemapped = false;
  return read;
}

const char* Name(const Read& read) {
  if (read.ours) return "ours";
  if (read.clone) return "the clone (another picture)";
  return read.game ? "the game's" : "nothing known";
}

// The sun light (4816852C) over the view, s_ssao the clone path's view (the game's view and the event) or `direct`
// bound itself; its R32G32B32A32F result. Identity cameras (c9-c12, c21-c24): s_ssao is read at the pixel's place in the
// view, c29 = 1 / the view's size.
std::vector<std::array<float, 4>> SunLight(const Scene& scene, std::array<UINT, 2> view, ID3D11ShaderResourceView* direct) {
  static std::vector<ComPtr<ID3D11Texture2D>> inputs;
  static std::vector<ComPtr<ID3D11ShaderResourceView>> input_views;
  static ComPtr<ID3D11ShaderResourceView> environment;
  if (input_views.empty()) {
    // t0-t4, t7, t8: normals, albedo, material, depth (x), the hard shadow (1), overlay and shroud; t6 a cube.
    const std::array<DXGI_FORMAT, 7> formats = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM};
    for (size_t index = 0; index < formats.size(); ++index) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = formats[index], .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      std::vector<uint32_t> texels(64 * 64 * 4);
      for (size_t texel = 0; texel < texels.size(); ++texel) {
        const float value = (index == 4) ? 1.f : 0.3f + 0.4f * static_cast<float>((texel * 7919 + index * 31) % 97) / 97.f;
        if (formats[index] == DXGI_FORMAT_R32G32B32A32_FLOAT) {
          std::memcpy(&texels[texel], &value, 4);
        } else {
          const auto byte = static_cast<uint32_t>(value * 255.f);
          texels[texel] = byte | (byte << 8) | (byte << 16) | (((index == 2) ? 0u : byte) << 24);
        }
      }
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = (formats[index] == DXGI_FORMAT_R32G32B32A32_FLOAT) ? 64u * 16u : 64u * 4u};
      ComPtr<ID3D11Texture2D> texture;
      Require(SUCCEEDED(device->CreateTexture2D(&desc, &initial, &texture)), "sun input");
      ComPtr<ID3D11ShaderResourceView> texture_view;
      Require(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &texture_view)), "sun input view");
      inputs.push_back(texture);
      input_views.push_back(texture_view);
    }
    const D3D11_TEXTURE2D_DESC cube_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                            .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    const uint32_t grey = 0x80808080u;
    const std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {{{&grey, 4, 0}, {&grey, 4, 0}, {&grey, 4, 0}, {&grey, 4, 0}, {&grey, 4, 0}, {&grey, 4, 0}}};
    ComPtr<ID3D11Texture2D> cube;
    Require(SUCCEEDED(device->CreateTexture2D(&cube_desc, faces.data(), &cube)), "cube");
    Require(SUCCEEDED(device->CreateShaderResourceView(cube.Get(), nullptr, &environment)), "cube view");
    inputs.push_back(cube);
  }
  const auto vw = static_cast<float>(view[0]);
  const auto vh = static_cast<float>(view[1]);
  const std::array<std::pair<UINT, std::array<float, 4>>, 11> camera_set = {{
      {9, {1.f, 0.f, 0.f, 0.f}}, {10, {0.f, 1.f, 0.f, 0.f}}, {11, {0.f, 0.f, 1.f, 0.f}}, {12, {0.f, 0.f, 0.f, 1.f}},
      {21, {1.f, 0.f, 0.f, 0.f}}, {22, {0.f, 1.f, 0.f, 0.f}}, {23, {0.f, 0.f, 1.f, 0.f}}, {24, {0.f, 0.f, 0.f, 1.f}},
      {27, {vw, vh, 1.f / vw, 1.f / vh}}, {28, {0.f, 0.f, 0.f, 0.f}}, {29, {vw, vh, 1.f / vw, 1.f / vh}},
  }};
  std::array<ComPtr<ID3D11Buffer>, 5> buffers = {ShaderConstants(sun_shader, 0, camera_set), ShaderConstants(sun_shader, 1, {}), ShaderConstants(sun_shader, 2, {}),
                                                 ShaderConstants(sun_shader, 3, {}), ShaderConstants(sun_shader, 4, {})};
  const D3D11_TEXTURE2D_DESC out_desc = {.Width = view[0], .Height = view[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                         .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> out;
  ComPtr<ID3D11RenderTargetView> out_view;
  Require(SUCCEEDED(device->CreateTexture2D(&out_desc, nullptr, &out)) && SUCCEEDED(device->CreateRenderTargetView(out.Get(), nullptr, &out_view)), "sun target");
  context->OMSetRenderTargets(1, out_view.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = vw, .Height = vh, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(triangle.Get(), nullptr, 0);
  context->PSSetShader(sun_shader.shader.Get(), nullptr, 0);
  for (UINT slot = 0; slot < 5; ++slot) context->PSSetConstantBuffers(slot, 1, buffers[slot].GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 9> views = {input_views[0].Get(), input_views[1].Get(), input_views[2].Get(), input_views[3].Get(), input_views[4].Get(),
                                                          nullptr, environment.Get(), input_views[5].Get(), input_views[6].Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::array<ID3D11SamplerState*, 9> states = {};
  states.fill(samplers[1].Get());
  context->PSSetSamplers(0, static_cast<UINT>(states.size()), states.data());
  if (direct != nullptr) {
    context->PSSetShaderResources(AO_SLOT, 1, &direct);
  } else {
    LightRead(scene.blur_y.srv.Get());
  }
  context->Draw(3, 0);
  const std::array<ID3D11ShaderResourceView*, 9> none = {};
  context->PSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return ReadTexels<std::array<float, 4>>(out.Get());
}

size_t Differ(const std::vector<std::array<float, 4>>& a, const std::vector<std::array<float, 4>>& b) {
  size_t differ = (a.size() != b.size()) ? 1u : 0u;
  for (size_t index = 0; index < std::min(a.size(), b.size()); ++index) differ += std::memcmp(&a[index], &b[index], sizeof(a[index])) != 0;
  return differ;
}

// After a frame whose light read ours: the sun drawn through the clone equals the sun drawn with a copy of the AO target's
// view part bound itself, bit for bit; CONTROL: the sun with the game's blurs of the same AO (drawn now) differs.
void SunCell(const Scene& scene, std::array<UINT, 2> view, const char* name) {
  // The clone stays enabled until the next present: the sun binds the game's view as the light above did.
  const auto through_clone = SunLight(scene, view, nullptr);
  const D3D11_TEXTURE2D_DESC desc = {.Width = view[0], .Height = view[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_FLOAT, .SampleDesc = {.Count = 1},
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> copy;
  ComPtr<ID3D11ShaderResourceView> copy_view;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &copy)) && SUCCEEDED(device->CreateShaderResourceView(copy.Get(), nullptr, &copy_view)), "copy");
  const D3D11_BOX box = {.right = view[0], .bottom = view[1], .back = 1};
  context->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, scene.ao.texture.Get(), 0, &box);
  const auto direct = SunLight(scene, view, copy_view.Get());
  const size_t differ = Differ(through_clone, direct);
  Check(differ == 0 && !through_clone.empty(), "B5 the sun light (4816852C) through the clone at %s: %zu of %zu pixels differ from the sun reading the AO target's view part itself (bar 0)",
        name, differ, through_clone.size());
  bool ignored = true;
  Blur(scene, blur_x_shader, BLUR_X, scene.ao.srv.Get(), scene.blur_x, false, &ignored);
  Blur(scene, blur_y_shader, BLUR_Y, scene.blur_x.srv.Get(), scene.blur_y, false, &ignored);
  const auto blurred = SunLight(scene, view, scene.blur_y.srv.Get());
  const size_t control = Differ(blurred, direct);
  Check(control > through_clone.size() / 2, "CONTROL B5 clone off at %s: the sun reading the game's blurred half size of the same AO: %zu pixels differ", name, control);
}

// The watched object's end, after the context let go of what it bound.
bool Ended(const bool* ended) {
  context->ClearState();
  context->Flush();
  return *ended;
}

// `result`'s end watched (ao_pass holds it while the chain is learned).
void WatchResult(bool* ended) {
  const std::shared_lock lock(ao::internal::light_read.mutex);
  Require(ao::internal::light_read.result != nullptr, "a result to watch");
  WatchEnd(ao::internal::light_read.result.Get(), ended);
}

std::vector<uint64_t> HeldClones() {
  const std::shared_lock lock(ao::internal::light_read.mutex);
  std::vector<uint64_t> held;
  for (const auto& clone : ao::internal::light_read.clones) held.push_back(clone.clone);
  return held;
}

// Every game view of the scene without a clone of ours (taken back).
size_t ClonesLeft(const Scene& scene) {
  size_t left = 0;
  for (const GameTexture* texture : {&scene.ao, &scene.blur_x, &scene.blur_y, &scene.depth}) {
    if (!texture->srv) continue;
    resource::GetResourceViewInfo({Handle(texture->srv.Get())}, [&](const resource::ResourceViewInfo& info) {
      left += (info.clone.handle != 0u || info.clone_enabled) ? 1u : 0u;
    });
  }
  return left;
}

int Run(const std::string& folder) {
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  Require(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context)),
          "device");
  game_device.native = device;
  cmd_list.owner = &game_device;
  cmd_list.native = context;
  MakeCommon();
  blur_x_shader = LoadShader(folder, BLUR_X);
  blur_y_shader = LoadShader(folder, BLUR_Y);
  sun_shader = LoadShader(folder, 0x4816852C);

  // Attila's add-on: resource cloning and the view filter on (addon.cpp), ao_pass installed after them.
  upgrade::use_resource_cloning = true;
  resource::use_view_filter = true;
  upgrade::Use(DLL_PROCESS_ATTACH);
  shader_settings.ssao_mode = shader_settings.ssao_strength = shader_settings.ssao_scale = 1.f;
  shader_settings.ssao_radius = 2.f;
  shader_settings.units_per_metre = 1.f;
  shader_settings.ssao_thickness = 0.1f;
  ao::Install(std::span(&AO_DRAW, 1), &shader_settings, sizeof(shader_settings));
  Require(!event_lists[static_cast<size_t>(api_event::push_descriptors)].empty(), "resource_upgrade.hpp's push_descriptors handler");
  std::printf("     attached: %zu push_descriptors handlers, %zu init_resource_view handlers\n", event_lists[static_cast<size_t>(api_event::push_descriptors)].size(),
              event_lists[static_cast<size_t>(api_event::init_resource_view)].size());

  Scene scene = MakeScene(WIDTH, HEIGHT);
  std::printf("     the scene made (%u x %u)\n", scene.width, scene.height);
  {
    // CONTROL: the end watch sees a texture end only once its last view went.
    const D3D11_TEXTURE2D_DESC desc = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_FLOAT, .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)), "watched texture");
    bool ended = false;
    WatchEnd(texture.Get(), &ended);
    texture.Reset();
    const bool with_view = Ended(&ended);
    view.Reset();
    const bool alone = Ended(&ended);
    Check(!with_view && alone, "CONTROL the end watch: a texture without a public reference ended while a view holds it: %d, after the view went: %d (bar no, yes)",
          with_view, alone);
  }
  const auto expect = [](const Read& read, bool ours, const char* what) {
    Check(ours ? (read.ours && read.left_out) : (read.game && !read.left_out), "B5 %s: the light reads %s, the blurs %s (bar %s)", what, Name(read),
          read.left_out ? "left out" : "drawn", ours ? "ours, left out" : "the game's, drawn");
  };
  const auto expect_game_no_blurs = [](const Read& read, const char* what) {
    Check(read.game, "B5 %s: the light reads %s (bar the game's)", what, Name(read));
  };

  // GT-VBAO, 100 %: the first frame learns (the game's), then ours; the sun bit for bit.
  expect(RunFrame(scene, {}), false, "first frame, GT-VBAO at 100 %");
  expect(RunFrame(scene, {}), true, "the next frame");
  expect(RunFrame(scene, {}), true, "the frame after");
  SunCell(scene, {WIDTH, HEIGHT}, "100 %");

  // A view of blur_y's target made later: between frames, and after blur_y within a frame.
  ComPtr<ID3D11ShaderResourceView> later = MakeGameView(scene.blur_y.texture.Get());
  expect(RunFrame(scene, {}, later.Get()), true, "a view of blur_y's target made between frames");
  DestroyGameView(std::addressof(later));
  expect(RunFrame(scene, {.view_mid_frame = true}), true, "a view of blur_y's target made after blur_y in the frame");

  // A clone made at the address of a gone view whose entry stays (utils::resource keeps destroyed entries while erase is
  // off, resource_upgrade's own clones keep theirs): freed with its game view all the same. The heap picks a free block at
  // random (Windows' low-fragmentation heap), so each try lets go of 16 views like the clone (of `result`), each reported
  // as a game view of the depth and destroyed, then makes a view of blur_y's target (its clone made at its init), until a
  // clone lands at one of those addresses; every clone freed with its game view on the way.
  {
    std::vector<uint64_t> gone;
    bool there = false;
    bool freed = true;
    int tries = 0;
    while (!there && freed && tries < 200) {
      ++tries;
      for (int index = 0; index < 16; ++index) {
        ID3D11ShaderResourceView* like = nullptr;
        Require(SUCCEEDED(device->CreateShaderResourceView(ao::internal::light_read.result.Get(), nullptr, &like)), "a view like the clone");
        gone.push_back(Handle(like));
        Fire<api_event::init_resource_view>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource{Handle(scene.depth.texture.Get())},
                                            reshade::api::resource_usage::shader_resource, ViewDesc(DXGI_FORMAT_R32_FLOAT, 1), reshade::api::resource_view{Handle(like)});
        Fire<api_event::destroy_resource_view>(static_cast<reshade::api::device*>(&game_device), reshade::api::resource_view{Handle(like)});
        like->Release();
      }
      ComPtr<ID3D11ShaderResourceView> made = MakeGameView(scene.blur_y.texture.Get());
      uint64_t clone = 0;
      {
        const std::shared_lock lock(ao::internal::light_read.mutex);
        for (const auto& held : ao::internal::light_read.clones) clone = (held.view == Handle(made.Get())) ? held.clone : clone;
      }
      there = std::ranges::find(gone, clone) != gone.end();
      const size_t destroyed_before = game_device.destroyed_views.size();
      DestroyGameView(std::addressof(made));
      freed = clone != 0
              && std::ranges::find(game_device.destroyed_views.begin() + static_cast<ptrdiff_t>(destroyed_before), game_device.destroyed_views.end(), clone)
                     != game_device.destroyed_views.end();
    }
    Check(there && freed, "B5 a clone made at a gone view's address (its entry kept, destroyed): made there at try %d of 200: %d, every clone freed with its game view: %d (bar yes, yes)",
          tries, there, freed);
  }

  // A second AO draw from another view (its blurs and light after the main view's).
  {
    const Read read = RunFrame(scene, {.other_view = true});
    Check(read.ours && read.left_out && read.other_game, "B5 a second AO draw from another view: the main view's light reads %s, the other's the game's: %d (bar ours, yes)",
          Name(read), read.other_game);
    expect(RunFrame(scene, {}), true, "the main view the frame after");
  }

  // The game's AO (GT-VBAO off), then GT-VBAO again.
  expect(RunFrame(scene, {.bitmask = false}), false, "GT-VBAO off (the game's AO), its first frame");
  expect(RunFrame(scene, {.bitmask = false}), false, "the game's AO, the next frame");
  expect(RunFrame(scene, {}), false, "GT-VBAO on again, its first frame (learned again)");
  expect(RunFrame(scene, {}), true, "GT-VBAO, the next frame");

  // A multisampled AO target: the game's; the first frame after it ours again.
  expect(RunFrame(scene, {.multisampled = true}), false, "a multisampled AO target");
  expect(RunFrame(scene, {}), true, "the first frame after the multisampled one");

  // GT-VBAO <-> Path-Traced Ambient while running (no GT-VBAO, no rays alone: the game's blurs, rt_scene's hook after ours).
  expect(RunFrame(scene, {.bitmask = false}), false, "Path-Traced Ambient, its first frame");
  expect(RunFrame(scene, {}), false, "GT-VBAO after Path-Traced Ambient, its first frame (learned again)");
  expect(RunFrame(scene, {}), true, "GT-VBAO after Path-Traced Ambient, the next frame");

  // The game's SSAO off: no AO draw, no blurs; CONTROL: the read left on at the present.
  expect_game_no_blurs(RunFrame(scene, {.ssao = false}), "the game's SSAO off, its first frame");
  {
    const Read control = RunFrame(scene, {.ssao = false, .left_on = true});
    Check(control.clone, "CONTROL B5 the read left on at the present: \"SSAO off\" reads %s (an old frame)", Name(control));
  }
  expect(RunFrame(scene, {}), true, "the game's SSAO on again, its first frame");

  // The rays' AO alone: with Ray Reconstruction ours, without a denoiser the game's blur.
  expect(RunFrame(scene, {.bitmask = false, .rays_alone = true, .denoised = true}), true, "the rays' AO alone under Ray Reconstruction, its first frame");
  expect(RunFrame(scene, {.bitmask = false, .rays_alone = true, .denoised = false}), false, "the rays' AO alone without a denoiser, its first frame");
  expect(RunFrame(scene, {.bitmask = false, .rays_alone = true, .denoised = true}), true, "the rays' AO alone under Ray Reconstruction again");

  // The render scale changed: a 67 % view (2560 x 1440 of the 3840 x 2160 targets).
  constexpr std::array<UINT, 2> VIEW = {2560, 1440};
  expect(RunFrame(scene, {.view = VIEW}), false, "the render scale changed to 67 %, its first frame (learned again)");
  expect(RunFrame(scene, {.view = VIEW}), true, "67 %, the next frame");
  SunCell(scene, VIEW, "a 67 % view");
  expect(RunFrame(scene, {}), false, "back to 100 %, its first frame");
  expect(RunFrame(scene, {}), true, "100 %, the next frame");

  // A resize: new targets; the old views' clones freed with them, the old result once learned again at the new size.
  {
    bool result_ended = false;
    WatchResult(&result_ended);
    const std::vector<uint64_t> clones = HeldClones();
    const size_t destroyed_before = game_device.destroyed_views.size();
    DestroyScene(&scene);
    const auto freed = static_cast<size_t>(std::ranges::count_if(clones, [destroyed_before](uint64_t clone) {
      return std::ranges::find(game_device.destroyed_views.begin() + static_cast<ptrdiff_t>(destroyed_before), game_device.destroyed_views.end(), clone)
             != game_device.destroyed_views.end();
    }));
    const size_t kept = HeldClones().size();
    Check(!clones.empty() && freed == clones.size() && kept == 0, "B5 a resize: the old views' clones freed with them: %zu of %zu, %zu kept (bar all, 0)", freed, clones.size(),
          kept);
    scene = MakeScene(2560, 1440);
    expect(RunFrame(scene, {}), false, "a resize to 2560 x 1440, its first frame (learned again)");
    expect(RunFrame(scene, {}), true, "2560 x 1440, the next frame");
    const bool ended = Ended(&result_ended);
    Check(ended, "B5 the old result let go at the new size, every view of it with it: ended %d (bar yes)", ended);
  }

  // The device lost: every clone taken back, result let go; then learned again.
  {
    bool result_ended = false;
    WatchResult(&result_ended);
    ao::OnDestroyDevice(&game_device);
    const size_t left = ClonesLeft(scene);
    const size_t held = HeldClones().size();
    const bool ended = Ended(&result_ended);
    Check(left == 0 && held == 0 && ended, "B5 the device lost: %zu game views keep a clone, %zu held, result ended %d (bar 0, 0, yes)", left, held, ended);
    expect(RunFrame(scene, {}), false, "after the device was lost, the first frame (learned again)");
    expect(RunFrame(scene, {}), true, "after the device was lost, the next frame");
  }

  // blur_y's target without a view, as in a start's first frames; then with its view again.
  {
    const auto said = [] { return std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("the lights keep the game's blurred AO") != std::string::npos; }); };
    const auto said_before = said();
    DestroyScene(&scene);
    scene = MakeScene(2560, 1440);
    DestroyGameView(std::addressof(scene.blur_y.srv));
    ao::internal::game_blur_frames = 0;
    RunFrame(scene, {});
    const uint32_t counted = ao::internal::game_blur_frames;
    ao::internal::game_blur_frames = ao::internal::GAME_BLUR_FRAMES - 2;
    RunFrame(scene, {});
    const auto said_early = said();
    RunFrame(scene, {});
    const auto said_then = said();
    RunFrame(scene, {});
    Check(said_before == 0 && counted == 1 && said_early == 0 && said_then == 1 && said() == 1,
          "B5 the log's word on the game's blurred AO: %d in all frames before, %d counted in a first frame without a view, %d said at frame 599, %d at 600, %d at 601 (bar 0, 1, 0, 1, 1)",
          static_cast<int>(said_before), static_cast<int>(counted), static_cast<int>(said_early), static_cast<int>(said_then), static_cast<int>(said()));
    scene.blur_y.srv = MakeGameView(scene.blur_y.texture.Get());
    expect(RunFrame(scene, {}), false, "blur_y's target with a view again, its first frame (learned again)");
    expect(RunFrame(scene, {}), true, "blur_y's target with a view again, the next frame");
  }

  // Uninstall: every clone taken back, the views read the game's.
  {
    bool result_ended = false;
    WatchResult(&result_ended);
    ao::Uninstall();
    const ComPtr<ID3D11ShaderResourceView> bound = LightRead(scene.blur_y.srv.Get());
    const size_t left = ClonesLeft(scene);
    const bool ended = Ended(&result_ended);
    Check(left == 0 && ended && bound == scene.blur_y.srv, "B5 uninstall: %zu game views keep a clone, result ended %d, the light reads the game's view: %d (bar 0, yes, yes)",
          left, ended, bound == scene.blur_y.srv);
  }
  Check(bindings_back, "B5 the game's bindings after every blur hook as before it (t0, t1, the target, the shader, the viewport)");

  DestroyScene(&scene);
  upgrade::Use(DLL_PROCESS_DETACH);
  std::printf("%s: %d failed\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <the game's dumped csos folder>\n");
    return 2;
  }
  // A mock's unexpected call throws: said, not a silent abort.
  try {
    return Run(argv[1]);
  } catch (const std::exception& error) {
    std::printf("FAIL setup: %s\n", error.what());
    return 1;
  }
}
