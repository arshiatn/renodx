// Object motion of Divinity: Original Sin 2 and Divinity: Original Sin (src/games/divinityoriginalsinenhanced/object_motion.hpp) on
// the GPU at 3840 x 2160, through the module's own Install (this exe is ReShade: its exports keep the events and hand them on
// in the order they were registered), the shaders the add-on embeds (run.ps1 compiles them) and the games' own vertex shaders
// (argv[1]: the game's cso folder). A helper of the test's own answers the bridge. One exe a game: DIVINITY1 defined = the first game.
//
// The scene, nine frames under a moving, jittered camera, 10 to 20 m away, where the games' coordinates are (297, 22, 264) /
// (600, 20, 600); its draws rewrite the same few constant buffers, by discard map or by UpdateSubresource:
//   two characters of one mesh 1 m apart that walk .1 m a frame and change their draw order in the last one, by their matrix; the
//   same pair with identity matrices, their places in the bones; a newcomer drawn before the first pair; one that stands beside
//   them; one that comes 8 m; a chest that turns beside its standing twin; a sword that spins; a tree in the wind; copied grass whose
//   copies' buffer the game overwrites after the draw; one behind a wall; two drawn after the opaque pass with depth write, one
//   turning, one standing (the first game's camera motion there is the ground's behind it: judged by a); the second game's ice that grows on a standing thing by its material's number, the
//   first game's sea (forward, textures in its vertex shader); one that stands with garbage above its bones; one with
//   FrontCounterClockwise and one with a depth bias; a thing of another view drawn into the same depth before the scene.
//   Every second thing's texture is one of two that take turns. One thing stood in all frames before and moves in the last one: its past is a
//   record that went on from frame to frame. As in the games a draw binds only what it reads, so textures and vertex
//   streams of earlier draws stay bound: before the opaque pass of the last frame other ones than in the frame before.
// The truth: characters and things in doubles from the constants the game wrote; wind, ice, sea and copies the game's own
// program streamed out in the world with each frame's constants, then the camera in doubles. The camera is the game's, without a jitter.
//
// Bars (fixed before the first run, N/d2mo/design.md section 6):
//   a. what moves: within .05 pixel + a half float's step on 99.5 % of its pixels (CONTROL: with the row Off under half of them are);
//   b. what stands, is new or came too far, the background and what the other view drew: the motion as with the row Off, bit for bit;
//   c. behind the wall: no pixel (the wall's are in b);
//   d. the picture (which thing, at which depth) equal bit for bit to the one with the row Off, the constant buffers on the card what the
//      game wrote last;
//   e. the context's state after the upscaler what it was before;
//   f. with the row Off, and with the upscaler Off: nothing recorded, no buffer kept.
// Then a city frame's draws (Crowd), the trace line's milliseconds as a report, no bar.
// argv[2] = cost, a program of its own: the render thread's time for that frame on a device whose driver does nothing (no card needed), this
// thread's cycles with the row On against Off.
// run.ps1 -Fault plants a fault each of which must fail (its table).
#include <windows.h>
#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <directxpackedvector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

#include "../tw_device.hpp"
#ifdef DIVINITY1
#include "src/games/divinityoriginalsinenhanced/upscaling.hpp"
#else
#include "src/games/divinity2originalsindefinitive/dlaa.hpp"
#endif
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
using reshade::addon_event;
namespace motion = divinity::object_motion;
namespace constants = talesofarise::dlss::constants;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static bool Contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

// ---- ReShade: the event lists, in the order of registration.
static std::map<addon_event, std::vector<void*>> event_lists;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "Divinity motion test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(addon_event event, void* callback) { event_lists[event].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, addon_event event, void* callback) { event_lists[event].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(addon_event event, void* callback) { std::erase(event_lists[event], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, addon_event event, void* callback) { std::erase(event_lists[event], callback); }
}

template <addon_event event, typename... Args>
static bool Invoke(Args... args) {
  bool skipped = false;
  for (void* callback : event_lists[event]) {
    const auto function = reinterpret_cast<typename reshade::addon_event_traits<event>::decl>(callback);
    if constexpr (std::is_same_v<decltype(function(args...)), bool>) {
      skipped = function(args...) || skipped;
    } else {
      function(args...);
    }
  }
  return skipped;
}

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
constexpr int FRAMES = 9;  // the last one is judged: by then every mesh' box has come back from the card
constexpr int LAST = FRAMES - 1;
constexpr float NEAR_PLANE = 1.f;
constexpr float FAR_PLANE = 100.f;
constexpr std::array<float, 2> LENS = {1.35799503f, 2.41421342f};

#ifdef DIVINITY1
constexpr UINT VIEW_BYTES = 224;
constexpr std::array<double, 3> CENTRE = {600., 20., 600.};
constexpr const char* SKINNED = "0x0FD6FDD1";
constexpr const char* RIGID = "0x019D97D9";
constexpr const char* SWAY = "0x1A5F2C1E";
constexpr const char* COPIES = "0x97467E9F";
constexpr const char* SPECIAL = "0x22D3188A";  // the menu's sea
constexpr DXGI_FORMAT PLACE_FORMAT = DXGI_FORMAT_R32G32B32_FLOAT;
#else
constexpr UINT VIEW_BYTES = 240;
constexpr std::array<double, 3> CENTRE = {297., 22., 264.};
constexpr const char* SKINNED = "0x2A7CEF9F";
constexpr const char* RIGID = "0x4B0802E2";
constexpr const char* SWAY = "0xD79BCEDD";
constexpr const char* COPIES = "0x662D139E";
constexpr const char* SPECIAL = "0x1BF7890A";  // Ice Overlay
constexpr DXGI_FORMAT PLACE_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;
#endif

using Vector = std::array<double, 3>;
using Bytes = std::vector<std::byte>;

static Vector Add(const Vector& a, const Vector& b, double scale = 1.) { return {a[0] + (b[0] * scale), a[1] + (b[1] * scale), a[2] + (b[2] * scale)}; }
static double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
static Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
static Vector Unit(const Vector& a) {
  const double length = std::sqrt(Dot(a, a));
  return {a[0] / length, a[1] / length, a[2] / length};
}
// A matrix' rows on a column vector.
static std::array<double, 4> Apply(const std::array<float, 16>& m, const std::array<double, 4>& v) {
  std::array<double, 4> result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t k = 0; k < 4; ++k) result[row] += double{m[(row * 4) + k]} * v[k];
  }
  return result;
}

static mock::Device mock_device;
static mock::CommandList mock_list;
static mock::Swapchain mock_swapchain;
struct TestQueue : reshade::api::command_queue {
  uint64_t get_native() const override { return mock_list.get_native(); }
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
  void set_private_data(const uint8_t[16], const uint64_t) override {}
  reshade::api::device* get_device() override { return &mock_device; }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return &mock_list; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};
static TestQueue test_queue;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static ComPtr<ID3D11Buffer> MakeBuffer(UINT size, D3D11_USAGE usage, UINT bind, const void* data = nullptr) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = usage, .BindFlags = bind,
                                  .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? UINT{D3D11_CPU_ACCESS_WRITE} : (usage == D3D11_USAGE_STAGING ? UINT{D3D11_CPU_ACCESS_READ} : 0u))};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &initial : nullptr), buffer.GetAddressOf())));
  return buffer;
}

static ComPtr<ID3D11Texture2D> MakeTexture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), texture.GetAddressOf())));
  return texture;
}
static ComPtr<ID3D11ShaderResourceView> Srv(ID3D11Texture2D* texture) {
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, view.GetAddressOf())));
  return view;
}
static ComPtr<ID3D11RenderTargetView> Rtv(ID3D11Texture2D* texture) {
  ComPtr<ID3D11RenderTargetView> view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(texture, nullptr, view.GetAddressOf())));
  return view;
}

static std::vector<uint32_t> ReadTexture(ID3D11Texture2D* texture) {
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
  std::vector<uint32_t> texels(PIXELS);
  for (UINT row = 0; row < HEIGHT; ++row) {
    std::memcpy(&texels[size_t{row} * WIDTH], static_cast<const std::byte*>(mapped.pData) + (size_t{row} * mapped.RowPitch), WIDTH * 4);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

static Bytes ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const auto staging = MakeBuffer(desc.ByteWidth, D3D11_USAGE_STAGING, 0);
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  Bytes bytes(desc.ByteWidth);
  std::memcpy(bytes.data(), mapped.pData, bytes.size());
  context->Unmap(staging.Get(), 0);
  return bytes;
}

static void WaitForCard() {
  const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT};
  ComPtr<ID3D11Query> query;
  REQUIRE(SUCCEEDED(device->CreateQuery(&desc, query.GetAddressOf())));
  context->End(query.Get());
  context->Flush();
  while (context->GetData(query.Get(), nullptr, 0, 0) == S_FALSE) Sleep(1);
}

// ---- The game's calls, each with ReShade's event as its D3D11 wrapper sends it (d3d11_device_context.cpp).
static reshade::api::resource Handle(ID3D11Buffer* buffer) { return {reinterpret_cast<uint64_t>(buffer)}; }

static void Upload(ID3D11Buffer* buffer, const Bytes& bytes) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  REQUIRE(desc.ByteWidth == bytes.size());
  if (desc.Usage == D3D11_USAGE_DYNAMIC) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
    Invoke<addon_event::map_buffer_region>(&mock_device, Handle(buffer), uint64_t{0}, UINT64_MAX, reshade::api::map_access::write_discard, &mapped.pData);
    std::memcpy(mapped.pData, bytes.data(), bytes.size());
    Invoke<addon_event::unmap_buffer_region>(&mock_device, Handle(buffer));
    context->Unmap(buffer, 0);
  } else if (!Invoke<addon_event::update_buffer_region>(&mock_device, static_cast<const void*>(bytes.data()), Handle(buffer), uint64_t{0}, UINT64_MAX)) {
    context->UpdateSubresource(buffer, 0, nullptr, bytes.data(), 0, 0);
  }
}

static void BindTargets(std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth) {
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth);
  std::vector<reshade::api::resource_view> views;
  for (auto* target : targets) views.push_back({reinterpret_cast<uint64_t>(target)});
  Invoke<addon_event::bind_render_targets_and_depth_stencil>(&mock_list, static_cast<uint32_t>(views.size()), static_cast<const reshade::api::resource_view*>(views.data()),
                                                             reshade::api::resource_view{reinterpret_cast<uint64_t>(depth)});
}

// ---- A game's vertex shader with its input layout, and its constants by name.
struct Shader {
  Bytes code;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11GeometryShader> stream_out;
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  std::vector<std::string> semantics;
  UINT stride = 0;
  std::map<UINT, UINT> buffers;                              // slot -> bytes
  std::map<std::string, std::array<UINT, 2>> variables;  // name -> slot, offset
};

static Shader LoadShader(const std::filesystem::path& folder, const char* hash) {
  Shader result;
  std::ifstream file(folder / (std::string(hash) + ".vs_4_0.cso"), std::ios::binary);
  const std::vector<char> code((std::istreambuf_iterator<char>(file)), {});
  if (code.empty()) std::printf("no shader %s in %s\n", hash, folder.string().c_str());
  REQUIRE(!code.empty());
  result.code.resize(code.size());
  std::memcpy(result.code.data(), code.data(), code.size());
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, result.shader.GetAddressOf())));
  constexpr D3D11_SO_DECLARATION_ENTRY POSITION = {.SemanticName = "SV_Position", .ComponentCount = 4};
  constexpr UINT STRIDE = 16;
  REQUIRE(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &POSITION, 1, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                 result.stream_out.GetAddressOf())));
  ComPtr<ID3D11ShaderReflection> reflection;
  REQUIRE(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf()))));
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.ConstantBuffers; ++index) {
    auto* buffer = reflection->GetConstantBufferByIndex(index);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    REQUIRE(SUCCEEDED(reflection->GetResourceBindingDescByName(buffer_desc.Name, &bind)));
    result.buffers[bind.BindPoint] = buffer_desc.Size;
    for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
      result.variables[variable_desc.Name] = {bind.BindPoint, variable_desc.StartOffset};
    }
  }
  UINT instance_stride = 0;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(index, &parameter);
    result.semantics.emplace_back(parameter.SemanticName);
    const std::string& name = result.semantics.back();
    const bool instanced = std::string_view(hash) == COPIES && name == "COLOR" && parameter.SemanticIndex != 0;
    UINT* stride = (instanced ? &instance_stride : &result.stride);
    const DXGI_FORMAT format = (name == "POSITION" ? PLACE_FORMAT : (name == "BLENDINDICES" ? DXGI_FORMAT_R8G8B8A8_UINT : (name == "BLENDWEIGHT" ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R32G32B32A32_FLOAT)));
    result.elements.push_back({.SemanticIndex = parameter.SemanticIndex, .Format = format, .InputSlot = (instanced ? 1u : 0u), .AlignedByteOffset = *stride,
                               .InputSlotClass = (instanced ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA), .InstanceDataStepRate = (instanced ? 1u : 0u)});
    *stride += (name == "BLENDINDICES" || name == "BLENDWEIGHT") ? 4 : ((name == "POSITION") ? (PLACE_FORMAT == DXGI_FORMAT_R32G32B32_FLOAT ? 12 : 8) : 16);
  }
  for (size_t index = 0; index < result.elements.size(); ++index) result.elements[index].SemanticName = result.semantics[index].c_str();
  REQUIRE(SUCCEEDED(device->CreateInputLayout(result.elements.data(), static_cast<UINT>(result.elements.size()), code.data(), code.size(), result.layout.GetAddressOf())));

  const reshade::api::shader_desc shader_desc = {.code = code.data(), .code_size = code.size()};
  const reshade::api::pipeline_subobject program = {reshade::api::pipeline_subobject_type::vertex_shader, 1, const_cast<reshade::api::shader_desc*>(&shader_desc)};
  Invoke<addon_event::init_pipeline>(&mock_device, reshade::api::pipeline_layout{}, 1u, &program, reshade::api::pipeline{reinterpret_cast<uint64_t>(result.shader.Get())});
  std::vector<reshade::api::input_element> elements;
  for (const auto& element : result.elements) {
    elements.push_back({.semantic = element.SemanticName, .semantic_index = element.SemanticIndex, .format = static_cast<reshade::api::format>(element.Format), .buffer_binding = element.InputSlot,
                        .offset = element.AlignedByteOffset, .instance_step_rate = element.InstanceDataStepRate});
  }
  const reshade::api::pipeline_subobject layout = {reshade::api::pipeline_subobject_type::input_layout, static_cast<uint32_t>(elements.size()), elements.data()};
  Invoke<addon_event::init_pipeline>(&mock_device, reshade::api::pipeline_layout{}, 1u, &layout, reshade::api::pipeline{reinterpret_cast<uint64_t>(result.layout.Get())});
  return result;
}

// A box of `half` sizes, each side 4 x 4 quads, clockwise from outside (`turned`: counter-clockwise).
constexpr UINT FIRST_BONE = 2;  // a character's vertices use bones 2 to 5; an index without a weight is 0
struct Mesh {
  const Shader* shader = nullptr;
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> indices;
  std::vector<uint16_t> order;
  std::vector<Vector> places;
  std::vector<std::array<uint8_t, 4>> bones;
  std::vector<std::array<uint8_t, 4>> weights;
};

static Mesh MakeBox(const Shader& shader, const Vector& half, bool turned = false) {
  Mesh mesh = {.shader = &shader};
  constexpr int SIDE = 4;
  Bytes vertices;
  for (int face = 0; face < 6; ++face) {
    const size_t axis = static_cast<size_t>(face / 2);
    const double sign = (face % 2 == 0 ? 1. : -1.);
    const auto base = static_cast<uint16_t>(mesh.places.size());
    for (int row = 0; row <= SIDE; ++row) {
      for (int column = 0; column <= SIDE; ++column) {
        Vector place = {};
        place[axis] = sign * half[axis];
        place[(axis + 1) % 3] = ((2. * column / SIDE) - 1.) * half[(axis + 1) % 3];
        place[(axis + 2) % 3] = ((2. * row / SIDE) - 1.) * half[(axis + 2) % 3];
        const double height = (place[1] / half[1] * .5) + .5;
        const auto bone = static_cast<uint8_t>(FIRST_BONE + std::min(static_cast<int>(height * 3.), 2));
        const auto weight = static_cast<uint8_t>(std::lround(255. * (1. - ((height * 3.) - (bone - FIRST_BONE)))));
        mesh.places.push_back(place);
        mesh.bones.push_back({bone, static_cast<uint8_t>(weight == 255 ? 0 : bone + 1), 0, 0});
        mesh.weights.push_back({weight, static_cast<uint8_t>(255 - weight), 0, 0});
        const size_t start = vertices.size();
        vertices.resize(start + shader.stride);
        for (const auto& element : shader.elements) {
          if (element.InputSlot != 0) continue;
          std::byte* to = vertices.data() + start + element.AlignedByteOffset;
          const std::string_view name = element.SemanticName;
          std::array<float, 4> values = {0.f, 1.f, 0.f, 0.f};  // directions
          if (name == "POSITION") {
            values = {static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]), 1.f};
            if (PLACE_FORMAT == DXGI_FORMAT_R32G32B32_FLOAT) {
              std::memcpy(to, values.data(), 12);
            } else {
              std::array<DirectX::PackedVector::HALF, 4> halves = {};
              std::ranges::transform(values, halves.begin(), DirectX::PackedVector::XMConvertFloatToHalf);
              std::memcpy(to, halves.data(), 8);
            }
            continue;
          }
          if (name == "BLENDINDICES" || name == "BLENDWEIGHT") {
            std::memcpy(to, (name == "BLENDINDICES" ? mesh.bones : mesh.weights).back().data(), 4);
            continue;
          }
          if (name == "TEXCOORD") {
            values = {static_cast<float>(column) / SIDE, static_cast<float>(row) / SIDE, 0.f, 0.f};
          } else if (name == "COLOR") {
            values = {static_cast<float>(height), .5f, static_cast<float>(height), .3f};
          } else if (name == "NORMAL" && std::string_view(SPECIAL) == "0x1BF7890A") {
            values = {0.f, 0.f, 0.f, 1.f};  // a rotation
          } else if (name == "TANGENT") {
            values = {1.f, 0.f, 0.f, 0.f};
          } else if (name == "BINORMAL") {
            values = {0.f, 0.f, 1.f, 0.f};
          }
          std::memcpy(to, values.data(), 16);
        }
      }
    }
    for (int row = 0; row < SIDE; ++row) {
      for (int column = 0; column < SIDE; ++column) {
        const auto at = [&](int x, int y) { return static_cast<uint16_t>(base + (y * (SIDE + 1)) + x); };
        std::array<uint16_t, 6> quad = {at(column, row), at(column + 1, row), at(column + 1, row + 1), at(column, row), at(column + 1, row + 1), at(column, row + 1)};
        // (axis, axis + 1, axis + 2) is right-handed in numbers, so it goes clockwise seen from +axis in the games' left-handed view.
        if ((sign > 0.) == turned) {
          std::swap(quad[1], quad[2]);
          std::swap(quad[4], quad[5]);
        }
        mesh.order.insert(mesh.order.end(), quad.begin(), quad.end());
      }
    }
  }
  mesh.vertices = MakeBuffer(static_cast<UINT>(vertices.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, vertices.data());
  mesh.indices = MakeBuffer(static_cast<UINT>(mesh.order.size() * 2), D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER, mesh.order.data());
  return mesh;
}

enum class Raster : uint8_t { GAME, COUNTER_CLOCKWISE, BIAS };
enum class Pass : uint8_t { OTHER_VIEW, OPAQUE_PASS, FORWARD };

// One draw of a frame: what the game writes for it.
struct Draw {
  int id = 0;
  const Mesh* mesh = nullptr;
  std::map<UINT, Bytes> constants;  // by slot, but the view's and the time's
  Bytes copies;
  UINT copy_count = 1;
  Pass pass = Pass::OPAQUE_PASS;
  Raster raster = Raster::GAME;
  bool update = false;  // its constants by UpdateSubresource
  bool moves = false;   // judged by a; else by b
};

struct FrameData {
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::array<float, 16> view_projection = {};  // as the game writes it: no jitter
  Bytes per_view;
  Bytes per_frame;
  std::vector<Draw> draws;
  Vector right = {};
  Vector up = {};
};

static void Put(Bytes* bytes, size_t offset, const void* data, size_t size) {
  REQUIRE(offset + size <= bytes->size());
  std::memcpy(bytes->data() + offset, data, size);
}

// The scene's camera at `frame`; what the slots on the screen are placed by is the first frame's.
static FrameData CameraAt(int frame) {
  FrameData data;
  const Vector forward = Unit({.3, -.35, .9});
  data.right = Unit(Cross({0., 1., 0.}, forward));
  data.up = Cross(forward, data.right);
  const Vector eye = Add(Add(CENTRE, forward, -15.), data.right, .05 * frame);
  const std::array<Vector, 3> axes = {data.right, data.up, forward};
  for (size_t row = 0; row < 3; ++row) {
    for (size_t column = 0; column < 3; ++column) data.view[(row * 4) + column] = static_cast<float>(axes[row][column]);
    data.view[(row * 4) + 3] = static_cast<float>(-Dot(axes[row], eye));
  }
  data.view[15] = 1.f;
  constexpr double DEPTH = double{FAR_PLANE} / (FAR_PLANE - NEAR_PLANE);
  data.projection = {LENS[0], 0.f, 0.f, 0.f, 0.f, LENS[1], 0.f, 0.f, 0.f, 0.f, static_cast<float>(DEPTH), static_cast<float>(-DEPTH * NEAR_PLANE), 0.f, 0.f, 1.f, 0.f};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      double sum = 0.;
      for (size_t k = 0; k < 4; ++k) sum += double{data.projection[(row * 4) + k]} * double{data.view[(k * 4) + column]};
      data.view_projection[(row * 4) + column] = static_cast<float>(sum);
    }
  }
  data.per_view.resize(VIEW_BYTES);
  Put(&data.per_view, 0, data.view.data(), 64);
  Put(&data.per_view, 64, data.projection.data(), 64);
  Put(&data.per_view, 128, data.view_projection.data(), 64);
  const std::array<float, 8> rest = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2]), 2.f /* the wind's speed */,
                                     FAR_PLANE, NEAR_PLANE, static_cast<float>(WIDTH), static_cast<float>(HEIGHT)};
  Put(&data.per_view, 192, rest.data(), sizeof(rest));
  return data;
}

struct Cast {
  std::map<std::string, Shader> shaders;
  std::map<std::string, Mesh> meshes;
};
static Cast cast;

// A thing's constants: its matrix (turned by `turn` about the world's up and `tilt` about its own z, at `place`), its bones, numbers.
static void SetMatrix(Draw* draw, const Vector& place, double turn = 0., double tilt = 0.) {
  const double c = std::cos(turn);
  const double s = std::sin(turn);
  const double ct = std::cos(tilt);
  const double st = std::sin(tilt);
  const std::array<double, 16> rows = {c * ct, -c * st, s, place[0], st, ct, 0., place[1], -s * ct, s * st, c, place[2], 0., 0., 0., 1.};
  std::array<float, 16> values = {};
  std::ranges::transform(rows, values.begin(), [](double value) { return static_cast<float>(value); });
  const auto [slot, offset] = draw->mesh->shader->variables.at("WorldMatrix");
  Put(&draw->constants[slot], offset, values.data(), 64);
}
static void SetNumber(Draw* draw, const char* name, float value) {
  const auto [slot, offset] = draw->mesh->shader->variables.at(name);
  Put(&draw->constants[slot], offset, &value, 4);
}
// The bones 2 to 5 bend by `bend` at `place`; `rest`: what lies in the bones no vertex uses.
static void SetBones(Draw* draw, const Vector& place, double bend, float rest) {
  const auto [slot, offset] = draw->mesh->shader->variables.at("BoneMatrices");
  const UINT count = (static_cast<UINT>(draw->constants[slot].size()) - offset) / 48;
  for (UINT bone = 0; bone < std::min(count, 64u); ++bone) {
    std::array<float, 12> rows = {rest, rest, rest, rest, rest, rest, rest, rest, rest, rest, rest, rest};
    if (bone >= FIRST_BONE && bone < FIRST_BONE + 4) {
      const double angle = bend * (bone - FIRST_BONE);
      rows = {static_cast<float>(std::cos(angle)), static_cast<float>(-std::sin(angle)), 0.f, static_cast<float>(place[0]),
              static_cast<float>(std::sin(angle)), static_cast<float>(std::cos(angle)), 0.f, static_cast<float>(place[1]), 0.f, 0.f, 1.f, static_cast<float>(place[2])};
    }
    Put(&draw->constants[slot], offset + (size_t{bone} * 48), rows.data(), 48);
  }
}

static Draw NewDraw(int id, const char* mesh, bool moves) {
  Draw draw = {.id = id, .mesh = &cast.meshes.at(mesh), .moves = moves};
  for (const auto& [slot, size] : draw.mesh->shader->buffers) {
    if (slot != 12 && slot != 13) {
      draw.constants[slot].resize(size);
    }
  }
  return draw;
}

constexpr int WALL = 13;
constexpr int HIDDEN = 14;
constexpr int OTHER_VIEW = 20;
constexpr size_t THINGS = 23;
static const char* NameOf(int id) {
  constexpr std::array<const char*, THINGS> NAMES = {
      "the background", "a character walks (its matrix)", "its twin walks too", "a character walks (its bones, identity matrix)", "its twin walks too (bones)", "a newcomer", "one that stands",
      "one that came 8 m", "a chest turns", "its twin stands", "a sword spins", "a tree in the wind", "copied grass", "the wall", "one behind the wall", "one after the opaque pass",
#ifdef DIVINITY1
      "the sea",
#else
      "ice that grows",
#endif
      "garbage above its bones", "a counter-clockwise front", "a depth bias", "another view's", "one after the opaque pass that stands", "one that stood starts to walk"};
  return NAMES[static_cast<size_t>(id)];
}

// A city frame's draws of the opaque pass (N/d2mr/review2.md's table): characters' parts, things that stand, plants in the wind; then what only
// passes by: shadow and depth pre-pass draws, uploads of other buffers.
#ifdef DIVINITY1
constexpr int CROWD_CHARACTERS = 23;
constexpr int CROWD_THINGS = 252;
constexpr int CROWD_TREES = 75;
constexpr int CROWD_SHADOWS = 872;
constexpr int CROWD_PREPASS = 0;
#else
constexpr int CROWD_CHARACTERS = 283;
constexpr int CROWD_THINGS = 859;
constexpr int CROWD_TREES = 99;
constexpr int CROWD_SHADOWS = 913;
constexpr int CROWD_PREPASS = 649;
#endif
constexpr int CROWD_UPLOADS = 7000;

static FrameData SceneAt(int frame, bool crowd) {
  FrameData data = CameraAt(frame);
  const UINT time_bytes = cast.shaders.at(SWAY).buffers.at(13);
  data.per_frame.resize(time_bytes);
  const std::array<float, 4> clock = {10.f + (.1f * static_cast<float>(frame)), 0.f, .8f, .6f};  // the wind blows along zw
  Put(&data.per_frame, 112, clock.data(), 16);
  const FrameData start = CameraAt(0);
  // A place on the screen (metres right and up, `behind` the scene's middle).
  const Vector forward = Cross(start.right, start.up);
  const auto at = [&](double right, double up, double behind = 0.) { return Add(Add(Add(CENTRE, start.right, right), start.up, up), forward, behind); };
  auto& draws = data.draws;
  if (crowd) {
    for (int index = 0; index < CROWD_CHARACTERS + CROWD_THINGS + CROWD_TREES; ++index) {
      const Vector place = at(-10. + (.4 * (index % 50)), -5. + (.45 * (index / 50)), (index % 7) * .5);
      const bool person = index < CROWD_CHARACTERS;
      const bool stands = !person && index < CROWD_CHARACTERS + CROWD_THINGS;
      Draw draw = NewDraw(1 + (index % 15), (person ? std::format("character {}", index % 40) : (stands ? std::format("thing {}", index % 100) : std::format("tree {}", index % 10))).c_str(), true);
      if (person) {
        SetMatrix(&draw, Add(place, start.right, .05 * frame));
        SetBones(&draw, {}, .01 * frame, 0.f);
      } else {
        SetMatrix(&draw, place);
      }
      draws.push_back(std::move(draw));
    }
    return data;
  }
  const double walked = .1 * frame;
  const auto character = [&](int id, const char* mesh, bool moves, const Vector& place, double bend, float rest = 0.f) {
    Draw draw = NewDraw(id, mesh, moves);
    SetMatrix(&draw, place);
    SetBones(&draw, {}, bend, rest);
    return draw;
  };
  const auto thing = [&](int id, const char* mesh, bool moves, const Vector& place, double turn = 0., double tilt = 0.) {
    Draw draw = NewDraw(id, mesh, moves);
    SetMatrix(&draw, place, turn, tilt);
    return draw;
  };

  // The other view's (an orthographic camera): it lies in the corner, a little further each frame.
  draws.push_back(thing(OTHER_VIEW, "chest", false, {-.9 + (.004 * frame), .85, .5}));
  draws.back().pass = Pass::OTHER_VIEW;

  if (frame == LAST) draws.push_back(character(5, "character", false, at(-8.6, 3.8), 0.));
  std::vector<Draw> pair = {character(1, "character", true, at(-7.6 + walked, 3.8), .02 * frame), character(2, "character", true, at(-6.6 + walked, 3.8), .03 * frame)};
  if (frame == LAST) std::swap(pair[0], pair[1]);
  std::ranges::move(pair, std::back_inserter(draws));
  draws.push_back(character(6, "character", false, at(-4.2, 3.8), .1));
  pair.clear();
  for (const int twin : {0, 1}) {
    Draw draw = NewDraw(3 + twin, "guard", true);
    constexpr std::array<float, 16> IDENTITY = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const auto [slot, offset] = draw.mesh->shader->variables.at("WorldMatrix");
    Put(&draw.constants[slot], offset, IDENTITY.data(), 64);
    SetBones(&draw, at(-2. + twin + walked, 3.8), .02 * frame, 0.f);
    draw.update = true;
    pair.push_back(std::move(draw));
  }
  if (frame == LAST) std::swap(pair[0], pair[1]);
  std::ranges::move(pair, std::back_inserter(draws));
  draws.push_back(thing(7, "crate", false, at(3., (frame == LAST ? 3.8 : 11.8))));
  draws.push_back(thing(8, "chest", true, at(5.5, 3.8), .3 * frame));
  draws.back().update = true;
  draws.push_back(thing(9, "chest", false, at(7.2, 3.8)));
  draws.push_back(thing(10, "sword", true, at(-7.5, .8), .4, .5 * frame));
  Draw tree = thing(11, "tree", true, at(-5., .8));
  Draw grass = NewDraw(12, "grass", true);
#ifdef DIVINITY1
  SetNumber(&tree, "FloatParameter_Soupleness", .5f);
  SetNumber(&tree, "FloatParameter_Lightness", .3f);
  SetNumber(&grass, "FloatParameter_Soupleness", .5f);
#else
  for (Draw* draw : {&tree, &grass}) {
    SetNumber(draw, "FloatParameter_Attachment_Soupleness", .5f);
    SetNumber(draw, "FloatParameter_Main_Soupleness", .5f);
    SetNumber(draw, "FloatParameter_Attachment_Lightness", .3f);
  }
#endif
  draws.push_back(std::move(tree));
  // A copy's three rows: its matrix' four columns one behind the other.
  grass.copy_count = 6;
  for (UINT copy = 0; copy < grass.copy_count; ++copy) {
    const Vector place = at(-2.6 + (.55 * copy), .8);
    const std::array<float, 12> columns = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2])};
    const size_t size = grass.copies.size();
    grass.copies.resize(size + 48);
    Put(&grass.copies, size, columns.data(), 48);
  }
  draws.push_back(std::move(grass));
  draws.push_back(thing(WALL, "wall", false, at(3.4, .6)));
  draws.push_back(thing(HIDDEN, "crate", true, at(3.2 + (.05 * frame), .6, 2.)));
  draws.push_back(thing(22, "crate", true, at((frame == LAST ? 8.7 : 8.6), .8)));
  draws.push_back(thing(15, "crate", true, at(6., .8), .1 * frame));
  draws.back().pass = Pass::FORWARD;
#ifdef DIVINITY1
  draws.push_back(thing(21, "crate", true, at(6., -2.6)));
#else
  draws.push_back(thing(21, "crate", false, at(6., -2.6)));
#endif
  draws.back().pass = Pass::FORWARD;
#ifdef DIVINITY1
  draws.push_back(thing(16, "special", true, at(-6.5, -2.6)));
  draws.back().pass = Pass::FORWARD;
  SetNumber(&draws.back(), "FloatParameter_Speed", 30.f);
  SetNumber(&draws.back(), "FloatParameter_Tiling", 60.f);
#else
  draws.push_back(thing(16, "special", true, at(-6.5, -2.6)));
  const std::array<float, 8> extents = {1.f, .5f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};  // _WorldExtents, Vector4Parameter_Color
  Put(&draws.back().constants.at(draws.back().mesh->shader->variables.at("Vector4Parameter_Color")[0]), 0, extents.data(), sizeof(extents));
  SetNumber(&draws.back(), "FloatParameter_IceThikness", .02f * static_cast<float>(frame));
#endif
  draws.push_back(character(17, "guard", false, at(-3.4, -2.6), .1, static_cast<float>(100 + frame)));
  draws.push_back(thing(18, "turned", true, at(0., -2.6 + (.03 * frame)), .5));
  draws.back().raster = Raster::COUNTER_CLOCKWISE;
  draws.push_back(thing(19, "crate", true, at(3., -2.6 + (.03 * frame)), .2));
  draws.back().raster = Raster::BIAS;
  return data;
}

// ---- The truth: a draw's triangles, each corner's world place this and last frame.
struct Corner {
  std::array<double, 4> now = {};
  std::array<double, 4> before = {};
};

// The game's program in the world: its position streamed out with an identity for the view-projection.
static std::vector<std::array<double, 4>> StreamedPlaces(const Draw& draw, const FrameData& frame) {
  const Shader& shader = *draw.mesh->shader;
  const UINT corners = static_cast<UINT>(draw.mesh->order.size()) * draw.copy_count;
  const auto target = MakeBuffer(corners * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT);
  context->VSSetShader(shader.shader.Get(), nullptr, 0);
  context->GSSetShader(shader.stream_out.Get(), nullptr, 0);
  Bytes view = frame.per_view;
  constexpr std::array<float, 16> IDENTITY = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Put(&view, 128, IDENTITY.data(), 64);
  std::vector<ComPtr<ID3D11Buffer>> held;
  const auto bind = [&](UINT slot, const Bytes& bytes) {
    Bytes padded = bytes;
    padded.resize((padded.size() + 15) & ~size_t{15});
    held.push_back(MakeBuffer(static_cast<UINT>(padded.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, padded.data()));
    context->VSSetConstantBuffers(slot, 1, held.back().GetAddressOf());
  };
  bind(12, view);
  bind(13, frame.per_frame);
  for (const auto& [slot, bytes] : draw.constants) bind(slot, bytes);
  std::array<ID3D11Buffer*, 2> streams = {draw.mesh->vertices.Get(), nullptr};
  if (!draw.copies.empty()) {
    held.push_back(MakeBuffer(static_cast<UINT>(draw.copies.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, draw.copies.data()));
    streams[1] = held.back().Get();
  }
  const std::array<UINT, 2> strides = {shader.stride, 48};
  const std::array<UINT, 2> offsets = {};
  context->IASetVertexBuffers(0, 2, streams.data(), strides.data(), offsets.data());
  context->IASetIndexBuffer(draw.mesh->indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  context->IASetInputLayout(shader.layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->SOSetTargets(1, target.GetAddressOf(), offsets.data());
  context->DrawIndexedInstanced(static_cast<UINT>(draw.mesh->order.size()), draw.copy_count, 0, 0, 0);
  context->SOSetTargets(0, nullptr, nullptr);
  context->GSSetShader(nullptr, nullptr, 0);
  const Bytes bytes = ReadBuffer(target.Get());
  std::vector<std::array<double, 4>> places(corners);
  for (size_t corner = 0; corner < places.size(); ++corner) {
    std::array<float, 4> place = {};
    std::memcpy(place.data(), bytes.data() + (corner * 16), 16);
    std::ranges::copy(place, places[corner].begin());
  }
  return places;
}

// Characters and things in doubles: matrix x the sum of weight x bone x place.
static std::vector<std::array<double, 4>> SummedPlaces(const Draw& draw) {
  const Shader& shader = *draw.mesh->shader;
  const auto floats = [&](const char* name, size_t first, size_t count) {
    const auto [slot, offset] = shader.variables.at(name);
    std::vector<float> values(count);
    std::memcpy(values.data(), draw.constants.at(slot).data() + offset + (first * 4), count * 4);
    return values;
  };
  std::array<float, 16> matrix = {};
  std::ranges::copy(floats("WorldMatrix", 0, 16), matrix.begin());
  const bool skinned = shader.variables.contains("BoneMatrices");
  std::vector<std::array<double, 4>> places;
  for (const uint16_t vertex : draw.mesh->order) {
    const Vector& local = draw.mesh->places[vertex];
    std::array<double, 4> place = {local[0], local[1], local[2], 1.};
    if (skinned) {
      std::array<double, 4> sum = {0., 0., 0., 1.};
      for (size_t influence = 0; influence < 4; ++influence) {
        const double weight = draw.mesh->weights[vertex][influence] / 255.;
        if (weight == 0.) continue;
        const auto rows = floats("BoneMatrices", size_t{draw.mesh->bones[vertex][influence]} * 12, 12);
        for (size_t row = 0; row < 3; ++row) {
          for (size_t k = 0; k < 4; ++k) sum[row] += weight * double{rows[(row * 4) + k]} * place[k];
        }
      }
      place = sum;
    }
    places.push_back(Apply(matrix, place));
  }
  return places;
}

// ---- The game's frames.
struct Outcome {
  std::vector<uint32_t> motion;  // R16G16_FLOAT
  std::vector<uint32_t> things;  // which thing, a float's bits
  std::vector<uint32_t> depth;
  std::array<float, 2> jitter = {};  // the last frame's, pixels (x right, y up)
};

struct Game {
  std::array<ComPtr<ID3D11Texture2D>, 4> targets;
  std::array<ComPtr<ID3D11RenderTargetView>, 4> target_views;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11ShaderResourceView> depth_read;
  ComPtr<ID3D11ShaderResourceView> linear_depth;
  ComPtr<ID3D11Texture2D> scene;
  ComPtr<ID3D11ShaderResourceView> scene_view;
  ComPtr<ID3D11RenderTargetView> scene_target;
  ComPtr<ID3D11Texture2D> picture;
  ComPtr<ID3D11RenderTargetView> picture_view;
  std::array<ComPtr<ID3D11PixelShader>, 2> pixel_shaders;  // opaque, forward
  std::map<int, ComPtr<ID3D11Buffer>> thing_numbers;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> exposures;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> noise;
  std::array<ComPtr<ID3D11Buffer>, 2> other_streams;  // an earlier draw's
  ComPtr<ID3D11SamplerState> sampler;
  std::array<ComPtr<ID3D11RasterizerState>, 3> rasterizers;
  bool passing = false;  // a draw of another pass: buffers of its own
  bool crowd = false;    // no texture takes turns, as in the games' opaque pass
  ComPtr<ID3D11Buffer> per_view;
  ComPtr<ID3D11Buffer> per_frame;
  ComPtr<ID3D11Buffer> copies;
  std::map<std::array<UINT, 3>, std::pair<ComPtr<ID3D11Buffer>, Bytes>> buffers;  // slot, size, updated or of another pass: the buffer and its last bytes
};
static Game game;
static float row = 1.f;       // Object Motion Vectors
static float upscaler = 5.f;  // DLSS; 0: off

// Everything a draw reads of the context, by pointer.
static std::vector<uint64_t> StateOf(ID3D11DeviceContext1* from) {
  std::vector<uint64_t> state;
  const auto keep = [&](IUnknown* object) {
    state.push_back(reinterpret_cast<uint64_t>(object));
    if (object != nullptr) {
      object->Release();
    }
  };
  ID3D11VertexShader* vertex = nullptr;
  ID3D11PixelShader* pixel = nullptr;
  ID3D11ComputeShader* compute = nullptr;
  ID3D11GeometryShader* geometry = nullptr;
  from->VSGetShader(&vertex, nullptr, nullptr);
  from->PSGetShader(&pixel, nullptr, nullptr);
  from->CSGetShader(&compute, nullptr, nullptr);
  from->GSGetShader(&geometry, nullptr, nullptr);
  for (IUnknown* shader : std::initializer_list<IUnknown*>{vertex, pixel, compute, geometry}) keep(shader);
  std::array<ID3D11Buffer*, 14> buffers = {};
  std::array<UINT, 14> firsts = {};
  std::array<UINT, 14> counts = {};
  from->VSGetConstantBuffers1(0, 14, buffers.data(), firsts.data(), counts.data());
  for (auto* buffer : buffers) keep(buffer);
  state.insert(state.end(), firsts.begin(), firsts.end());
  state.insert(state.end(), counts.begin(), counts.end());
  from->PSGetConstantBuffers1(0, 14, buffers.data(), firsts.data(), counts.data());
  for (auto* buffer : buffers) keep(buffer);
  std::array<ID3D11ShaderResourceView*, 8> views = {};
  from->PSGetShaderResources(0, 8, views.data());
  for (auto* view : views) keep(view);
  from->VSGetShaderResources(0, 8, views.data());
  for (auto* view : views) keep(view);
  std::array<ID3D11SamplerState*, 4> samplers = {};
  from->VSGetSamplers(0, 4, samplers.data());
  for (auto* sampler : samplers) keep(sampler);
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  from->OMGetRenderTargets(8, targets.data(), &depth);
  for (auto* target : targets) keep(target);
  keep(depth);
  ID3D11InputLayout* layout = nullptr;
  from->IAGetInputLayout(&layout);
  keep(layout);
  std::array<ID3D11Buffer*, 8> streams = {};
  std::array<UINT, 8> strides = {};
  std::array<UINT, 8> offsets = {};
  from->IAGetVertexBuffers(0, 8, streams.data(), strides.data(), offsets.data());
  for (auto* stream : streams) keep(stream);
  state.insert(state.end(), strides.begin(), strides.end());
  state.insert(state.end(), offsets.begin(), offsets.end());
  ID3D11Buffer* indices = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT offset = 0;
  from->IAGetIndexBuffer(&indices, &format, &offset);
  keep(indices);
  D3D11_PRIMITIVE_TOPOLOGY topology = {};
  from->IAGetPrimitiveTopology(&topology);
  ID3D11RasterizerState* rasterizer = nullptr;
  from->RSGetState(&rasterizer);
  keep(rasterizer);
  ID3D11DepthStencilState* depth_state = nullptr;
  UINT stencil = 0;
  from->OMGetDepthStencilState(&depth_state, &stencil);
  keep(depth_state);
  UINT viewports = 1;
  D3D11_VIEWPORT viewport = {};
  from->RSGetViewports(&viewports, &viewport);
  state.insert(state.end(), {static_cast<uint64_t>(format), offset, static_cast<uint64_t>(topology), stencil, std::bit_cast<uint32_t>(viewport.Width), std::bit_cast<uint32_t>(viewport.Height)});
  return state;
}

static void DrawThing(const Draw& draw, int frame) {
  const Shader& shader = *draw.mesh->shader;
  context->VSSetShader(shader.shader.Get(), nullptr, 0);
  context->PSSetShader(game.pixel_shaders[draw.pass == Pass::FORWARD ? 1 : 0].Get(), nullptr, 0);
  auto& number = game.thing_numbers[draw.id];
  if (number == nullptr) {
    const std::array<float, 4> value = {static_cast<float>(draw.id)};
    number = MakeBuffer(16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, value.data());
  }
  context->PSSetConstantBuffers(0, 1, number.GetAddressOf());
  for (const auto& [slot, bytes] : draw.constants) {
    Bytes padded = bytes;
    padded.resize((padded.size() + 15) & ~size_t{15});
    auto& [buffer, last] = game.buffers[{slot, static_cast<UINT>(padded.size()), (draw.update ? 1u : 0u) | (game.passing ? 2u : 0u)}];
    if (buffer == nullptr) {
      buffer = MakeBuffer(static_cast<UINT>(padded.size()), (draw.update ? D3D11_USAGE_DEFAULT : D3D11_USAGE_DYNAMIC), D3D11_BIND_CONSTANT_BUFFER);
    }
    Upload(buffer.Get(), padded);
    last = std::move(padded);
    context->VSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  }
  std::array<ID3D11Buffer*, 2> streams = {draw.mesh->vertices.Get(), nullptr};
  if (!draw.copies.empty()) {
    if (game.copies == nullptr) {
      game.copies = MakeBuffer(static_cast<UINT>(draw.copies.size()), D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER);
    }
    Upload(game.copies.Get(), draw.copies);
    streams[1] = game.copies.Get();
  }
  const std::array<UINT, 2> strides = {shader.stride, 48};
  const std::array<UINT, 2> offsets = {};
  // Its own streams alone: the others stay as they were.
  context->IASetVertexBuffers(0, (draw.copies.empty() ? 1u : 2u), streams.data(), strides.data(), offsets.data());
  context->IASetIndexBuffer(draw.mesh->indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  context->IASetInputLayout(shader.layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->RSSetState(game.rasterizers[static_cast<size_t>(draw.raster)].Get());
  context->PSSetShaderResources(0, 1, game.exposures[draw.id % 2 == 0 && draw.id != 22 && !game.crowd ? static_cast<size_t>(frame % 2) : 0].GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 2> noise = {game.noise[0].Get(), game.noise[1].Get()};
  context->VSSetShaderResources(0, 2, noise.data());
  context->VSSetSamplers(0, 1, game.sampler.GetAddressOf());
  const auto count = static_cast<UINT>(draw.mesh->order.size());
  if (!Invoke<addon_event::draw_indexed>(&mock_list, count, draw.copy_count, 0u, 0, 0u)) {
    context->DrawIndexedInstanced(count, draw.copy_count, 0, 0, 0);
  }
  if (!draw.copies.empty()) {
    // The game writes its copies' buffer again for something else.
    Upload(game.copies.Get(), Bytes(draw.copies.size(), std::byte{0x41}));
  }
}

static void PlayFrame(const FrameData& data, int frame) {
  // The present before it.
#ifdef DIVINITY1
  namespace upscaling = divinity::upscaling;
  talesofarise::upscaling::SetUse({.upscaler = (upscaler != 0.f ? twattila::dlaa_bridge::UPSCALER_DLSS + 1 : 0u),
                                   .frame_format = twattila::dlaa_bridge::bridge.fg_format,
                                   .frame_backend = twattila::dlaa_bridge::bridge.fg_backend,
                                   .width = WIDTH,
                                   .height = HEIGHT,
                                   .motion_target = true});
  upscaling::Update(&test_queue, {.upscaling = upscaler != 0.f, .object_motion = row != 0.f, .trace = frame == LAST}, false);
#else
  namespace dlaa = divinity2::dlaa;
  dlaa::sliders.method = upscaler;
  dlaa::sliders.object_motion = row;
  dlaa::sliders.texture_lod_bias = 0.f;
  talesofarise::frame_trace::internal::state.tracing.store(frame == LAST);
  Invoke<addon_event::present>(static_cast<reshade::api::command_queue*>(&test_queue), static_cast<reshade::api::swapchain*>(&mock_swapchain), static_cast<const reshade::api::rect*>(nullptr),
                               static_cast<const reshade::api::rect*>(nullptr), 0u, static_cast<const reshade::api::rect*>(nullptr));
#endif

  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  std::array<ID3D11RenderTargetView*, 4> targets = {};
  std::ranges::transform(game.target_views, targets.begin(), [](const auto& view) { return view.Get(); });
  BindTargets(targets, game.depth_view.Get());
  constexpr std::array<float, 4> NOTHING = {};
  constexpr std::array<float, 4> FAR_AWAY = {1.f, 1.f, 1.f, 1.f};
  for (auto* target : targets) context->ClearRenderTargetView(target, (target == targets[1] ? FAR_AWAY : NOTHING).data());
  context->ClearDepthStencilView(game.depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  Upload(game.per_frame.Get(), data.per_frame);
  context->VSSetConstantBuffers(13, 1, game.per_frame.GetAddressOf());
  context->VSSetConstantBuffers(12, 1, game.per_view.GetAddressOf());

  // The other view first: orthographic, x and y the screen's.
  Bytes other = data.per_view;
  constexpr std::array<float, 16> FLAT = {.1f, 0, 0, -.81f, 0, .1f, 0, .765f, 0, 0, .1f, .45f, 0, 0, 0, 1};
  Put(&other, 64, FLAT.data(), 64);
  Put(&other, 128, FLAT.data(), 64);
  Upload(game.per_view.Get(), other);
  for (const Draw& draw : data.draws) {
    if (draw.pass == Pass::OTHER_VIEW) DrawThing(draw, frame);
  }
  Upload(game.per_view.Get(), data.per_view);
  // What an earlier draw left: a texture and a stream none of the draws below reads, other ones in the last frame.
  const size_t leftover = (frame == LAST ? 1 : 0);
  constexpr UINT LEFTOVER_STRIDE = 48;
  constexpr UINT LEFTOVER_OFFSET = 0;
  context->PSSetShaderResources(5, 1, game.noise[leftover].GetAddressOf());
  context->IASetVertexBuffers(1, 1, game.other_streams[leftover].GetAddressOf(), &LEFTOVER_STRIDE, &LEFTOVER_OFFSET);
  for (const Draw& draw : data.draws) {
    if (draw.pass == Pass::OPAQUE_PASS) DrawThing(draw, frame);
  }
  BindTargets(std::span(targets).first(1), game.depth_view.Get());
  for (const Draw& draw : data.draws) {
    if (draw.pass == Pass::FORWARD) DrawThing(draw, frame);
  }

  // The scene is drawn: the pass that keeps the depth, then the tone mapper.
  ComPtr<ID3D11DeviceContext1> context1;
  REQUIRE(SUCCEEDED(context.As(&context1)));
#ifdef DIVINITY1
  {
    const std::unique_lock lock(upscaling::internal::state.mutex);
    upscaling::internal::state.linear_depth = game.linear_depth;
    upscaling::internal::state.linear_depth_frame = upscaling::internal::state.frame;
  }
#else
  BindTargets({}, nullptr);
  context->PSSetShaderResources(0, 1, game.depth_read.GetAddressOf());
  dlaa::KeepDepth(&mock_list);
#endif
  ID3D11RenderTargetView* picture = game.picture_view.Get();
  BindTargets({&picture, 1}, nullptr);
  context->PSSetShaderResources(0, 1, game.scene_view.GetAddressOf());
  const auto before = StateOf(context1.Get());
#ifdef DIVINITY1
  upscaling::OnTonemap(context.Get());
#else
  dlaa::OnApplyLut(&mock_list);
  dlaa::OnApplyLutDrawn(&mock_list);
#endif
  if (StateOf(context1.Get()) != before) {
    std::printf("frame %d: ", frame);
    CHECK(!"e: the context's state is another after the upscaler");
  }
  ID3D11ShaderResourceView* no_view = nullptr;
  context->PSSetShaderResources(0, 1, &no_view);
  BindTargets({}, nullptr);
  WaitForCard();
}

static Outcome Play(const std::vector<FrameData>& frames) {
#ifdef DIVINITY1
  auto& state = divinity::upscaling::internal::state;
  state.phase = 0;
  state.evaluated_frame = UINT64_MAX;
  state.frame = 1000;
#else
  auto& state = divinity2::dlaa::internal::state;
  state.frame = 1000;
  state.evaluated_frame = 0;
#endif
  twattila::dlaa_bridge::bridge.color_square_root = false;
  for (size_t frame = 0; frame < frames.size(); ++frame) PlayFrame(frames[frame], static_cast<int>(frame));
  CHECK((state.evaluated_frame == state.frame) == (upscaler != 0.f));
#ifdef DIVINITY1
  const auto jitter = state.jitter;
#else
  const auto jitter = state.camera.jitter;
#endif
  return {.motion = ReadTexture(twattila::dlaa_bridge::bridge.motion.texture.Get()), .things = ReadTexture(game.targets[0].Get()), .depth = ReadTexture(game.depth.Get()), .jitter = jitter};
}

// The render thread's time for a city frame, on the NULL device: the runtime's calls and the module's own work are in it, the driver's is not.
static void MeasureCost() {
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.motion.texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  bridge.depth.srv = game.depth_read;
  // This thread's own cycles, in milliseconds: what other programs take of the processor meanwhile is not in them.
  const auto clock_start = std::chrono::steady_clock::now();
  const uint64_t ticks_start = __rdtsc();
  Sleep(300);
  const double ticks_a_ms = static_cast<double>(__rdtsc() - ticks_start) / std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - clock_start).count();
  const auto now = [&] {
    ULONG64 cycles = 0;
    QueryThreadCycleTime(GetCurrentThread(), &cycles);
    return static_cast<double>(cycles) / ticks_a_ms;
  };

  game.crowd = true;
  constexpr int WARM = 30;
  constexpr int MEASURED = 100;
  std::vector<FrameData> frames;
  for (int frame = 0; frame < 16; ++frame) frames.push_back(SceneAt(frame, true));
  const FrameData shadows = SceneAt(0, false);
  const Draw& passing = *std::ranges::find(shadows.draws, WALL, &Draw::id);
  const auto shadow_depth = MakeTexture(2048, 2048, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11DepthStencilView> shadow_view;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(shadow_depth.Get(), nullptr, shadow_view.GetAddressOf())));
  std::vector<ComPtr<ID3D11Buffer>> foreign(64);
  for (auto& buffer : foreign) buffer = MakeBuffer(256, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER);
  const Bytes foreign_bytes(256);
  std::array<ID3D11RenderTargetView*, 4> targets = {};
  std::ranges::transform(game.target_views, targets.begin(), [](const auto& view) { return view.Get(); });

  // Each a median of the frames: the whole frame, then with one kind of draws alone.
  constexpr std::array<const char*, 5> PARTS = {"present", "uploads of others", "shadows and pre-pass", "the scene's draws", "match and drawing"};
  for (const char* kind : {"", SKINNED, RIGID, SWAY}) {
    std::array<std::array<double, PARTS.size()>, 2> medians = {};
    size_t drawn = 0;
    for (const int on : {0, 1}) {
      std::array<std::vector<double>, PARTS.size()> times;
      for (int frame = 0; frame < WARM + MEASURED; ++frame) {
        // There and back, so that the characters always move.
        const int step = frame % 30;
        const FrameData& data = frames[static_cast<size_t>(step < 16 ? step : 30 - step)];
        std::array<double, PARTS.size() + 1> at = {now()};
        motion::OnPresent({.recording = on != 0, .log = on != 0 && frame == WARM + MEASURED - 1, .size = {WIDTH, HEIGHT}});
        at[1] = now();
        for (int upload = 0; upload < CROWD_UPLOADS; ++upload) Upload(foreign[static_cast<size_t>(upload) % foreign.size()].Get(), foreign_bytes);
        at[2] = now();
        game.passing = true;
        BindTargets({}, shadow_view.Get());
        for (int draw = 0; draw < CROWD_SHADOWS; ++draw) DrawThing(passing, frame);
        BindTargets({}, game.depth_view.Get());
        for (int draw = 0; draw < CROWD_PREPASS; ++draw) DrawThing(passing, frame);
        game.passing = false;
        at[3] = now();
        Upload(game.per_frame.Get(), data.per_frame);
        Upload(game.per_view.Get(), data.per_view);
        motion::NoteView(game.per_view.Get(), data.per_view.data(), VIEW_BYTES);
        context->VSSetConstantBuffers(13, 1, game.per_frame.GetAddressOf());
        context->VSSetConstantBuffers(12, 1, game.per_view.GetAddressOf());
        BindTargets(targets, game.depth_view.Get());
        drawn = 0;
        for (const Draw& draw : data.draws) {
          if (*kind != 0 && draw.mesh->shader != &cast.shaders.at(kind)) continue;
          DrawThing(draw, frame);
          ++drawn;
        }
        at[4] = now();
        motion::Draw(context.Get(), {.continued = true});
        at[5] = now();
        // Nothing comes back from this device: the boxes and bones as a character's part has them.
        for (auto& [key, mesh] : motion::internal::state.meshes) {
          mesh.step = motion::internal::Mesh::Step::KNOWN;
          mesh.bones = {2, 40};
        }
        if (frame < WARM) continue;
        for (size_t part = 0; part < PARTS.size(); ++part) times[part].push_back(at[part + 1] - at[part]);
      }
      for (size_t part = 0; part < PARTS.size(); ++part) {
        std::ranges::sort(times[part]);
        medians[static_cast<size_t>(on)][part] = times[part][times[part].size() / 2];
      }
    }
    double sum = 0.;
    for (size_t part = 0; part < PARTS.size(); ++part) {
      const double cost = medians[1][part] - medians[0][part];
      sum += cost;
      std::printf("COST %-10s %-22s %7.3f ms (Off %.3f, On %.3f)\n", (*kind != 0 ? kind : "whole"), PARTS[part], cost, medians[0][part], medians[1][part]);
    }
    std::printf("COST %-10s SUM %.3f ms a frame: %zu draws in the opaque pass, %d passing, %d uploads of others\n", (*kind != 0 ? kind : "whole"), sum, drawn, CROWD_SHADOWS + CROWD_PREPASS, CROWD_UPLOADS);
    for (const std::string& line : log_lines) {
      if (Contains(line, "Object motion")) std::printf("%s\n", line.c_str());
    }
    log_lines.clear();
  }

  // What the runtime's calls of a recorded draw take, with the last draw's state bound.
  ComPtr<ID3D11DeviceContext1> context1;
  REQUIRE(SUCCEEDED(context.As(&context1)));
  const std::pair<const char*, std::function<void()>> calls[] = {
      {"nothing", [&] {}},
      {"VSGetShader", [&] { ComPtr<ID3D11VertexShader> shader; context->VSGetShader(shader.GetAddressOf(), nullptr, nullptr); }},
      {"PSGetShader", [&] { ComPtr<ID3D11PixelShader> shader; context->PSGetShader(shader.GetAddressOf(), nullptr, nullptr); }},
      {"IAGetInputLayout", [&] { ComPtr<ID3D11InputLayout> layout; context->IAGetInputLayout(layout.GetAddressOf()); }},
      {"VSGetConstantBuffers1", [&] {
         std::array<ID3D11Buffer*, 14> buffers = {};
         std::array<UINT, 14> firsts = {};
         std::array<UINT, 14> counts = {};
         context1->VSGetConstantBuffers1(0, 14, buffers.data(), firsts.data(), counts.data());
         for (auto* buffer : buffers) {
           if (buffer != nullptr) buffer->Release();
         } }},
      {"IAGetVertexBuffers", [&] {
         std::array<ID3D11Buffer*, 8> buffers = {};
         std::array<UINT, 8> strides = {};
         std::array<UINT, 8> offsets = {};
         context->IAGetVertexBuffers(0, 8, buffers.data(), strides.data(), offsets.data());
         for (auto* buffer : buffers) {
           if (buffer != nullptr) buffer->Release();
         } }},
      {"IAGetIndexBuffer", [&] { ComPtr<ID3D11Buffer> buffer; DXGI_FORMAT format = {}; UINT offset = 0; context->IAGetIndexBuffer(buffer.GetAddressOf(), &format, &offset); }},
      {"IAGetPrimitiveTopology", [&] { D3D11_PRIMITIVE_TOPOLOGY topology = {}; context->IAGetPrimitiveTopology(&topology); }},
      {"RSGetViewports", [&] { UINT count = 1; D3D11_VIEWPORT viewport = {}; context->RSGetViewports(&count, &viewport); }},
      {"RSGetState", [&] { ComPtr<ID3D11RasterizerState> rasterizer; context->RSGetState(rasterizer.GetAddressOf()); }},
      {"PSGetShaderResources", [&] { ComPtr<ID3D11ShaderResourceView> view; context->PSGetShaderResources(0, 1, view.GetAddressOf()); }},
      {"QueryInterface", [&] { ComPtr<ID3D11DeviceContext1> asked; context.As(&asked); }},
  };
  for (const auto& [name, call] : calls) {
    constexpr int TIMES = 200000;
    double least = 1e30;
    for (int round = 0; round < 5; ++round) {
      const double start = now();
      for (int time = 0; time < TIMES / 5; ++time) call();
      least = std::min(least, now() - start);
    }
    std::printf("CALL %-24s %6.1f ns\n", name, least * 1e6 / (TIMES / 5.));
  }
}

int main(int argc, char** argv) {
  REQUIRE(argc > 1);
  const std::filesystem::path folder = argv[1];
  const auto adapter = tw_test::Adapter();  // (cost: not used)
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  const bool cost = argc > 2 && std::string_view(argv[2]) == "cost";
  REQUIRE(SUCCEEDED(D3D11CreateDevice((cost ? nullptr : adapter.Get()), (cost ? D3D_DRIVER_TYPE_NULL : D3D_DRIVER_TYPE_UNKNOWN), nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));
  mock_device.native = device;
  mock_device.back_buffer.texture.width = WIDTH;
  mock_device.back_buffer.texture.height = HEIGHT;
  mock_list.owner = &mock_device;
  mock_list.native = context;
  mock_swapchain.owner = &mock_device;
#ifdef DIVINITY1
  divinity::upscaling::Install();
  Invoke<addon_event::init_swapchain>(static_cast<reshade::api::swapchain*>(&mock_swapchain), false);
#else
  divinity2::dlaa::Install();
#endif

  // The game's own.
  for (const char* hash : {SKINNED, RIGID, SWAY, COPIES, SPECIAL}) cast.shaders[hash] = LoadShader(folder, hash);
  // (A shader's element names lie in it: again after the move into the map.)
  for (auto& [hash, shader] : cast.shaders) {
    for (size_t index = 0; index < shader.elements.size(); ++index) shader.elements[index].SemanticName = shader.semantics[index].c_str();
  }
  cast.meshes["character"] = MakeBox(cast.shaders.at(SKINNED), {.3125, .75, .25});
  cast.meshes["guard"] = MakeBox(cast.shaders.at(SKINNED), {.34375, .75, .25});
  cast.meshes["chest"] = MakeBox(cast.shaders.at(RIGID), {.5, .375, .3125});
  cast.meshes["crate"] = MakeBox(cast.shaders.at(RIGID), {.5, .5, .5});
  cast.meshes["wall"] = MakeBox(cast.shaders.at(RIGID), {1.5, 1.25, .125});
  cast.meshes["sword"] = MakeBox(cast.shaders.at(RIGID), {.0625, .875, .03125});
  cast.meshes["turned"] = MakeBox(cast.shaders.at(RIGID), {.5, .5, .5}, true);
  cast.meshes["tree"] = MakeBox(cast.shaders.at(SWAY), {.375, 1., .375});
  cast.meshes["grass"] = MakeBox(cast.shaders.at(COPIES), {.125, .5, .0625});
  cast.meshes["special"] = MakeBox(cast.shaders.at(SPECIAL), {.75, .25, .75});
  if (argc > 2) {
    for (int index = 0; index < 40; ++index) cast.meshes[std::format("character {}", index)] = MakeBox(cast.shaders.at(SKINNED), {.25, .75, .25});
    for (int index = 0; index < 100; ++index) cast.meshes[std::format("thing {}", index)] = MakeBox(cast.shaders.at(RIGID), {.25, .25, .25});
    for (int index = 0; index < 10; ++index) cast.meshes[std::format("tree {}", index)] = MakeBox(cast.shaders.at(SWAY), {.25, .75, .25});
  }
  for (auto& stream : game.other_streams) {
    stream = MakeBuffer(4096, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER);
    Upload(stream.Get(), Bytes(4096));
  }
  game.per_view = MakeBuffer(VIEW_BYTES, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER);
  game.per_frame = MakeBuffer((cast.shaders.at(SWAY).buffers.at(13) + 15) & ~15u, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER);
  constexpr UINT DRAWN_AND_READ = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  constexpr std::array<DXGI_FORMAT, 4> FORMATS = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM};
  for (size_t index = 0; index < FORMATS.size(); ++index) {
    game.targets[index] = MakeTexture(WIDTH, HEIGHT, FORMATS[index], DRAWN_AND_READ);
    game.target_views[index] = Rtv(game.targets[index].Get());
  }
  game.linear_depth = Srv(game.targets[1].Get());
  game.depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC DEPTH_VIEW = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC DEPTH_READ = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(game.depth.Get(), &DEPTH_VIEW, game.depth_view.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(game.depth.Get(), &DEPTH_READ, game.depth_read.GetAddressOf())));
  game.scene = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, DRAWN_AND_READ);
  game.scene_view = Srv(game.scene.Get());
  game.picture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET);
  game.picture_view = Rtv(game.picture.Get());
  for (auto& exposure : game.exposures) exposure = Srv(MakeTexture(1, 1, DXGI_FORMAT_R32_FLOAT, DRAWN_AND_READ).Get());
  for (uint32_t index = 0; index < 2; ++index) {
    std::array<uint8_t, 64 * 64 * 4> texels = {};
    for (size_t at = 0; at < texels.size(); ++at) texels[at] = static_cast<uint8_t>(((at / 4 % 64) * 3) + ((at / 256) * 5) + (index * 31));
    game.noise[index] = Srv(MakeTexture(64, 64, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, texels.data(), 256).Get());
  }
  constexpr D3D11_SAMPLER_DESC SAMPLER = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&SAMPLER, game.sampler.GetAddressOf())));
  for (size_t index = 0; index < game.rasterizers.size(); ++index) {
    CD3D11_RASTERIZER_DESC desc(D3D11_DEFAULT);
    desc.FrontCounterClockwise = static_cast<Raster>(index) == Raster::COUNTER_CLOCKWISE;
    desc.DepthBias = (static_cast<Raster>(index) == Raster::BIAS ? -5 : 0);
    REQUIRE(SUCCEEDED(device->CreateRasterizerState(&desc, game.rasterizers[index].GetAddressOf())));
  }
  {
    constexpr std::string_view OPAQUE_CODE =
        "cbuffer c : register(b0) { float thing; } struct o { float a : SV_Target0; float b : SV_Target1; float c : SV_Target2; float d : SV_Target3; };"
        "Texture2D<float> exposure : register(t0);"
        "o main(float4 p : SV_Position) { o r; r.a = thing; r.b = p.w / 100.0; r.c = exposure.Load(int3(0, 0, 0)); r.d = 0.5; return r; }";
    constexpr std::string_view FORWARD_CODE = "cbuffer c : register(b0) { float thing; } float main(float4 p : SV_Position) : SV_Target0 { return thing; }";
    for (size_t index = 0; index < 2; ++index) {
      const std::string_view code = (index == 0 ? OPAQUE_CODE : FORWARD_CODE);
      ComPtr<ID3DBlob> blob;
      REQUIRE(SUCCEEDED(D3DCompile(code.data(), code.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, blob.GetAddressOf(), nullptr)));
      REQUIRE(SUCCEEDED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, game.pixel_shaders[index].GetAddressOf())));
      const reshade::api::shader_desc shader_desc = {.code = blob->GetBufferPointer(), .code_size = blob->GetBufferSize()};
      const reshade::api::pipeline_subobject program = {reshade::api::pipeline_subobject_type::pixel_shader, 1, const_cast<reshade::api::shader_desc*>(&shader_desc)};
      Invoke<addon_event::init_pipeline>(&mock_device, reshade::api::pipeline_layout{}, 1u, &program, reshade::api::pipeline{reinterpret_cast<uint64_t>(game.pixel_shaders[index].Get())});
    }
  }

  if (cost) {
    MeasureCost();
    std::fflush(stdout);
    std::_Exit(0);
  }

  // The helper: every request answered at once (tw_d2_helper part 13's).
  auto& bridge = twattila::dlaa_bridge::bridge;
  static twattila::dlaa_bridge::Shared shared = {};
  shared.ready = twattila::dlaa_bridge::READY_UP;
  bridge.started = true;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
  REQUIRE(SUCCEEDED(device.As(&bridge.device)));
  REQUIRE(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  std::atomic<bool> stop = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      shared.evaluated = 1u;
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });
  const auto shared_texture = [&](DXGI_FORMAT format, UINT bind) {
    twattila::dlaa_bridge::Texture made = {.texture = MakeTexture(WIDTH, HEIGHT, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | bind)};
    made.srv = Srv(made.texture.Get());
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf())));
    return made;
  };
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.fg_format = twattila::frame_generation::Format();
  bridge.fg_backend = twattila::feature_settings::AaSettings(twattila::feature_settings::AaSliders{.method = 5.f}).frame_backend;
  bridge.upscaler = twattila::dlaa_bridge::UPSCALER_DLSS;
  bridge.options.motion_target = true;
  bridge.color = shared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT, 0);
  bridge.depth = shared_texture(DXGI_FORMAT_R32_FLOAT, 0);
  bridge.motion = shared_texture(DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_RENDER_TARGET);
  bridge.output = shared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT, 0);

  std::vector<FrameData> frames;
  for (int frame = 0; frame < FRAMES; ++frame) frames.push_back(SceneAt(frame, false));
  const auto motion_lines = [&] {
    std::vector<std::string> lines;
    for (const std::string& line : log_lines) {
      if (Contains(line, "Object motion")) lines.push_back(line);
    }
    log_lines.clear();
    return lines;
  };

  // f. The row Off, then the upscaler Off: nothing recorded.
  const auto nothing_recorded = [&] {
    return motion::internal::state.now.records.empty() && motion::internal::state.last.records.empty() && twattila::kept_constants::internal::state.buffers.empty();
  };
  row = 0.f;
  const Outcome off = Play(frames);
  const bool off_empty = nothing_recorded() && motion_lines().empty();
  row = 1.f;
  const Outcome on = Play(frames);
  const auto lines = motion_lines();
  for (const std::string& line : lines) std::printf("%s\n", line.c_str());
  CHECK(lines.size() == 2);
  // Every draw's constants were seen by then and every moving thing's program was made.
  CHECK(!lines.empty() && Contains(lines[0], " 0 constants not seen, 0 no room, 0 deferred"));
  // The chest's twin and the wall.
  CHECK(!lines.empty() && Contains(lines[0], "(2 known at the draw)"));
  CHECK(!lines.empty() && Contains(lines.back(), " 0 refused;") && Contains(lines.back(), " 0 boxes not read;"));

  // d. The picture and the constants.
  const bool same_things = on.things == off.things;
  const bool same_depth = on.depth == off.depth;
  size_t other_buffers = 0;
  for (const auto& [key, buffer] : game.buffers) other_buffers += (ReadBuffer(buffer.first.Get()) != buffer.second ? 1 : 0);
  std::printf("d: things %s, depth %s, %zu of %zu constant buffers hold something else than the game wrote\n", (same_things ? "equal" : "OTHER"), (same_depth ? "equal" : "OTHER"),
              other_buffers, game.buffers.size());
  CHECK(same_things && same_depth && other_buffers == 0);
  CHECK(on.jitter == off.jitter && (on.jitter[0] != 0.f || on.jitter[1] != 0.f));

  // b. What has no motion of its own.
  std::array<size_t, THINGS> pixels = {};
  std::array<size_t, THINGS> changed = {};
  for (size_t at = 0; at < PIXELS; ++at) {
    const auto thing = static_cast<size_t>(std::bit_cast<float>(on.things[at]));
    ++pixels[thing];
    changed[thing] += (on.motion[at] != off.motion[at] ? 1 : 0);
  }
  std::array<bool, THINGS> moves = {};
  for (const Draw& draw : frames[LAST].draws) moves[static_cast<size_t>(draw.id)] = draw.moves;
  for (size_t thing = 0; thing < pixels.size(); ++thing) {
    if (moves[thing]) continue;
    std::printf("b: %-48s %8zu pixels, %zu with another motion than with the row Off\n", NameOf(static_cast<int>(thing)), pixels[thing], changed[thing]);
    CHECK(pixels[thing] > 1000 && changed[thing] == 0);
  }
  std::printf("c: %s: %zu pixels of its own\n", NameOf(HIDDEN), pixels[HIDDEN]);
  CHECK(pixels[HIDDEN] == 0);

  // a. What moves.
  const auto screen_of = [&](const std::array<double, 4>& clip) { return std::array<double, 2>{((clip[0] / clip[3] * .5) + .5) * WIDTH, ((clip[1] / clip[3] * -.5) + .5) * HEIGHT}; };
  for (const Draw& draw : frames[LAST].draws) {
    if (!draw.moves || draw.id == HIDDEN) continue;
    const auto past = std::ranges::find(frames[LAST - 1].draws, draw.id, &Draw::id);
    REQUIRE(past != frames[LAST - 1].draws.end());
    std::vector<std::array<double, 4>> now = StreamedPlaces(draw, frames[LAST]);
    std::vector<std::array<double, 4>> before = StreamedPlaces(*past, frames[LAST - 1]);
    const std::string_view kind = std::ranges::find_if(cast.shaders, [&](const auto& entry) { return &entry.second == draw.mesh->shader; })->first;
    double sums_apart = 0.;
    if (kind == SKINNED || kind == RIGID) {
      const auto exact = SummedPlaces(draw);
      for (size_t corner = 0; corner < exact.size(); ++corner) {
        for (size_t axis = 0; axis < 4; ++axis) sums_apart = std::max(sums_apart, std::abs(exact[corner][axis] - now[corner][axis]));
      }
      now = exact;
      before = SummedPlaces(*past);
    }
    CHECK(sums_apart < 5e-4);  // the sum in doubles is the game's
    struct Truth {
      double depth_miss = 1e30;
      std::array<double, 2> motion = {};
    };
    std::map<size_t, Truth> truths;
    for (size_t corner = 0; corner < now.size(); corner += 3) {
      std::array<Corner, 3> corners;
      std::array<std::array<double, 2>, 3> screen = {};
      for (size_t index = 0; index < 3; ++index) {
        corners[index] = {.now = Apply(frames[LAST].view_projection, now[corner + index]), .before = Apply(frames[LAST - 1].view_projection, before[corner + index])};
        // Where it was drawn: the jitter in.
        screen[index] = screen_of(corners[index].now);
        screen[index][0] += on.jitter[0];
        screen[index][1] -= on.jitter[1];
      }
      const auto edge = [](const std::array<double, 2>& a, const std::array<double, 2>& b, const std::array<double, 2>& p) {
        return ((b[0] - a[0]) * (p[1] - a[1])) - ((b[1] - a[1]) * (p[0] - a[0]));
      };
      const double area = edge(screen[0], screen[1], screen[2]);
      if (std::abs(area) < 1e-9) continue;
      const auto [left, right] = std::ranges::minmax({screen[0][0], screen[1][0], screen[2][0]});
      const auto [top, bottom] = std::ranges::minmax({screen[0][1], screen[1][1], screen[2][1]});
      for (int y = std::max(0, static_cast<int>(top) - 1); y <= std::min(static_cast<int>(HEIGHT) - 1, static_cast<int>(bottom) + 1); ++y) {
        for (int x = std::max(0, static_cast<int>(left) - 1); x <= std::min(static_cast<int>(WIDTH) - 1, static_cast<int>(right) + 1); ++x) {
          const size_t at = (static_cast<size_t>(y) * WIDTH) + static_cast<size_t>(x);
          if (std::bit_cast<float>(on.things[at]) != static_cast<float>(draw.id)) continue;
          const std::array<double, 2> centre = {x + .5, y + .5};
          std::array<double, 3> share = {edge(screen[1], screen[2], centre) / area, edge(screen[2], screen[0], centre) / area, edge(screen[0], screen[1], centre) / area};
          if (std::ranges::min(share) < -.02) continue;  // the raster snaps corners to 1 / 256 pixel
          for (size_t index = 0; index < 3; ++index) share[index] /= corners[index].now[3];
          std::array<double, 4> clip = {};
          std::array<double, 4> last_clip = {};
          for (size_t index = 0; index < 3; ++index) {
            for (size_t part = 0; part < 4; ++part) {
              clip[part] += share[index] * corners[index].now[part];
              last_clip[part] += share[index] * corners[index].before[part];
            }
          }
          const double miss = std::abs((clip[2] / clip[3]) - ((on.depth[at] & 0xFFFFFF) / 16777215.));
          Truth& truth = truths[at];
          if (miss >= truth.depth_miss) continue;
          const auto here = screen_of(clip);
          const auto there = screen_of(last_clip);
          truth = {.depth_miss = miss, .motion = {there[0] - here[0], there[1] - here[1]}};
        }
      }
    }
    // Each pixel's distance beyond the bar's half float step.
    std::vector<double> errors;
    size_t camera_right = 0;
    double largest = 0.;
    for (const auto& [at, truth] : truths) {
      const auto miss_of = [&](uint32_t texel) {
        double worst = 0.;
        for (size_t axis = 0; axis < 2; ++axis) {
          const double value = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(texel >> (16 * axis)));
          const double step = std::ldexp(1., std::max(std::ilogb(std::max(std::abs(truth.motion[axis]), 1e-9)), -14) - 10);
          worst = std::max(worst, std::abs(value - truth.motion[axis]) - step);
        }
        return worst;
      };
      errors.push_back(miss_of(on.motion[at]));
      camera_right += (miss_of(off.motion[at]) <= .05 ? 1 : 0);
      largest = std::max(largest, std::hypot(truth.motion[0], truth.motion[1]));
    }
    const size_t own = pixels[static_cast<size_t>(draw.id)];
    const size_t right = static_cast<size_t>(std::ranges::count_if(errors, [](double error) { return error <= .05; }));
    std::ranges::sort(errors);
    std::printf("a: %-48s %8zu pixels (%zu without a truth), moves up to %6.2f: %7.3f %% right, 99.5 %% within %.4f; CONTROL the row Off %.1f %%\n", NameOf(draw.id), own, own - errors.size(),
                largest, 100. * right / std::max<size_t>(own, 1), (errors.empty() ? 1e30 : errors[static_cast<size_t>(.995 * static_cast<double>(errors.size() - 1))]),
                100. * camera_right / std::max<size_t>(own, 1));
    CHECK(own > 1000 && right >= .995 * own);
    CHECK(camera_right < .5 * own);
  }

  // A city frame's draws: a report.
  if (argc > 2 && std::string_view(argv[2]) == "crowd") {
    game.crowd = true;
    std::vector<FrameData> crowd;
    for (int frame = 0; frame < FRAMES; ++frame) crowd.push_back(SceneAt(frame, true));
    Play(crowd);
    for (const std::string& line : motion_lines()) std::printf("REPORT %s\n", line.c_str());
  }

  // The upscaler Off (the bridge is the test's: nothing for the module to let go).
  stop.store(true);
  helper.join();
  bridge.width = 0;
  upscaler = 0.f;
  for (int frame = 0; frame < 3; ++frame) PlayFrame(frames[static_cast<size_t>(frame)], frame);
  const bool upscaler_off_empty = nothing_recorded() && motion_lines().empty();
  std::printf("f: the row Off %s, the upscaler Off %s\n", (off_empty ? "records nothing" : "RECORDS"), (upscaler_off_empty ? "records nothing" : "RECORDS"));
  CHECK(off_empty && upscaler_off_empty);
  std::printf(failures == 0 ? "tw_divinity_motion: all checks passed\n" : "tw_divinity_motion: %d checks failed\n", failures);
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);  // the bridge is the test's: nothing of it is let go
}
